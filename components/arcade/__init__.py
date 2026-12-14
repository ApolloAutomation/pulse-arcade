# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Arcade: one-shot boot back to Pulse, read-only settings, test pattern or game."""

from pathlib import Path

import esphome.codegen as cg
from esphome.core import CORE
from esphome.coroutine import CoroPriority, coroutine_with_priority
from esphome.components import esp32, logger
from esphome.components.hub75.display import HUB75Display
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.const import CONF_ID

CODEOWNERS = []
DEPENDENCIES = ["esp32", "logger", "display"]

CONF_DISPLAY_ID = "display_id"
CONF_MIN_BRIGHTNESS = "min_brightness"
CONF_MAX_BRIGHTNESS = "max_brightness"
CONF_DEFAULT_BRIGHTNESS = "default_brightness"
CONF_WIFI_TIMEOUT = "wifi_timeout"
CONF_LOOP_GUARD = "loop_guard"
CONF_HTTP_PORT = "http_port"
CONF_MAX_RUNTIME = "max_runtime"
CONF_GAME = "game"
CONF_ENGINE = "engine"
CONF_AUTOPLAY = "autoplay"
CONF_ZONE_MB = "zone_mb"
CONF_PICTURE = "picture"
CONF_VIEW = "view"
# Same order as PRESETS and View in engine/pd_picture.h.
PICTURES = ["NATURAL", "PUNCHY", "VIVID", "DEEP", "SHARP+DEEP", "ORIGINAL"]
VIEWS = ["LETTERBOX", "FILL", "TALL", "CROP"]
# Per-panel default; same order as layout_slot().
AUTO = "AUTO"
LAYOUTS = ["1x1", "2x1", "3x1", "4x1", "2x2"]

# The arcade's version, for every target.
ARCADE_VERSION = "0.2.1"
# Pulse launches only images whose app version starts so.
IMAGE_MARKER = "pulse-arcade"
# esp_app_desc_t version field, terminator included.
APP_VERSION_FIELD = 32

# ESP-IDF component with the engine and the IWAD.
GAME_COMPONENT = "pulse_doom"
GAME_COMPONENT_DIR = Path(__file__).resolve().parent.parent.parent / "idf_components" / GAME_COMPONENT
# Controller build: same engine plus its input layer.
PAD_COMPONENT = "pulse_doom_pad"
PAD_COMPONENT_DIR = GAME_COMPONENT_DIR.parent / PAD_COMPONENT
CONF_ARCADE_PAD = "arcade_pad"
# Patched HUB75 driver, replacing the registry copy.
HUB75_COMPONENT = "esphome/esp-hub75"
HUB75_COMPONENT_DIR = GAME_COMPONENT_DIR.parent.parent / "third_party" / "esp-hub75"
# Without a controller the run is capped at this.
MAX_RUNTIME_LIMIT_MIN = 60
# The controller build's backstop may be longer.
PAD_MAX_RUNTIME_LIMIT_MIN = 240
# IWAD in flash rodata; PSRAM XIP would copy it.
GAME_SDKCONFIG = {
    "CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY": True,
    "CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP": True,
}

# Only these top-level blocks; anything else could save settings.
ALLOWED = frozenset(
    (
        "substitutions",
        "esphome",
        "esp32",
        "psram",
        "logger",
        "external_components",
        "display",
        "arcade",
        "binary_sensor",
        # Controller build; keeps bonds in RAM only
        CONF_ARCADE_PAD,
        # Auto-loaded backend; nothing here saves
        "preferences",
    )
)
ALLOWED_BINARY_SENSORS = frozenset(("gpio",))
# Pulse's power guard cap.
MAX_BRIGHTNESS = 64

arcade_ns = cg.global_ns.namespace("arcade")
ArcadeProbe = arcade_ns.class_("ArcadeProbe", cg.Component)

# Linker wraps, see boot_guard.cpp.
WRAPPED = (
    "app_main",
    "esp_ota_mark_app_valid_cancel_rollback",
    "nvs_open",
    "nvs_open_from_partition",
    "nvs_flash_erase",
    "nvs_flash_erase_partition",
    "nvs_flash_erase_partition_ptr",
    "esp_partition_write",
    "esp_partition_write_raw",
    "esp_partition_erase_range",
    # Black box panic capture, see blackbox.cpp.
    "panic_arch_fill_info",
    "panic_soc_fill_info",
)

