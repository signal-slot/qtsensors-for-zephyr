// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

#include "zephyrsensorbackend.h"

#include <QtSensors/qaccelerometer.h>
#include <QtSensors/qambienttemperaturesensor.h>
#include <QtSensors/qgyroscope.h>
#include <QtSensors/qhumiditysensor.h>
#include <QtSensors/qlightsensor.h>
#include <QtSensors/qmagnetometer.h>
#include <QtSensors/qpressuresensor.h>
#include <QtSensors/qproximitysensor.h>

#include <QtCore/qcoreevent.h>
#include <QtCore/qdeadlinetimer.h>
#include <QtCore/qloggingcategory.h>
#include <QtCore/qmath.h>
#include <QtCore/qtimer.h>

#include <zephyr/drivers/sensor.h>

#include <cerrno>

QT_BEGIN_NAMESPACE

Q_DECLARE_LOGGING_CATEGORY(QT_SENSORS_PLUGINS_ZEPHYR)

// The data rates offered, in Hz; 0 (the default) means DefaultRate.
static constexpr int MinRate = 1;
static constexpr int MaxRate = 100;
static constexpr int DefaultRate = 10;

static bool readChannel(const struct device *dev, enum sensor_channel channel, qreal *value)
{
    struct sensor_value v;
    if (sensor_channel_get(dev, channel, &v) != 0)
        return false;
    *value = sensor_value_to_double(&v);
    return true;
}

// A vector: the _XYZ channel, or its three parts. Drivers that serve both
// give the same values; some serve only one of the two forms.
static bool readVector(const struct device *dev, enum sensor_channel xyz, enum sensor_channel x,
                       enum sensor_channel y, enum sensor_channel z, qreal out[3])
{
    struct sensor_value v[3];
    if (sensor_channel_get(dev, xyz, v) == 0) {
        for (int i = 0; i < 3; ++i)
            out[i] = sensor_value_to_double(&v[i]);
        return true;
    }
    return readChannel(dev, x, &out[0]) && readChannel(dev, y, &out[1])
            && readChannel(dev, z, &out[2]);
}

static bool readAccel(const struct device *dev, qreal out[3])
{
    return readVector(dev, SENSOR_CHAN_ACCEL_XYZ, SENSOR_CHAN_ACCEL_X, SENSOR_CHAN_ACCEL_Y,
                      SENSOR_CHAN_ACCEL_Z, out);
}

static bool readGyro(const struct device *dev, qreal out[3])
{
    return readVector(dev, SENSOR_CHAN_GYRO_XYZ, SENSOR_CHAN_GYRO_X, SENSOR_CHAN_GYRO_Y,
                      SENSOR_CHAN_GYRO_Z, out);
}

static bool readMagn(const struct device *dev, qreal out[3])
{
    return readVector(dev, SENSOR_CHAN_MAGN_XYZ, SENSOR_CHAN_MAGN_X, SENSOR_CHAN_MAGN_Y,
                      SENSOR_CHAN_MAGN_Z, out);
}

QList<ZephyrSensorType> zephyrSensorTypes(const struct device *dev)
{
    QList<ZephyrSensorType> types;
    const int rc = sensor_sample_fetch(dev);
    if (rc != 0) {
        qCWarning(QT_SENSORS_PLUGINS_ZEPHYR, "%s: sensor_sample_fetch: %d; not used", dev->name, rc);
        return types;
    }
    qreal v[3];
    if (readAccel(dev, v))
        types.append({ ZephyrSensorKind::Accelerometer, QAccelerometer::sensorType });
    if (readGyro(dev, v))
        types.append({ ZephyrSensorKind::Gyroscope, QGyroscope::sensorType });
    if (readMagn(dev, v))
        types.append({ ZephyrSensorKind::Magnetometer, QMagnetometer::sensorType });
    if (readChannel(dev, SENSOR_CHAN_AMBIENT_TEMP, v))
        types.append({ ZephyrSensorKind::AmbientTemperature, QAmbientTemperatureSensor::sensorType });
    if (readChannel(dev, SENSOR_CHAN_PRESS, v))
        types.append({ ZephyrSensorKind::Pressure, QPressureSensor::sensorType });
    if (readChannel(dev, SENSOR_CHAN_HUMIDITY, v))
        types.append({ ZephyrSensorKind::Humidity, QHumiditySensor::sensorType });
    if (readChannel(dev, SENSOR_CHAN_LIGHT, v))
        types.append({ ZephyrSensorKind::Light, QLightSensor::sensorType });
    if (readChannel(dev, SENSOR_CHAN_PROX, v))
        types.append({ ZephyrSensorKind::Proximity, QProximitySensor::sensorType });
    return types;
}

