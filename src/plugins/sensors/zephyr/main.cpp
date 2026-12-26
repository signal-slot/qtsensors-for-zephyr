// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

// The "zephyr" QtSensors plugin: Zephyr's sensor drivers as QSensor
// backends.
//
// The plugin includes Zephyr's headers, which exist only inside a Zephyr
// build, so Qt's own build does not compile it: the Zephyr build of the
// application does (qt-zephyr-port, CONFIG_QT_SENSORS), with moc run there
// for this file, and links it with the static QtSensors library.
//
// When QtSensors loads it, the plugin reads every sensor device once and
// registers a backend "zephyr.<device name>" for each QtSensors type the
// device can serve (an accelerometer, a gyroscope, a magnetometer, a
// thermometer, a barometer, a hygrometer, a light or a proximity sensor):
// that is, for each channel that sensor_channel_get() gives a value for.
// QSensor uses the first registered backend of its type unless
// setIdentifier() names another. Units are converted to those of
// QtSensors (rad/s to degrees per second, gauss to tesla, kPa to Pa).
//
// A backend reads its device with sensor_sample_fetch() at the sensor's
// data rate (1 to 100 Hz, 10 by default) in the thread of the QSensor; the
// driver is asked for that sampling frequency too.

#include "zephyrsensorbackend.h"
#include "zephyrsensor_devices.h"

#include <QtSensors/qsensormanager.h>
#include <QtSensors/qsensorplugin.h>

#include <QtCore/qhash.h>
#include <QtCore/qloggingcategory.h>

#include <zephyr/device.h>

#include <iterator>

QT_BEGIN_NAMESPACE

Q_LOGGING_CATEGORY(QT_SENSORS_PLUGINS_ZEPHYR, "qt.sensors.plugins.zephyr")

static constexpr size_t MaxDevices = 32;

class ZephyrSensorPlugin : public QObject, public QSensorPluginInterface, public QSensorBackendFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "com.qt-project.Qt.QSensorPluginInterface/1.0" FILE "plugin.json")
    Q_INTERFACES(QSensorPluginInterface)

public:
    void registerSensors() override
    {
        const struct device *devices[MaxDevices];
        size_t count = qzephyrsensor_devices(devices, std::size(devices));
        if (count > std::size(devices)) {
            qCWarning(QT_SENSORS_PLUGINS_ZEPHYR, "%zu sensor devices; only the first %zu are used",
                      count, std::size(devices));
            count = std::size(devices);
        }
        for (size_t i = 0; i < count; ++i) {
            const QByteArray id = QByteArray("zephyr.") + devices[i]->name;
            for (const ZephyrSensorType &t : zephyrSensorTypes(devices[i])) {
                m_backends.insert({ t.type, id }, { devices[i], t.kind });
                QSensorManager::registerBackend(t.type, id, this);
                qCDebug(QT_SENSORS_PLUGINS_ZEPHYR, "%s: %s", id.constData(), t.type.constData());
            }
        }
    }

    QSensorBackend *createBackend(QSensor *sensor) override
    {
        const auto it = m_backends.constFind({ sensor->type(), sensor->identifier() });
        if (it == m_backends.cend())
            return nullptr;
        return new ZephyrSensorBackend(it->dev, it->kind, sensor);
    }

private:
    struct Backend
    {
        const struct device *dev;
        ZephyrSensorKind kind;
    };
    QHash<std::pair<QByteArray, QByteArray>, Backend> m_backends;
};

QT_END_NAMESPACE

#include "main.moc"
