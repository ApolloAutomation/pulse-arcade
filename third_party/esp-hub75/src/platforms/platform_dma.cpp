// SPDX-FileCopyrightText: 2025 Stuart Parmenter
// SPDX-FileCopyrightText: 2026 Apollo Automation
// SPDX-License-Identifier: MIT
// Modified for Pulse Arcade; see README.md, "Pulse Arcade changes".
//
// @file platform_dma.cpp
// @brief Platform-agnostic DMA interface implementation

#include "platform_dma.h"
#include "../color/color_lut.h"  // For get_lut()
#include <algorithm>
#include <esp_log.h>
#include <cstring>  // For memcpy

static const char *const TAG = "PlatformDma";

namespace hub75 {

PlatformDma::PlatformDma(const Hub75Config &config) : config_(config) {
  // Copy compile-time LUT as default (may be adjusted by BCM correction in derived classes)
  std::memcpy(lut_, get_lut(), 256 * sizeof(uint16_t));
  const char *gamma_name = HUB75_GAMMA_MODE == 0 ? "Linear" : HUB75_GAMMA_MODE == 1 ? "CIE1931" : "Gamma2.2";
  ESP_LOGI(TAG, "Initialized %s LUT for %d-bit depth", gamma_name, HUB75_BIT_DEPTH);
}

void PlatformDma::init_brightness_coeffs(uint16_t dma_width, uint8_t latch_blanking) {
  // Curve shared with hub75_oe_weights.h.
  min_brightness_ = static_cast<uint8_t>(oe_min_brightness(dma_width, latch_blanking));
  ESP_LOGI(TAG, "Brightness floor: min=%d", min_brightness_);
}

}  // namespace hub75
