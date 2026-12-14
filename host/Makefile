# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
# Host build of engine and backend: make -C host run
CC ?= cc
CXX ?= c++
CORE_DIR = ../third_party/doomgeneric/doomgeneric
ENGINE_DIR = ../engine
WAD ?= ../gamedata/pulse-e1m1-e1m6.wad
BUILD = build
OUT = out

DEFS = -DCMAP256 -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200
CORE_CFLAGS = -O2 -g -w -std=gnu99 $(DEFS) -I$(ENGINE_DIR) -I$(CORE_DIR) -include $(ENGINE_DIR)/pd_libc.h
PORT_CFLAGS = -O2 -g -Wall -Wextra -Wno-unused-parameter -std=gnu99 $(DEFS) -I$(ENGINE_DIR) -I$(CORE_DIR)
HUB75_INC = ../third_party/esp-hub75/include
CXXFLAGS = -O2 -g -std=c++20 -Wall -Wextra -I$(ENGINE_DIR) -I$(HUB75_INC)

CORE_SRCS := $(shell cat $(ENGINE_DIR)/core_sources.txt)
CORE_OBJS := $(addprefix $(BUILD)/core/,$(CORE_SRCS:.c=.o))

all: $(BUILD)/doom_host

# Menu patches pass through pd_port.c for the menu view.
$(BUILD)/core/m_menu.o: CORE_CFLAGS += -DV_DrawPatchDirect=pd_menu_patch

$(BUILD)/core/%.o: $(CORE_DIR)/%.c $(ENGINE_DIR)/pd_libc.h $(ENGINE_DIR)/doomgeneric.h
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -c $< -o $@

$(BUILD)/pd_port.o: $(ENGINE_DIR)/pd_port.c $(ENGINE_DIR)/pd_port.h $(ENGINE_DIR)/pd_keys.h $(ENGINE_DIR)/pd_menu.h
	@mkdir -p $(BUILD)
	$(CC) $(PORT_CFLAGS) -c $< -o $@

$(BUILD)/host_main.o: host_main.cpp png.h $(ENGINE_DIR)/pd_scale.h $(ENGINE_DIR)/pd_port.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/doom_host: $(CORE_OBJS) $(BUILD)/pd_port.o $(BUILD)/host_main.o
	$(CXX) $^ -o $@ -lm

$(BUILD)/exit_main.o: exit_main.cpp $(ENGINE_DIR)/pd_keys.h $(ENGINE_DIR)/pd_port.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/doom_exit: $(CORE_OBJS) $(BUILD)/pd_port.o $(BUILD)/exit_main.o
	$(CXX) $^ -o $@ -lm

# Demo attract run: title, demo, pages; twelve 128x128 frames.
run: $(BUILD)/doom_host
	mkdir -p $(OUT)
	./$(BUILD)/doom_host --wad $(WAD) --out $(OUT) --tics 3600 --dumps 12 --full

# Fallback self-running mode, as on the panel with autoplay.
run-autoplay: $(BUILD)/doom_host
	mkdir -p $(OUT)
	./$(BUILD)/doom_host --wad $(WAD) --out $(OUT) --prefix autoplay --autoplay --tics 2100 --dumps 6 --full

# Other panel sizes, same run.
run-sizes: $(BUILD)/doom_host
	mkdir -p $(OUT)
	./$(BUILD)/doom_host --wad $(WAD) --out $(OUT) --prefix sizes --tics 1200 --dumps 3 --first-dump 400 \
	  --size 128x128 --size 128x64 --size 64x64 --size 192x64 --size 256x64

# Menu quit and save must reach the fatal hook.
check-exits: $(BUILD)/doom_exit
	./$(BUILD)/doom_exit $(WAD) quit
	./$(BUILD)/doom_exit $(WAD) save

# Controller build: i_input.c reads keys through pd_pad.c.
PAD_CORE_OBJS := $(filter-out $(BUILD)/core/i_input.o,$(CORE_OBJS))
PAD_INC = -I../components/arcade_pad

$(BUILD)/pad/i_input.o: $(CORE_DIR)/i_input.c $(ENGINE_DIR)/pd_libc.h $(ENGINE_DIR)/doomgeneric.h
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -DDG_GetKey=pd_pad_get_key -c $< -o $@

$(BUILD)/pad/pd_pad.o: $(ENGINE_DIR)/pd_pad.c $(ENGINE_DIR)/pd_pad.h $(ENGINE_DIR)/pd_keys.h
	@mkdir -p $(dir $@)
	$(CC) $(PORT_CFLAGS) -c $< -o $@

$(BUILD)/pad/pd_info.o: $(ENGINE_DIR)/pd_info.c $(ENGINE_DIR)/pd_pad.h
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -c $< -o $@

$(BUILD)/pad/pad_hooks.o: pad_hooks.c
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -c $< -o $@

$(BUILD)/pad/pad_main.o: pad_main.cpp png.h $(ENGINE_DIR)/pd_menu.h $(ENGINE_DIR)/pd_pad.h $(ENGINE_DIR)/pd_picture.h $(HUB75_INC)/hub75_oe_weights.h ../components/arcade_pad/pad_blit.h ../components/arcade_pad/pad_overlay.h ../components/arcade_pad/xbox_report.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(PAD_INC) -c $< -o $@

