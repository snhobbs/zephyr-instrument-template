# lfs_disk — minimal sysbuild domain for the LittleFS disk image.
#
# This project contains no source code.  Its only output is runners.yaml,
# which tells west flash how to program disk.hex into the external SPI NOR
# flash using the same runner/probe setup as the main firmware.
#
# Variables injected by sysbuild.cmake:
#   LFS_HEX_PATH      — absolute path to disk.hex (built by main app)
#   LFS_FLASH_RUNNER  — west runner name (e.g. "linkserver")
#   LFS_BOARD_DIR     — board directory (for the runner's board_dir field)

cmake_minimum_required(VERSION 3.20)
project(lfs_disk NONE)

if(NOT DEFINED LFS_HEX_PATH)
  message(FATAL_ERROR "lfs_disk: LFS_HEX_PATH not set")
endif()
if(NOT DEFINED LFS_FLASH_RUNNER)
  message(FATAL_ERROR "lfs_disk: LFS_FLASH_RUNNER not set")
endif()

# Generate runners.yaml in the binary dir so west flash can find it.
configure_file(
  "${CMAKE_CURRENT_LIST_DIR}/runners.yaml.in"
  "${CMAKE_CURRENT_BINARY_DIR}/runners.yaml"
  @ONLY
)
