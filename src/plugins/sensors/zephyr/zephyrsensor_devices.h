// Copyright (C) 2026 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only

#ifndef ZEPHYRSENSOR_DEVICES_H
#define ZEPHYRSENSOR_DEVICES_H

#include <stddef.h>

struct device;

#ifdef __cplusplus
extern "C" {
#endif

// Puts up to max ready sensor devices into out; returns how many there
// are.
size_t qzephyrsensor_devices(const struct device **out, size_t max);

#ifdef __cplusplus
}
#endif

#endif // ZEPHYRSENSOR_DEVICES_H
