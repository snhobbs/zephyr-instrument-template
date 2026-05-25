# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# set(CONF_FILE ${CMAKE_CURRENT_LIST_DIR}/prj.conf)
set(EXTRA_CONF_FILE
    ${CMAKE_CURRENT_LIST_DIR}/confs/cpp.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/logging.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/shell.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/usb.conf
    ${CMAKE_CURRENT_LIST_DIR}/confs/networking.conf
    CACHE STRING "Zephyr configuration files")

if(DEFINED SYSBUILD)
  # In sysbuild (MCUboot) builds, enable MCUmgr base + OTA image management
  list(APPEND EXTRA_CONF_FILE
       ${CMAKE_CURRENT_LIST_DIR}/confs/mcumgr.conf
       ${CMAKE_CURRENT_LIST_DIR}/confs/mcumgr_mcuboot.conf)
endif()
#
# project must be after find_package(Zephyr ...) All constants used by the
# Zephyr build must be before.
#
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(instrument)
zephyr_library_sources(src/main.cpp)
zephyr_library_sources_ifdef(CONFIG_APP_BLINKY src/led.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI src/scpi/scpi_commands.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI_CONSOLE src/scpi/scpi_console.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI_TCP src/scpi/scpi_tcp.c)
zephyr_library_sources_ifdef(CONFIG_SETTINGS src/settings.c)
zephyr_library_sources_ifdef(CONFIG_APP_LOG_NET src/log_net.c)
target_sources(app PRIVATE ${app_sources})

target_compile_options(
  app
  PRIVATE -Wall # All common warnings
          -Wextra # Extra warnings
          -Wpedantic # Strict ISO compliance
          -Wconversion # Implicit conversions
          -Wshadow # Variable shadowing
          -Wnon-virtual-dtor # Warn if class has virtual methods but no virtual
          # destructor
  # -Wold-style-cast   # Old-style casts (C-style)
)