ZephyrSensorBackend::ZephyrSensorBackend(const struct device *dev, ZephyrSensorKind kind,
                                         QSensor *sensor)
    : QSensorBackend(sensor), m_dev(dev), m_kind(kind)
{
    switch (kind) {
    case ZephyrSensorKind::Accelerometer:
        m_reading = setReading<QAccelerometerReading>(nullptr);
        break;
    case ZephyrSensorKind::Gyroscope:
        m_reading = setReading<QGyroscopeReading>(nullptr);
        break;
    case ZephyrSensorKind::Magnetometer:
        m_reading = setReading<QMagnetometerReading>(nullptr);
        break;
    case ZephyrSensorKind::AmbientTemperature:
        m_reading = setReading<QAmbientTemperatureReading>(nullptr);
        break;
    case ZephyrSensorKind::Pressure:
        m_reading = setReading<QPressureReading>(nullptr);
        break;
    case ZephyrSensorKind::Humidity:
        m_reading = setReading<QHumidityReading>(nullptr);
        break;
    case ZephyrSensorKind::Light:
        m_reading = setReading<QLightReading>(nullptr);
        break;
    case ZephyrSensorKind::Proximity:
        m_reading = setReading<QProximityReading>(nullptr);
        break;
    }
    addDataRate(MinRate, MaxRate);
    setDescription(QStringLiteral("Zephyr sensor %1").arg(QString::fromUtf8(dev->name)));
}

void ZephyrSensorBackend::start()
{
    int rate = sensor()->dataRate();
    if (rate <= 0)
        rate = DefaultRate;
    rate = qBound(MinRate, rate, MaxRate);
    // Drivers that sample by themselves take the rate; for the others it
    // is only how often this backend reads.
    struct sensor_value frequency = { rate, 0 };
    sensor_attr_set(m_dev, SENSOR_CHAN_ALL, SENSOR_ATTR_SAMPLING_FREQUENCY, &frequency);

    m_lastError = 0;
    m_timer.start(1000 / rate, this);
    // The first reading now, not one period later. Queued: QSensor::start()
    // has not finished yet.
    QTimer::singleShot(0, this, [this] {
        if (m_timer.isActive())
            poll();
    });
}

void ZephyrSensorBackend::stop()
{
    m_timer.stop();
}

void ZephyrSensorBackend::timerEvent(QTimerEvent *event)
{
    if (event->id() == m_timer.id())
        poll();
}

// Reads the device. sensor_sample_fetch() blocks while the driver talks to
// the sensor (for an I2C or SPI sensor, a transfer).
bool ZephyrSensorBackend::poll()
{
    int rc = sensor_sample_fetch(m_dev);
    qreal v[3] = {};
    if (rc == 0) {
        bool ok = false;
        switch (m_kind) {
        case ZephyrSensorKind::Accelerometer:
            ok = readAccel(m_dev, v);
            if (ok) {
                auto *r = static_cast<QAccelerometerReading *>(m_reading);
                r->setX(v[0]);
                r->setY(v[1]);
                r->setZ(v[2]);
            }
            break;
        case ZephyrSensorKind::Gyroscope:
            // Zephyr: rad/s. Qt: degrees per second.
            ok = readGyro(m_dev, v);
            if (ok) {
                auto *r = static_cast<QGyroscopeReading *>(m_reading);
                r->setX(qRadiansToDegrees(v[0]));
                r->setY(qRadiansToDegrees(v[1]));
                r->setZ(qRadiansToDegrees(v[2]));
            }
            break;
        case ZephyrSensorKind::Magnetometer:
            // Zephyr: gauss. Qt: tesla.
            ok = readMagn(m_dev, v);
            if (ok) {
                auto *r = static_cast<QMagnetometerReading *>(m_reading);
                r->setX(v[0] * 1e-4);
                r->setY(v[1] * 1e-4);
                r->setZ(v[2] * 1e-4);
            }
            break;
        case ZephyrSensorKind::AmbientTemperature:
            ok = readChannel(m_dev, SENSOR_CHAN_AMBIENT_TEMP, v);
            if (ok)
                static_cast<QAmbientTemperatureReading *>(m_reading)->setTemperature(v[0]);
            break;
        case ZephyrSensorKind::Pressure:
            // Zephyr: kPa. Qt: Pa.
            ok = readChannel(m_dev, SENSOR_CHAN_PRESS, v);
            if (ok) {
                auto *r = static_cast<QPressureReading *>(m_reading);
                r->setPressure(v[0] * 1000);
                if (readChannel(m_dev, SENSOR_CHAN_AMBIENT_TEMP, &v[1]))
                    r->setTemperature(v[1]);
            }
            break;
        case ZephyrSensorKind::Humidity:
            ok = readChannel(m_dev, SENSOR_CHAN_HUMIDITY, v);
            if (ok)
                static_cast<QHumidityReading *>(m_reading)->setRelativeHumidity(v[0]);
            break;
        case ZephyrSensorKind::Light:
            ok = readChannel(m_dev, SENSOR_CHAN_LIGHT, v);
            if (ok)
                static_cast<QLightReading *>(m_reading)->setLux(v[0]);
            break;
        case ZephyrSensorKind::Proximity:
            // Zephyr: 1 when something is near.
            ok = readChannel(m_dev, SENSOR_CHAN_PROX, v);
            if (ok)
                static_cast<QProximityReading *>(m_reading)->setClose(v[0] >= 1);
            break;
        }
        if (!ok)
            rc = -ENOTSUP;
    }
    if (rc != 0) {
        // Once per run of failures, not at every period.
        if (rc != m_lastError) {
            m_lastError = rc;
            qCWarning(QT_SENSORS_PLUGINS_ZEPHYR, "%s: cannot read: %d", m_dev->name, rc);
            sensorError(rc);
        }
        return false;
    }
    m_lastError = 0;
    m_reading->setTimestamp(QDeadlineTimer::current().deadlineNSecs() / 1000);
    newReadingAvailable();
    return true;
}

QT_END_NAMESPACE
