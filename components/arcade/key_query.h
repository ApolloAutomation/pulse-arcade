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
// Parses GET /arcade/key?k=<name>&d=<0|1>. Host-testable.
#pragma once

// ESPHome includes every header; the probe has no engine.
#if __has_include("pd_keys.h")

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "pd_keys.h"

namespace arcade {

// Copies one query value; false if missing or too long.
inline bool query_value(const char *query, const char *key, char *out, size_t cap) {
  const size_t klen = strlen(key);
  for (const char *p = query; p != nullptr && *p != '\0';) {
    const char *end = strchr(p, '&');
    const size_t len = end ? static_cast<size_t>(end - p) : strlen(p);
    if (len > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
      const size_t vlen = len - klen - 1;
      if (vlen + 1 > cap)
        return false;
      memcpy(out, p + klen + 1, vlen);
      out[vlen] = '\0';
      return true;
    }
    p = end ? end + 1 : nullptr;
  }
  return false;
}

// True with the engine code and press state when valid.
inline bool parse_key_query(const char *query, uint8_t *code, int *pressed) {
  char name[16], down[4];
  if (query == nullptr || !query_value(query, "k", name, sizeof(name)) || !query_value(query, "d", down, sizeof(down)))
    return false;
  if (strcmp(down, "0") != 0 && strcmp(down, "1") != 0)
    return false;
  const uint8_t c = pd_key_code(name);
  if (c == 0)
    return false;
  *code = c;
  *pressed = down[0] == '1';
  return true;
}

}  // namespace arcade

#endif
