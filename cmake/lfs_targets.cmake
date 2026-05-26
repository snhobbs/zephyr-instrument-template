# SPDX-License-Identifier: Apache-2.0

# ---------------------------------------------------------------------------
# LittleFS disk image target
#
# Two www source layers are merged into /disk/www in the LFS image: 1. www/
# (source tree)  — hand-written static assets (CSS, JS, images …) 2. build/www/
# — generated files (index.html from scpi_manual.py) Generated files take
# precedence because they are packed second.
#
# LFS geometry must match the fstab node in the board overlay. Override on the
# command line or via a toolchain file if needed:
#
# cmake -DLFS_BLOCK_SIZE=4096 -DLFS_BLOCK_COUNT=2048 ...
#
# Board defaults (set below if not already defined): frdm_mcxn947  :
# block_size=4096, block_count=2048  (W25Q64, 8 MB) rp2350_eth    :
# block_size=4096, block_count=<auto> (4 MB flash, ~2.3 MB partition)
#
# Build with:  cmake --build <build_dir> --target lfs_image
# ---------------------------------------------------------------------------
set(LFS_MAKE_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/scripts/make_lfs_image.py)
set(LFS_IMAGE_OUT ${CMAKE_CURRENT_BINARY_DIR}/disk.img)
set(LFS_SRC_WWW_DIR ${CMAKE_CURRENT_SOURCE_DIR}/www)
set(LFS_BUILD_WWW_DIR ${CMAKE_CURRENT_BINARY_DIR}/www)

if(NOT DEFINED LFS_BLOCK_SIZE)
  set(LFS_BLOCK_SIZE 4096)
endif()

if(NOT DEFINED LFS_BLOCK_COUNT)
  if("${BOARD}" MATCHES "frdm_mcxn947")
    # W25Q64JVSSIQ: 8 MB / 4096 = 2048 blocks
    set(LFS_BLOCK_COUNT 2048)
  elseif("${BOARD}" MATCHES "rp2350_eth")
    # RP2350 4 MB flash; storage_partition ≈ 2.375 MB (0x260000) after two 512
    # KB app slots + 80 KB MCUboot = 2424832 bytes → 592 blocks
    set(LFS_BLOCK_COUNT 592)
  else()
    message(
      WARNING "LFS_BLOCK_COUNT not set for board '${BOARD}'.  "
              "Pass -DLFS_BLOCK_COUNT=<n> or the lfs_image target will fail.")
    set(LFS_BLOCK_COUNT 256)
  endif()
endif()

# Collect hand-written static assets so CMake reruns lfs_image when they change.
file(GLOB_RECURSE LFS_WWW_SRC_FILES CONFIGURE_DEPENDS "${LFS_SRC_WWW_DIR}/*")

add_custom_command(
  OUTPUT ${LFS_IMAGE_OUT}
  COMMAND
    ${Python3_EXECUTABLE} ${LFS_MAKE_SCRIPT} --block-size ${LFS_BLOCK_SIZE}
    --block-count ${LFS_BLOCK_COUNT} --read-size 1 --prog-size 256 --cache-size
    256 --lookahead 256 --output ${LFS_IMAGE_OUT} --dir
    ${LFS_SRC_WWW_DIR}:/disk/www --dir ${LFS_BUILD_WWW_DIR}:/disk/www
  DEPENDS ${LFS_MAKE_SCRIPT} ${LFS_WWW_SRC_FILES} scpi_docs
  COMMENT
    "Building LittleFS disk image (disk.img, ${LFS_BLOCK_COUNT} × ${LFS_BLOCK_SIZE}-byte blocks)"
  VERBATIM)

add_custom_target(lfs_image DEPENDS ${LFS_IMAGE_OUT})

# ---------------------------------------------------------------------------
# Auto-build: include disk.img in every west build
# ---------------------------------------------------------------------------
# logical_target_for_zephyr_elf is exported by Zephyr's CMakeLists.txt
# (via PARENT_SCOPE after add_subdirectory(${ZEPHYR_BASE} ...)).
# It is 'zephyr_final' when a kernel-generation pass exists (ARM/RISC-V) or
# 'zephyr_pre0' when it does not (native_sim POSIX arch).  Using the variable
# avoids a fatal CMake error on targets that skip the final linking stage.
add_dependencies(${logical_target_for_zephyr_elf} lfs_image)