$(BUILD)/doom_pad_host: $(PAD_CORE_OBJS) $(BUILD)/pad/i_input.o $(BUILD)/pd_port.o $(BUILD)/pad/pd_pad.o $(BUILD)/pad/pd_info.o $(BUILD)/pad/pad_hooks.o $(BUILD)/pad/pad_main.o
	$(CXX) $^ -o $@ -lm

# Scripted controller: title, new game, walk, fire, two level exits.
run-pad: $(BUILD)/doom_pad_host
	mkdir -p $(OUT)
	./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT) --prefix pad --script pad_script.txt --tics 2800 \
	  --frame-ms 72 --dump 20 --dump 160 --dump 230 --dump 300 --dump 410 --dump 470 --dump 540 --dump 595 --dump 630 \
	  --dump 820 --dump 920 --dump 1050 --dump 1300 --dump 1460 --dump 1850 --dump 2100 --dump 2250 \
	  --dump 2640 --dump 2760

# Every preset and view, per layout, two scenes.
PICTURE_SIZES = 128x128 64x64 128x64 192x64 256x64
run-picture: $(BUILD)/doom_pad_host
	for s in $(PICTURE_SIZES); do mkdir -p $(OUT)/picture/$$s/scene2 && \
	  ./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/picture/$$s --prefix pad --script pad_script.txt \
	    --tics 560 --frame-ms 72 --size $$s --picture-at 470 --picture-out $(OUT)/picture/$$s && \
	  ./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/picture/$$s/scene2 --prefix pad --script pad_script.txt \
	    --tics 2150 --frame-ms 72 --size $$s --picture-at 2110 --picture-out $(OUT)/picture/$$s/scene2 || exit 1; \
	  for f in contact.png contact-emitted.png default.png default-emitted.png prompts-emitted.png \
	    scene2/contact-emitted.png scene2/prompts-emitted.png; do \
	    test -f $(OUT)/picture/$$s/$$f || { echo "FAIL: missing $$s/$$f"; exit 1; }; done; \
	  grep "^default" $(OUT)/picture/$$s/picture-run.txt; done
	echo "PASS: picture set"

# Each menu in the menu view per layout, plus sheets.
# Each "menu view on" line must match host/expected/menu-<size>.txt.
MENU_SIZES = 128x128 64x64 256x64 128x64 192x64
MENU_DUMPS = 210 250 270 310 330 350 370 390 410 480 500 520 550 620 640 660 680 740 760 780 800 860 900 980
run-menu: $(BUILD)/doom_pad_host
	for s in $(MENU_SIZES); do rm -rf $(OUT)/menu/$$s && mkdir -p $(OUT)/menu/$$s && \
	  ./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/menu/$$s --prefix menu --script pad_menu_script.txt \
	    --tics 1020 --size $$s $(addprefix --dump ,$(MENU_DUMPS)) --sheet $(OUT)/menu/sheet-$$s.png && \
	  grep "menu view on" $(OUT)/menu/$$s/menu-run.txt > $(OUT)/menu/$$s/menu-view.txt && \
	  diff -u expected/menu-$$s.txt $(OUT)/menu/$$s/menu-view.txt || { echo "FAIL: menu view $$s"; exit 1; }; \
	done
	echo "PASS: menu view"

# A title press during a page change still starts E1M1.
check-pad-start: $(BUILD)/doom_pad_host
	mkdir -p $(OUT)/check
	for fm in 30 90; do for s in 128x128 64x64; do \
	  ./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/check --prefix start$$fm-$$s --script pad_start_script.txt \
	    --tics 1000 --frame-ms $$fm --size $$s && grep -q "level E1M1" $(OUT)/check/start$$fm-$$s-run.txt \
	    && echo "PASS: title press at frame-ms $$fm starts E1M1 on $$s" || { echo "FAIL: frame-ms $$fm $$s"; exit 1; }; \
	done; done
	./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/check --prefix trigger --script pad_trigger_script.txt --tics 400
	grep -q "level E1M1" $(OUT)/check/trigger-run.txt && echo "PASS: right trigger starts E1M1"

# Y confirms the menu's quit question: fatal hook.
check-pad-yes: $(BUILD)/doom_pad_host
	mkdir -p $(OUT)/check
	for s in 128x128 64x64; do \
	  ! ./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/check --prefix yes-$$s --script pad_yes_script.txt \
	    --tics 900 --size $$s && grep -q "FATAL" $(OUT)/check/yes-$$s-run.txt && \
	  echo "PASS: Y confirms quit on $$s" || { echo "FAIL: Y quit on $$s"; exit 1; }; done

# Screen Size slider after a view change: no crash.
check-pad-size: $(BUILD)/doom_pad_host
	mkdir -p $(OUT)/check
	./$(BUILD)/doom_pad_host --wad $(WAD) --out $(OUT)/check --prefix size --script pad_size_script.txt --tics 900
	! grep -q "FATAL" $(OUT)/check/size-run.txt && grep -q "view CROP" $(OUT)/check/size-run.txt && \
	  echo "PASS: Screen Size after a view change"

clean:
	rm -rf $(BUILD)

.PHONY: all run run-autoplay run-sizes run-pad run-picture run-menu check-exits check-pad-start check-pad-yes check-pad-size clean
