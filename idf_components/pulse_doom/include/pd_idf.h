/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
/* Panel-only parts of the engine backend. */
#ifndef PD_IDF_H
#define PD_IDF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The IWAD embedded in flash, read through the cache. */
const uint8_t *pd_idf_wad(size_t *size);

#ifdef __cplusplus
}
#endif

#endif
