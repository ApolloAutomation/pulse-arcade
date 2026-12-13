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
/* Key event queue: one producer, one consumer. Host-testable. */
#ifndef PD_KEYS_H
#define PD_KEYS_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PD_KEYQ_CAP 64u

typedef struct {
  uint32_t head; /* written by the producer only */
  uint32_t tail; /* written by the consumer only */
  uint32_t dropped;
  uint16_t ev[PD_KEYQ_CAP];
} pd_keyq_t;

/* Returns 1 if queued, 0 if full or key 0. */
static inline int pd_keyq_push(pd_keyq_t *q, uint8_t key, int pressed) {
  const uint32_t h = __atomic_load_n(&q->head, __ATOMIC_RELAXED);
  const uint32_t t = __atomic_load_n(&q->tail, __ATOMIC_ACQUIRE);
  if (key == 0)
    return 0;
  if (h - t >= PD_KEYQ_CAP) {
    __atomic_fetch_add(&q->dropped, 1, __ATOMIC_RELAXED);
    return 0;
  }
  q->ev[h % PD_KEYQ_CAP] = (uint16_t) ((pressed ? 0x100u : 0u) | key);
  __atomic_store_n(&q->head, h + 1, __ATOMIC_RELEASE);
  return 1;
}

/* Returns 1 with an event, 0 if empty. */
static inline int pd_keyq_pop(pd_keyq_t *q, uint8_t *key, int *pressed) {
  const uint32_t t = __atomic_load_n(&q->tail, __ATOMIC_RELAXED);
  const uint32_t h = __atomic_load_n(&q->head, __ATOMIC_ACQUIRE);
  if (t == h)
    return 0;
  const uint16_t e = q->ev[t % PD_KEYQ_CAP];
  __atomic_store_n(&q->tail, t + 1, __ATOMIC_RELEASE);
  *key = (uint8_t) (e & 0xFF);
  *pressed = (e & 0x100) != 0;
  return 1;
}

static inline uint32_t pd_keyq_size(pd_keyq_t *q) {
  return __atomic_load_n(&q->head, __ATOMIC_ACQUIRE) - __atomic_load_n(&q->tail, __ATOMIC_ACQUIRE);
}

/* Engine key codes, as the core's doomkeys.h defines them. */
#define PD_KEY_RIGHT 0xae
#define PD_KEY_LEFT 0xac
#define PD_KEY_UP 0xad
#define PD_KEY_DOWN 0xaf
#define PD_KEY_STRAFE_LEFT 0xa0
#define PD_KEY_STRAFE_RIGHT 0xa1
#define PD_KEY_USE 0xa2
#define PD_KEY_FIRE 0xa3
#define PD_KEY_ESCAPE 27
#define PD_KEY_ENTER 13
#define PD_KEY_TAB 9
#define PD_KEY_RALT (0x80 + 0x38)
#define PD_KEY_RSHIFT (0x80 + 0x36)

typedef struct {
  const char *name;
  uint8_t code;
} pd_key_name_t;

static const pd_key_name_t PD_KEY_NAMES[] = {
    {"fire", PD_KEY_FIRE},
    {"use", PD_KEY_USE},
    {"up", PD_KEY_UP},
    {"down", PD_KEY_DOWN},
    {"left", PD_KEY_LEFT},
    {"right", PD_KEY_RIGHT},
    {"enter", PD_KEY_ENTER},
    {"escape", PD_KEY_ESCAPE},
    {"strafe_left", PD_KEY_STRAFE_LEFT},
    {"strafe_right", PD_KEY_STRAFE_RIGHT},
    {"strafe", PD_KEY_RALT},
    {"run", PD_KEY_RSHIFT},
    {"map", PD_KEY_TAB},
    {"yes", 'y'},
    {"no", 'n'},
    {"1", '1'},
    {"2", '2'},
    {"3", '3'},
    {"4", '4'},
    {"5", '5'},
    {"6", '6'},
    {"7", '7'},
};

/* Returns the engine code for a name, 0 if unknown. */
static inline uint8_t pd_key_code(const char *name) {
  if (name == NULL)
    return 0;
  for (size_t i = 0; i < sizeof(PD_KEY_NAMES) / sizeof(PD_KEY_NAMES[0]); i++)
    if (strcmp(PD_KEY_NAMES[i].name, name) == 0)
      return PD_KEY_NAMES[i].code;
  return 0;
}

#ifdef __cplusplus
}
#endif

#endif
