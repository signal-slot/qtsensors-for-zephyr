// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

#ifndef ZEPHYRSENSORBACKEND_H
#define ZEPHYRSENSORBACKEND_H

#include <QtSensors/qsensorbackend.h>

#include <QtCore/qbasictimer.h>
#include <QtCore/qlist.h>

struct device;

QT_BEGIN_NAMESPACE

// What a Zephyr sensor device can be in QtSensors.
enum class ZephyrSensorKind {
    Accelerometer,
    Gyroscope,
    Magnetometer,
    AmbientTemperature,
    Pressure,
    Humidity,
    Light,
    Proximity,
};

struct ZephyrSensorType
{
    ZephyrSensorKind kind;
    QByteArray type; // QSensor::type(), such as QAccelerometer::sensorType
};

// The QtSensors types the device can serve, found by reading it once.
QList<ZephyrSensorType> zephyrSensorTypes(const struct device *dev);

// One QSensor on one Zephyr sensor device, read with sensor_sample_fetch()
// and sensor_channel_get() at the data rate.
class ZephyrSensorBackend : public QSensorBackend
{
public:
    ZephyrSensorBackend(const struct device *dev, ZephyrSensorKind kind, QSensor *sensor);

    void start() override;
    void stop() override;

protected:
    void timerEvent(QTimerEvent *event) override;

private:
    bool poll();

    const struct device *m_dev;
    ZephyrSensorKind m_kind;
    QSensorReading *m_reading = nullptr;
    QBasicTimer m_timer;
    int m_lastError = 0;
};

QT_END_NAMESPACE

#endif // ZEPHYRSENSORBACKEND_H