# Values the safety rules depend on; the build fails otherwise.
SAFETY_SDKCONFIG = {
    "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE": False,
    "CONFIG_ESP_WIFI_NVS_ENABLED": False,
    "CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE": False,
    "CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT": True,
    "CONFIG_ESP_INT_WDT": True,
    "CONFIG_ESP_TASK_WDT_EN": True,
    "CONFIG_ESP_TASK_WDT_INIT": True,
    "CONFIG_ESP_TASK_WDT_PANIC": True,
    "CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0": True,
    "CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1": True,
    "CONFIG_ESP_BROWNOUT_DET": True,
    "CONFIG_ESP_MAIN_TASK_STACK_SIZE": 8192,
}


def _per_layout(names):
    """AUTO, one name for every layout, or a map by layout."""
    one = cv.one_of(*names, AUTO, upper=True)

    def validate(value):
        if isinstance(value, dict):
            out = {k: AUTO for k in LAYOUTS}
            for key, name in value.items():
                key = str(key).lower()
                if key not in LAYOUTS:
                    raise cv.Invalid(f"arcade: layout {key}; use {', '.join(LAYOUTS)}")
                out[key] = one(name)
            return out
        name = one(value)
        return {k: name for k in LAYOUTS}

    return validate


def image_target(config):
    """probe, game or pad: the image's role."""
    if CONF_GAME not in config:
        return "probe"
    return "pad" if CONF_ARCADE_PAD in CORE.config else "game"


def image_version(target):
    version = f"{IMAGE_MARKER}-{target} {ARCADE_VERSION}"
    if len(version) >= APP_VERSION_FIELD:
        raise cv.Invalid(f"arcade: app version '{version}' too long")
    return version


