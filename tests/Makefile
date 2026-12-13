# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
# Host tests: make -C tests
# PULSE_DIR: a Pulse checkout, default beside this repo.
# HUB75_DIR: esp-hub75 driver, from any compile or a clone.
PULSE_DIR ?= ../../gameday-scoreboard-main
HUB75_DIR ?= $(firstword $(wildcard ../.esphome/build/*/managed_components/esphome__esp-hub75) ../../esp-hub75/components/hub75)

CXX ?= c++
CXXFLAGS ?= -std=c++20 -O1 -g -Wall -Wextra -Werror
INC = -I../components/arcade -I../engine -I.
CORE_DIR = ../third_party/doomgeneric/doomgeneric

TESTS = test_layout test_bmp test_settings test_pattern test_scale test_keys test_pad test_picture test_timers test_blackbox
BUILD = build

all: $(addprefix run-,$(TESTS))

$(BUILD):
	mkdir -p $(BUILD)

pulse-check:
	@test -f $(PULSE_DIR)/components/gameday/guard.h || { \
	  echo "PULSE_DIR=$(PULSE_DIR) is not a Pulse checkout." >&2; \
	  echo "Clone https://github.com/ApolloAutomation/gameday-scoreboard-main (tested at v2026.12.1)" >&2; \
	  echo "beside this repo, or pass PULSE_DIR=<path to the clone>." >&2; exit 1; }

hub75-check:
	@test -f $(HUB75_DIR)/src/panels/panel_layout.h || { \
	  echo "HUB75_DIR=$(HUB75_DIR) has no esp-hub75 driver." >&2; \
	  echo "Compile any arcade YAML once, or clone https://github.com/esphome-libs/esp-hub75" >&2; \
	  echo "at a3347e9284297862b168d8b0c72cceea67a4021d (0.3.5) and pass HUB75_DIR=<clone>/components/hub75." >&2; exit 1; }

$(BUILD)/test_layout: test_layout.cpp | $(BUILD) hub75-check
	$(CXX) $(CXXFLAGS) $(INC) -Istubs -I$(HUB75_DIR)/include -I$(HUB75_DIR)/src/panels $< -o $@

$(BUILD)/test_settings: test_settings.cpp | $(BUILD) pulse-check
	$(CXX) $(CXXFLAGS) $(INC) -I$(PULSE_DIR)/components/saved_networks -I$(PULSE_DIR)/components/panel_layout -I$(PULSE_DIR)/components/gameday $< -o $@

$(BUILD)/test_keys: test_keys.cpp ../engine/pd_keys.h ../components/arcade/key_query.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) -I$(CORE_DIR) -pthread $< -o $@

$(BUILD)/test_picture: test_picture.cpp ../engine/pd_picture.h ../engine/pd_scale.h ../components/arcade_pad/pad_blit.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) -I../components/arcade_pad $< -o $@

$(BUILD)/test_pad: test_pad.cpp ../engine/pd_pad.h ../engine/pd_picture.h ../components/arcade_pad/xbox_report.h ../components/arcade_pad/pad_blit.h ../components/arcade_pad/pad_overlay.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) -I../components/arcade_pad $< -o $@

$(BUILD)/test_timers: test_timers.cpp ../engine/pd_pad.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

$(BUILD)/test_blackbox: test_blackbox.cpp ../components/arcade/bb_record.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

$(BUILD)/test_scale: test_scale.cpp ../engine/pd_scale.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

$(BUILD)/%: %.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(INC) $< -o $@

run-%: $(BUILD)/%
	./$<

clean:
	rm -rf $(BUILD)

.PHONY: all clean pulse-check hub75-check

.SECONDARY:
