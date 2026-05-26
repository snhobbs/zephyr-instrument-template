# sysbuild.cmake — multi-image flash configuration
#
# Registers the LittleFS disk image (disk.hex) as a separate flash domain so
# that `west flash` programs both the firmware and the filesystem in one step:
#
#   west flash --runner linkserver
#     1. mcuboot           (MCU internal flash)
#     2. zephyr-instrument-template  (MCU internal flash, signed)
#     3. lfs_disk          (external W25Q64 via FlexSPI @ 0x10000000)
#
# NOTE: disk.hex is NOT processed by MCUboot — it is a raw LittleFS image
# flashed directly to the external SPI NOR partition.  MCUboot only handles
# the signed firmware images.  For runtime filesystem updates use mcumgr:
#
#   mcumgr --conntype udp --connstring <ip>:1337 \
#       fs upload ./index.html /disk/www/index.html

include(ExternalProject)

# Board-specific flash configuration for lfs_disk.
# Add an elseif() block here when porting to a new board.
if(BOARD MATCHES "frdm_mcxn947")
  set(LFS_FLASH_RUNNER "linkserver")
  # disk.hex embeds the flash address (0x10000000) in its Intel HEX records,
  # so linkserver loads it to the correct location automatically.
  set(LFS_BOARD_DIR "${ZEPHYR_BASE}/../deps/zephyr/boards/nxp/frdm_mcxn947")
  # Resolve to an absolute path (ZEPHYR_BASE may itself be relative)
  get_filename_component(LFS_BOARD_DIR "${LFS_BOARD_DIR}" ABSOLUTE)
  if(NOT EXISTS "${LFS_BOARD_DIR}")
    # Fall back to ZEPHYR_BASE/boards/... if the deps layout differs
    set(LFS_BOARD_DIR "${ZEPHYR_BASE}/boards/nxp/frdm_mcxn947")
  endif()
endif()

if(DEFINED LFS_FLASH_RUNNER)
  # disk.hex is generated inside the main app's binary directory.
  set(LFS_HEX_PATH "${CMAKE_BINARY_DIR}/${DEFAULT_IMAGE}/disk.hex")

  # The lfs_disk project has no source code — it just generates runners.yaml
  # so west flash knows how to program disk.hex.
  ExternalProject_Add(lfs_disk
    SOURCE_DIR  "${CMAKE_CURRENT_LIST_DIR}/lfs_disk"
    BINARY_DIR  "${CMAKE_BINARY_DIR}/lfs_disk"
    CMAKE_ARGS
      -DLFS_HEX_PATH=${LFS_HEX_PATH}
      -DLFS_FLASH_RUNNER=${LFS_FLASH_RUNNER}
      -DLFS_BOARD_DIR=${LFS_BOARD_DIR}
    BUILD_ALWAYS  True
    INSTALL_COMMAND ""
    USES_TERMINAL_BUILD True
  )

  # Register as a sysbuild domain so it appears in domains.yaml / west flash.
  set_property(GLOBAL APPEND PROPERTY IMAGES lfs_disk)

  # Flash lfs_disk after the main application (firmware first, then filesystem).
  sysbuild_add_dependencies(FLASH lfs_disk ${DEFAULT_IMAGE})

  # Expose flash_disk at the sysbuild level so
  #   west build -t flash_disk
  # works even when sysbuild is active.  Flashes only the lfs_disk domain.
  find_program(WEST_EXE west REQUIRED)
  add_custom_target(flash_disk
    COMMAND ${WEST_EXE} flash --no-rebuild --domain lfs_disk
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Flashing LittleFS disk image (lfs_disk domain)"
    USES_TERMINAL
  )
endif()

# ---------------------------------------------------------------------------
# Forwarding targets — delegate app-level targets into the sysbuild root so
# they are accessible with `west build -t <target>`.
#
# disk.img/disk.hex are built automatically during `west build` (they are a
# dependency of zephyr_final inside the app's CMakeLists.txt), so you rarely
# need to run lfs_image manually.  These targets are provided for convenience:
#
#   west build -t lfs_image   — rebuild disk.img/disk.hex from www/ sources
#   west build -t scpi_docs   — regenerate docs/scpi_manual.md/.html
# ---------------------------------------------------------------------------
# find_program without REQUIRED so configure succeeds on hosts where ninja is
# not on PATH (e.g. minimal CI containers).  The forwarding targets below will
# simply print an error at build time if ninja is truly absent; the main build
# is unaffected because zephyr_final's dependency is inside the app's own
# CMakeLists.txt (which already uses CMAKE_MAKE_PROGRAM, always set by west).
find_program(NINJA_EXE ninja)
if(NOT NINJA_EXE)
  message(WARNING "ninja not found — 'west build -t lfs_image' and "
                  "'west build -t scpi_docs' forwarding targets will not work. "
                  "Install ninja or invoke the targets directly in the app build dir.")
  # Use a stub so add_custom_target definitions below don't break configure.
  set(NINJA_EXE "ninja")
endif()

add_custom_target(lfs_image
  COMMAND ${NINJA_EXE} -C ${CMAKE_BINARY_DIR}/${DEFAULT_IMAGE} lfs_image
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
  COMMENT "Rebuilding LittleFS disk image (forwarded to app-level lfs_image)"
  USES_TERMINAL
)

add_custom_target(scpi_docs
  COMMAND ${NINJA_EXE} -C ${CMAKE_BINARY_DIR}/${DEFAULT_IMAGE} scpi_docs
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
  COMMENT "Regenerating SCPI documentation (forwarded to app-level scpi_docs)"
  USES_TERMINAL
)