def _only_allowed(config):
    full = fv.full_config.get()
    extra = sorted(str(name) for name in full if str(name) not in ALLOWED)
    if extra:
        raise cv.Invalid(f"arcade: remove {', '.join(extra)}; only {', '.join(sorted(ALLOWED))} are allowed")
    for sensor in full.get("binary_sensor", []) or []:
        platform = sensor.get("platform")
        if platform not in ALLOWED_BINARY_SENSORS:
            raise cv.Invalid(f"arcade: binary_sensor platform {platform} is not allowed")
    return config


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ArcadeProbe),
        cv.Required(CONF_DISPLAY_ID): cv.use_id(HUB75Display),
        cv.Optional(CONF_MIN_BRIGHTNESS, default=16): cv.int_range(min=1, max=MAX_BRIGHTNESS),
        cv.Optional(CONF_MAX_BRIGHTNESS, default=MAX_BRIGHTNESS): cv.int_range(min=1, max=MAX_BRIGHTNESS),
        cv.Optional(CONF_DEFAULT_BRIGHTNESS, default=48): cv.int_range(min=1, max=MAX_BRIGHTNESS),
        cv.Optional(CONF_WIFI_TIMEOUT, default="90s"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(seconds=30), max=cv.TimePeriod(seconds=300)),
        ),
        cv.Optional(CONF_LOOP_GUARD, default="30s"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(seconds=10), max=cv.TimePeriod(seconds=60)),
        ),
        cv.Optional(CONF_HTTP_PORT, default=80): cv.port,
        cv.Optional(CONF_MAX_RUNTIME, default="20min"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(minutes=2), max=cv.TimePeriod(minutes=PAD_MAX_RUNTIME_LIMIT_MIN)),
        ),
        cv.Optional(CONF_GAME): cv.Schema(
            {
                cv.Required(CONF_ENGINE): cv.one_of("doom", lower=True),
                cv.Optional(CONF_AUTOPLAY, default=False): cv.boolean,
                cv.Optional(CONF_ZONE_MB, default=4): cv.int_range(min=2, max=6),
                cv.Optional(CONF_PICTURE, default=AUTO): _per_layout(PICTURES),
                cv.Optional(CONF_VIEW, default=AUTO): _per_layout(VIEWS),
            }
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


def _limits(config):
    lo, hi, d = config[CONF_MIN_BRIGHTNESS], config[CONF_MAX_BRIGHTNESS], config[CONF_DEFAULT_BRIGHTNESS]
    if not lo <= d <= hi:
        raise cv.Invalid("arcade: need min_brightness <= default_brightness <= max_brightness")
    return config


def _runtime_cap(config):
    has_pad = CONF_ARCADE_PAD in fv.full_config.get()
    if not has_pad and config[CONF_MAX_RUNTIME].total_milliseconds > MAX_RUNTIME_LIMIT_MIN * 60000:
        raise cv.Invalid(f"arcade: max_runtime above {MAX_RUNTIME_LIMIT_MIN}min needs arcade_pad")
    if has_pad and CONF_GAME not in config:
        raise cv.Invalid("arcade: arcade_pad needs the game block")
    return config


def _game_needs_flash_rodata(config):
    if CONF_GAME not in config:
        return config
    advanced = fv.full_config.get().get("esp32", {}).get("framework", {}).get("advanced", {})
    if advanced.get("execute_from_psram", False):
        raise cv.Invalid("arcade: the game build needs esp32 framework advanced execute_from_psram: false")
    folder = PAD_COMPONENT_DIR if CONF_ARCADE_PAD in fv.full_config.get() else GAME_COMPONENT_DIR
    if not (folder / "CMakeLists.txt").is_file():
        raise cv.Invalid(f"arcade: missing {folder}")
    return config


# PANEL_BITS in engine/pd_picture.h.
PANEL_BITS = 8


def _panel_bits(config):
    """The picture model assumes the driver's 8 bit planes."""
    for display in fv.full_config.get().get("display", []) or []:
        if display.get(CONF_ID) != config[CONF_DISPLAY_ID]:
            continue
        bits = display.get("bit_depth", PANEL_BITS)
        if bits != PANEL_BITS:
            raise cv.Invalid(f"arcade: the hub75 display needs bit_depth: {PANEL_BITS}, not {bits}")
    return config


FINAL_VALIDATE_SCHEMA = cv.All(_only_allowed, _limits, _runtime_cap, _game_needs_flash_rodata, _panel_bits)


def FILTER_SOURCE_FILES() -> list[str]:
    # The controller build brings its own game glue.
    if any(d.name == "USE_ARCADE_PAD" for d in CORE.defines):
        return ["doom_game.cpp"]
    return []


@coroutine_with_priority(CoroPriority.FINAL)
async def _use_patched_hub75():
    # After hub75's own registry request.
    esp32.add_idf_component(name=HUB75_COMPONENT, path=str(HUB75_COMPONENT_DIR))


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    display = await cg.get_variable(config[CONF_DISPLAY_ID])
    cg.add(var.set_display(display))
    target = image_target(config)
    version = image_version(target)
    cg.add(var.set_version(f"{IMAGE_MARKER}-{target}", ARCADE_VERSION))
    # The marker Pulse's launch button checks.
    esp32.add_idf_sdkconfig_option("CONFIG_APP_PROJECT_VER_FROM_CONFIG", True)
    esp32.add_idf_sdkconfig_option("CONFIG_APP_PROJECT_VER", version)
    cg.add(
        var.set_brightness_limits(
            config[CONF_MIN_BRIGHTNESS], config[CONF_MAX_BRIGHTNESS], config[CONF_DEFAULT_BRIGHTNESS]
        )
    )
    cg.add(var.set_wifi_timeout(config[CONF_WIFI_TIMEOUT].total_milliseconds))
    cg.add(var.set_loop_guard(config[CONF_LOOP_GUARD].total_milliseconds))
    cg.add(var.set_http_port(config[CONF_HTTP_PORT]))
    cg.add(var.set_max_runtime(config[CONF_MAX_RUNTIME].total_milliseconds))

    esp32.request_wifi()
    esp32.include_builtin_idf_component("esp_http_server")
    logger.request_log_listener()
    # Compiles out the mark-valid call in arch_init().
    cg.add_define("USE_OTA_ROLLBACK")
    for sym in WRAPPED:
        cg.add_build_flag(f"-Wl,--wrap={sym}")
    cg.add_build_flag("-Wl,--undefined=__wrap_app_main")
    # Keeps Pulse's boot log reserve, see blackbox.cpp.
    cg.add_build_flag("-Wl,--undefined=arcade_pulse_rtc_keep")
    for name, value in SAFETY_SDKCONFIG.items():
        esp32.add_idf_sdkconfig_option(name, value)
    CORE.add_job(_use_patched_hub75)

    if game := config.get(CONF_GAME):
        cg.add_define("USE_ARCADE_DOOM")
        cg.add(var.set_game(game[CONF_AUTOPLAY], game[CONF_ZONE_MB]))
        for slot, layout in enumerate(LAYOUTS):
            picture, view = game[CONF_PICTURE][layout], game[CONF_VIEW][layout]
            cg.add(
                var.set_layout_choice(
                    slot,
                    -1 if picture == AUTO else PICTURES.index(picture),
                    -1 if view == AUTO else VIEWS.index(view),
                )
            )
        if CONF_ARCADE_PAD in CORE.config:
            esp32.add_idf_component(name=PAD_COMPONENT, path=str(PAD_COMPONENT_DIR))
        else:
            esp32.add_idf_component(name=GAME_COMPONENT, path=str(GAME_COMPONENT_DIR))
        for name, value in GAME_SDKCONFIG.items():
            esp32.add_idf_sdkconfig_option(name, value)
