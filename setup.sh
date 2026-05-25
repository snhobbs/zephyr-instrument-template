#! /bin/sh
# setup.sh — one-shot workspace initialisation for the instrument template.
#
# Usage:
#   git clone <repo> <dir>
#   sh <dir>/setup.sh
#   west update
#
# What this script does:
#   1. Creates the .west workspace directory and writes west configuration.
#   2. Installs the Python packages required by the CMake build scripts
#      (littlefs-python for the lfs_image target, etc.).

set -e

SCRIPT_DIR="$(cd -- "$(dirname -- "$0")" && pwd)"
APP_DIR="$(basename "${SCRIPT_DIR}")"
WEST_DIR="${SCRIPT_DIR}/../.west"

# ---------------------------------------------------------------------------
# 1. West workspace
# ---------------------------------------------------------------------------

if [ -d "${WEST_DIR}" ]; then
    echo ".west directory already exists — skipping west config."
else
    mkdir "${WEST_DIR}"

    west config manifest.path        "${APP_DIR}"
    west config manifest.file        west.yml
    west config zephyr.base          deps/zephyr
    west config update.sync-submodules true
    west config log.verbosity        2
    west config build.dir-fmt        "build/{board}/{app}"
    west config build.cmake-args     "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_VERBOSE_MAKEFILE=ON"
    west config build.board          rp2350_eth/rp2350a/m33/mcuboot
    west config build.generator      Ninja
    west config build.sysbuild       true

    echo "Created .west directory and west configuration."
fi

# ---------------------------------------------------------------------------
# 2. Python build-script dependencies
# ---------------------------------------------------------------------------

REQUIREMENTS="${SCRIPT_DIR}/scripts/requirements.txt"

if [ ! -f "${REQUIREMENTS}" ]; then
    echo "WARNING: ${REQUIREMENTS} not found — skipping pip install."
else
    echo "Installing Python build dependencies from scripts/requirements.txt ..."
    pip install --quiet -r "${REQUIREMENTS}"
    echo "Python dependencies installed."
fi
