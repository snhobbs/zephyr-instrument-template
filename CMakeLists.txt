# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Board cmake sidecar — sets APP_CLASS (the connectivity class for this board).
# BOARD uses '/' separators; conf/cmake filenames use '_'. Sidecar is optional:
# if absent, APP_CLASS defaults to uart_only.
if(DEFINED BOARD)
	string(REPLACE "/" "_" _board_name "${BOARD}")
	set(_board_cmake "${CMAKE_CURRENT_LIST_DIR}/boards/${_board_name}.cmake")
	if(EXISTS "${_board_cmake}")
		include("${_board_cmake}")
	endif()
endif()

if(NOT DEFINED APP_CLASS)
	message(
				WARNING
						"No boards/${_board_name}.cmake — APP_CLASS not set, defaulting to uart_only. "
						"Create boards/${_board_name}.cmake with: set(APP_CLASS \"uart_only\")")
	set(APP_CLASS "uart_only")
endif()

set(_class_conf "${CMAKE_CURRENT_LIST_DIR}/confs/classes/${APP_CLASS}.conf")
if(NOT EXISTS "${_class_conf}")
	message(FATAL_ERROR "Class conf not found: confs/classes/${APP_CLASS}.conf. "
																						"Check APP_CLASS in boards/${_board_name}.cmake.")
endif()

# Always-loaded fragments: C++, logging, shell baseline
set(_extra_conf
				${_class_conf} ${CMAKE_CURRENT_LIST_DIR}/confs/cpp.conf
				${CMAKE_CURRENT_LIST_DIR}/confs/logging.conf
				${CMAKE_CURRENT_LIST_DIR}/confs/shell.conf)

# Board cmake sidecar declares which feature conf fragments to load via
# APP_CONF_FRAGMENTS (a list of names without path or extension, e.g.
# "networking http mcumgr usb").
foreach(_frag ${APP_CONF_FRAGMENTS})
	set(_frag_path "${CMAKE_CURRENT_LIST_DIR}/confs/${_frag}.conf")
	if(NOT EXISTS "${_frag_path}")
		message(FATAL_ERROR "Conf fragment not found: confs/${_frag}.conf "
																								"(declared in boards/${_board_name}.cmake)")
	endif()
	list(APPEND _extra_conf "${_frag_path}")
endforeach()

if(DEFINED SYSBUILD)
	# MCUboot image-management additions on top of base mcumgr
	list(APPEND _extra_conf ${CMAKE_CURRENT_LIST_DIR}/confs/mcumgr_mcuboot.conf)
endif()

# FORCE ensures a changed list replaces any stale cached value from previous
# builds that used a different conf set.
set(EXTRA_CONF_FILE
				${_extra_conf}
				CACHE STRING "Zephyr configuration files" FORCE)
#
# project must be after find_package(Zephyr ...) All constants used by the
# Zephyr build must be before.
#
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(instrument)
zephyr_library_sources(src/main.cpp)
zephyr_library_sources_ifdef(CONFIG_APP_BLINKY src/led.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI src/scpi/scpi_commands.c)
# scpi_help.c contains only the runtime Markdown/HTML generator and the
# "scpi_manual" shell command.  It is not needed for the HTTP server, which
# streams pre-built files from LittleFS.  Compile it only when the shell is
# present so it never enters an HTTP-only build.
if(CONFIG_APP_SCPI AND CONFIG_SHELL)
	zephyr_library_sources(src/scpi/scpi_help.c)
endif()
zephyr_library_sources_ifdef(CONFIG_APP_SCPI_CONSOLE src/scpi/scpi_console.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI_TCP src/scpi/scpi_tcp.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI_SERIAL src/scpi/scpi_serial.c)
zephyr_library_sources_ifdef(CONFIG_APP_HTTP_SERVER src/http/http_server.c)
zephyr_linker_sources_ifdef(CONFIG_APP_HTTP_SERVER ROM_SECTIONS sections-rom.ld)
zephyr_library_sources_ifdef(CONFIG_SETTINGS src/settings.c)
if(CONFIG_SETTINGS
			AND CONFIG_SHELL
			AND CONFIG_NETWORKING)
	zephyr_library_sources(src/net_shell.c)
endif()
zephyr_library_sources_ifdef(CONFIG_APP_LOG_NET src/log_net.c)
zephyr_library_sources_ifdef(CONFIG_APP_TCP_UART src/uart_tcp/uart_tcp.c)
zephyr_library_sources_ifdef(CONFIG_APP_TIME_SYNC src/time_sync.c)
zephyr_library_sources_ifdef(CONFIG_USB_DEVICE_STACK_NEXT src/usb/usbd_init.c)
zephyr_library_sources_ifdef(CONFIG_USBD_TMC src/usb/usbd_tmc.c)
zephyr_library_sources_ifdef(CONFIG_APP_SCPI_USBTMC src/scpi/scpi_usbtmc.c)
target_sources(app PRIVATE ${app_sources})
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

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

# ---------------------------------------------------------------------------
# SCPI documentation target
#
# Generates docs/scpi_manual.md and docs/scpi_manual.html by running
# scripts/scpi_manual.py against src/scpi/scpi_commands.c.
#
# Build with:  cmake --build <build_dir> --target scpi_docs
# ---------------------------------------------------------------------------
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(SCPI_MANUAL_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/scripts/scpi_manual.py)
set(SCPI_COMMANDS_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src/scpi/scpi_commands.c)
# docs/ copies stay in the source tree (version-controlled reference).
set(SCPI_OUT_MD ${CMAKE_CURRENT_SOURCE_DIR}/docs/scpi_manual.md)
set(SCPI_OUT_HTML ${CMAKE_CURRENT_SOURCE_DIR}/docs/scpi_manual.html)
# www/ copy is a build artifact — goes to the binary dir, never committed.
set(SCPI_WWW_HTML ${CMAKE_CURRENT_BINARY_DIR}/www/index.html)

add_custom_command(
		OUTPUT ${SCPI_OUT_MD} ${SCPI_OUT_HTML} ${SCPI_WWW_HTML}
		COMMAND
				${Python3_EXECUTABLE} ${SCPI_MANUAL_SCRIPT} --source ${SCPI_COMMANDS_SRC}
				--out-md ${SCPI_OUT_MD} --out-html ${SCPI_OUT_HTML}
		COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/www
		COMMAND ${CMAKE_COMMAND} -E copy ${SCPI_OUT_HTML} ${SCPI_WWW_HTML}
		DEPENDS ${SCPI_MANUAL_SCRIPT} ${SCPI_COMMANDS_SRC}
		COMMENT "Generating SCPI programming manual → docs/ and build/www/"
		VERBATIM)

add_custom_target(scpi_docs DEPENDS ${SCPI_OUT_MD} ${SCPI_OUT_HTML}
																																				${SCPI_WWW_HTML})

# include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/lfs_targets.cmake)
