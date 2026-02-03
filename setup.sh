#! /bin/sh
# setup.sh

SCRIPT_DIR="$(cd -- "$(dirname -- "$0")" && pwd)"
APP_PATH="$(basename ${SCRIPT_DIR})"
WEST_DIR="${SCRIPT_DIR}/../.west"
# Exit if .west directory already exists

if [ -d "${WEST_DIR}" ]; then
	echo ".west directory already exists. Exiting."
	exit 1
fi

mkdir "${WEST_DIR}"

west config manifest.path ${APP_PATH}
west config manifest.file -- "west.yml"
west config zephyr.base -- "deps/zephyr"
west config update.sync-submodules true
west config log.verbosity 2
west config build.dir-fmt -- "build/{board}/{app}"
west config build.cmake-args -- "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_VERBOSE_MAKEFILE=ON"
west config build.board rp2350_eth/rp2350a/m33/mcuboot
west config build.generator Ninja
west config build.sysbuild true

echo "Created .west directory and configuration."
