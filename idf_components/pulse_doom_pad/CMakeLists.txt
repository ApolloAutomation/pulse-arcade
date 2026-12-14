# Pulse Arcade
# Copyright (C) 2026 Apollo Automation
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This program is free software: you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the Free
# Software Foundation, either version 3 of the License, or (at your option)
# any later version. See the LICENSE file at the top of this project.
# Controller build of the engine: pulse_doom plus pd_pad.c.
set(PD_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
set(PD_CORE "${PD_ROOT}/third_party/doomgeneric/doomgeneric")
set(PD_ENGINE "${PD_ROOT}/engine")
set(PD_BASE "${CMAKE_CURRENT_LIST_DIR}/../pulse_doom")

file(STRINGS "${PD_ENGINE}/core_sources.txt" pd_core_names)
set(pd_core_srcs "")
foreach(name ${pd_core_names})
  list(APPEND pd_core_srcs "${PD_CORE}/${name}")
endforeach()

idf_component_register(
  SRCS ${pd_core_srcs} "${PD_ENGINE}/pd_port.c" "${PD_ENGINE}/pd_pad.c" "${PD_ENGINE}/pd_info.c"
       "${PD_BASE}/pd_idf.c"
  INCLUDE_DIRS "${PD_ENGINE}" "${PD_BASE}/include"
  PRIV_INCLUDE_DIRS "${PD_CORE}"
  PRIV_REQUIRES heap
  EMBED_FILES "${PD_ROOT}/gamedata/pulse-e1m1-e1m6.wad"
  LDFRAGMENTS "linker.lf"
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
  CMAP256 DOOMGENERIC_RESX=320 DOOMGENERIC_RESY=200 PD_PSRAM_HEAP)
set_source_files_properties(${pd_core_srcs} "${PD_ENGINE}/pd_info.c" PROPERTIES
  COMPILE_OPTIONS "-w;-include;${PD_ENGINE}/pd_libc.h")
# Keys and turning come through pd_pad.c first.
set_source_files_properties("${PD_CORE}/i_input.c" PROPERTIES
  COMPILE_DEFINITIONS "DG_GetKey=pd_pad_get_key")
# Menu patches pass through pd_port.c for the menu view.
set_source_files_properties("${PD_CORE}/m_menu.c" PROPERTIES
  COMPILE_DEFINITIONS "V_DrawPatchDirect=pd_menu_patch")