# ---------------------------------------------------------------------------
# flash_disk target
#
# Converts disk.img → disk.hex (Intel HEX at the external flash base address)
# then flashes it via the board's normal west runner so all --override / probe
# args in runners.yaml are picked up automatically.
#
# Invoke with:
#
# west build -t flash_disk
#
# Only needed for initial board setup or after a chip erase.  For day-to-day
# www/ updates use mcumgr over UDP (no reflash, no rebuild):
#
# mcumgr --conntype udp --connstring <ip>:1337 \ fs upload ./index.html
# /disk/www/index.html
#
# LFS_FLASH_BASE must match the location that the board's runner uses for the
# external flash.  On frdm_mcxn947 this is the value in:
# --override=/device/memory/1/location=0x10000000  (runners.yaml)
# ---------------------------------------------------------------------------
if("${BOARD}" MATCHES "frdm_mcxn947")
  set(LFS_FLASH_RUNNER "linkserver")
  set(LFS_FLASH_BASE "0x10000000")
elseif("${BOARD}" MATCHES "rp2350_eth")
  # RP2350 internal flash; storage_partition follows the MCUboot app slots.
  # Adjust LFS_FLASH_BASE if your partition layout differs.
  set(LFS_FLASH_RUNNER "openocd")
  set(LFS_FLASH_BASE "0x100E0000")
endif()

if(DEFINED WEST AND DEFINED LFS_FLASH_RUNNER)
  set(LFS_HEX_OUT "${CMAKE_CURRENT_BINARY_DIR}/disk.hex")

  # objcopy wraps the raw binary in Intel HEX records at the given base address.
  # This is a pure format conversion — architecture-independent.
  add_custom_command(
    OUTPUT ${LFS_HEX_OUT}
    COMMAND ${CMAKE_OBJCOPY} -I binary -O ihex --change-addresses
            ${LFS_FLASH_BASE} ${LFS_IMAGE_OUT} ${LFS_HEX_OUT}
    DEPENDS ${LFS_IMAGE_OUT}
    COMMENT "Converting disk.img → disk.hex @ ${LFS_FLASH_BASE}"
    VERBATIM)
  add_custom_target(disk_hex ALL DEPENDS ${LFS_HEX_OUT})

  # west flash --runner linkserver -- -f disk.hex The -f flag overrides the
  # default firmware hex; all other runner args (--device, --override, --probe,
  # etc.) are read from runners.yaml as usual.
  add_custom_target(
    flash_disk
    COMMAND ${CMAKE_COMMAND} -E env ZEPHYR_BASE=${ZEPHYR_BASE} ${WEST} flash
            --runner ${LFS_FLASH_RUNNER} --no-rebuild -- -f ${LFS_HEX_OUT}
    DEPENDS disk_hex
    WORKING_DIRECTORY ${APPLICATION_BINARY_DIR}
    COMMENT
      "Flashing LittleFS disk image → ${LFS_FLASH_RUNNER} @ ${LFS_FLASH_BASE}"
    USES_TERMINAL)

  # flash_all — firmware + disk in one command (non-sysbuild workflow). With
  # sysbuild enabled, west flash handles both automatically via domains.yaml.
  # Without sysbuild, use:  west build -t flash_all
  if(NOT DEFINED SYSBUILD)
    add_custom_target(
      flash_all
      COMMAND ${CMAKE_COMMAND} -E env ZEPHYR_BASE=${ZEPHYR_BASE} ${WEST} flash
              --runner ${LFS_FLASH_RUNNER} --no-rebuild
      COMMAND ${CMAKE_COMMAND} -E env ZEPHYR_BASE=${ZEPHYR_BASE} ${WEST} flash
              --runner ${LFS_FLASH_RUNNER} --no-rebuild -- -f ${LFS_HEX_OUT}
      DEPENDS disk_hex
      WORKING_DIRECTORY ${APPLICATION_BINARY_DIR}
      COMMENT "Flashing firmware then LittleFS disk image"
      USES_TERMINAL)
  endif()
endif()
