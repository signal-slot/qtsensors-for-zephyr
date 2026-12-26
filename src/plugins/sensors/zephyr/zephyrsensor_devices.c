// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

// The sensors of the firmware. In C: DEVICE_API_IS() declares the bounds
// of the linker section of sensor drivers inside the macro, and in a C++
// function those declarations would get C++ linkage and not link.

#include "zephyrsensor_devices.h"

#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>

size_t qzephyrsensor_devices(const struct device **out, size_t max)
{
    const struct device *all = NULL;
    const size_t count = z_device_get_all_static(&all);
    size_t found = 0;

    for (size_t i = 0; i < count; ++i) {
        const struct device *dev = &all[i];

        if (!DEVICE_API_IS(sensor, dev) || !device_is_ready(dev))
            continue;
        if (found < max)
            out[found] = dev;
        ++found;
    }
    return found;
}
