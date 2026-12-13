/*
 * Pulse Arcade
 * Copyright (C) 2026 Apollo Automation
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version. See the LICENSE file at the top of this project.
 */
/* Force-included into every engine core file. */
#ifndef PD_LIBC_H
#define PD_LIBC_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opens only the embedded IWAD, read-only. */
FILE *pd_fopen(const char *path, const char *mode);
int pd_mkdir(const char *path);
int pd_system(const char *command);
int pd_remove(const char *path);
/* Ends in the platform's fatal hook. */
void pd_exit(int code) __attribute__((noreturn));

#ifdef PD_PSRAM_HEAP
void *pd_malloc(size_t size);
void *pd_calloc(size_t count, size_t size);
void *pd_realloc(void *ptr, size_t size);
void pd_free(void *ptr);
#endif

#ifdef __cplusplus
}
#endif

#define fopen(path, mode) pd_fopen(path, mode)
#define mkdir(path, ...) pd_mkdir(path)
#define system(command) pd_system(command)
#define remove(path) pd_remove(path)
#define exit(code) pd_exit(code)

#ifdef PD_PSRAM_HEAP
#define malloc(size) pd_malloc(size)
#define calloc(count, size) pd_calloc(count, size)
#define realloc(ptr, size) pd_realloc(ptr, size)
#define free(ptr) pd_free(ptr)
#endif

#endif
