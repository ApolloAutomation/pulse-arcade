# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
"""Arcade controller build: an Xbox controller over Bluetooth LE (NimBLE central)."""

import esphome.codegen as cg
from esphome.components import esp32
import esphome.config_validation as cv
from esphome.const import CONF_ID

CODEOWNERS = []
DEPENDENCIES = ["arcade"]

CONF_ARCADE_ID = "arcade_id"
CONF_PLAY_MODE = "play_mode"
CONF_PLAY_MODE_AFTER = "play_mode_after"
CONF_IDLE_TIMEOUT = "idle_timeout"
CONF_NO_CONTROLLER_TIMEOUT = "no_controller_timeout"
CONF_QUIT_HOLD = "quit_hold"
CONF_CONTROLLER_IN_FLASH = "controller_in_flash"
CONF_BLUETOOTH_DELAY = "bluetooth_delay"
CONF_LEFT_STICK_STRAFE = "left_stick_strafe"
CONF_AIM_SPEED = "aim_speed"
CONF_AIM_CURVE = "aim_curve"

arcade_ns = cg.global_ns.namespace("arcade")
ArcadeProbe = arcade_ns.class_("ArcadeProbe", cg.Component)
ArcadePad = arcade_ns.class_("ArcadePad", cg.Component)

# Central only, one link, RAM bonds, PSRAM host memory.
BT_SDKCONFIG = {
    "CONFIG_BT_NIMBLE_ENABLED": True,
    "CONFIG_BT_BLUEDROID_ENABLED": False,
    "CONFIG_BT_CONTROLLER_ENABLED": True,
    "CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL": True,
    "CONFIG_BT_NIMBLE_STATIC_TO_DYNAMIC": True,
    "CONFIG_BT_NIMBLE_PINNED_TO_CORE_0": True,
    "CONFIG_BT_NIMBLE_ROLE_CENTRAL": True,
    "CONFIG_BT_NIMBLE_ROLE_OBSERVER": True,
    "CONFIG_BT_NIMBLE_ROLE_PERIPHERAL": False,
    "CONFIG_BT_NIMBLE_ROLE_BROADCASTER": False,
    "CONFIG_BT_NIMBLE_GATT_CLIENT": True,
    "CONFIG_BT_NIMBLE_GATT_SERVER": False,
    "CONFIG_BT_NIMBLE_MAX_CONNECTIONS": 1,
    "CONFIG_BT_NIMBLE_MAX_BONDS": 2,
    "CONFIG_BT_NIMBLE_MAX_CCCDS": 2,
    "CONFIG_BT_NIMBLE_SECURITY_ENABLE": True,
    "CONFIG_BT_NIMBLE_SM_SC": True,
    "CONFIG_BT_NIMBLE_SM_LEGACY": True,
    "CONFIG_BT_NIMBLE_NVS_PERSIST": False,
    "CONFIG_BT_NIMBLE_50_FEATURE_SUPPORT": False,
    "CONFIG_BT_NIMBLE_ENABLE_CONN_REATTEMPT": False,
    "CONFIG_BT_NIMBLE_GATT_MAX_PROCS": 4,
    "CONFIG_BT_NIMBLE_TRANSPORT_ACL_FROM_LL_COUNT": 8,
    "CONFIG_BT_NIMBLE_TRANSPORT_EVT_COUNT": 16,
    "CONFIG_BT_NIMBLE_LOG_LEVEL_ERROR": True,
    "CONFIG_BT_CTRL_PINNED_TO_CORE_0": True,
    "CONFIG_BT_CTRL_BLE_MAX_ACT": 2,
    "CONFIG_BT_CTRL_BLE_ADV": False,
    "CONFIG_BT_CTRL_DTM_ENABLE": False,
    "CONFIG_BT_CTRL_BLE_TEST": False,
    "CONFIG_BT_CTRL_BLE_SCAN": True,
    "CONFIG_BT_CTRL_BLE_MASTER": True,
    "CONFIG_BT_CTRL_BLE_SECURITY_ENABLE": True,
    "CONFIG_BT_CTRL_SCAN_DUPL_CACHE_SIZE": 20,
    "CONFIG_BT_CTRL_BLE_ADV_REPORT_FLOW_CTRL_NUM": 50,
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ArcadePad),
        cv.Required(CONF_ARCADE_ID): cv.use_id(ArcadeProbe),
        cv.Optional(CONF_PLAY_MODE, default=False): cv.boolean,
        cv.Optional(CONF_PLAY_MODE_AFTER, default="120s"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(seconds=30), max=cv.TimePeriod(minutes=10)),
        ),
        cv.Optional(CONF_IDLE_TIMEOUT, default="10min"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(minutes=1), max=cv.TimePeriod(minutes=30)),
        ),
        cv.Optional(CONF_NO_CONTROLLER_TIMEOUT, default="20min"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(minutes=2), max=cv.TimePeriod(minutes=60)),
        ),
        cv.Optional(CONF_QUIT_HOLD, default="2s"): cv.All(
            cv.positive_time_period_milliseconds,
            cv.Range(min=cv.TimePeriod(seconds=1), max=cv.TimePeriod(seconds=5)),
        ),
        # Wi-Fi, HTTP and the black box come up first.
        cv.Optional(CONF_BLUETOOTH_DELAY, default="8s"): cv.All(
            cv.time_period,
            cv.Range(min=cv.TimePeriod(seconds=0), max=cv.TimePeriod(seconds=120)),
        ),
        # Left stick x sidesteps; off: it does nothing.
        cv.Optional(CONF_LEFT_STICK_STRAFE, default=True): cv.boolean,
        # Right stick turn at full push, degrees per second.
        cv.Optional(CONF_AIM_SPEED, default=240): cv.int_range(min=60, max=720),
        # 1.0 linear; higher is finer near the centre.
        cv.Optional(CONF_AIM_CURVE, default=2.0): cv.float_range(min=1.0, max=3.0),
        # Frees about 20 KB of internal RAM; slower radio code.
        cv.Optional(CONF_CONTROLLER_IN_FLASH, default=False): cv.boolean,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    arcade = await cg.get_variable(config[CONF_ARCADE_ID])
    cg.add(var.set_arcade(arcade))
    cg.add(var.set_play_mode(config[CONF_PLAY_MODE], config[CONF_PLAY_MODE_AFTER].total_milliseconds))
    cg.add(
        var.set_timeouts(
            config[CONF_IDLE_TIMEOUT].total_milliseconds,
            config[CONF_NO_CONTROLLER_TIMEOUT].total_milliseconds,
            config[CONF_QUIT_HOLD].total_milliseconds,
        )
    )
    cg.add(var.set_bt_delay(config[CONF_BLUETOOTH_DELAY].total_milliseconds))
    cg.add(
        var.set_controls(
            config[CONF_LEFT_STICK_STRAFE],
            config[CONF_AIM_SPEED],
            int(round(config[CONF_AIM_CURVE] * 100)),
        )
    )
    cg.add_define("USE_ARCADE_PAD")
    for sym in ("esp_bt_controller_init", "esp_bt_controller_enable"):
        cg.add_build_flag(f"-Wl,--wrap={sym}")
    esp32.request_bluetooth()
    esp32.request_software_coexistence()
    for name, value in BT_SDKCONFIG.items():
        esp32.add_idf_sdkconfig_option(name, value)
    esp32.add_idf_sdkconfig_option("CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY", config[CONF_CONTROLLER_IN_FLASH])
