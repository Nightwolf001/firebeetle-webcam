#!/usr/bin/env bash
# Build + flash the diagnostic firmware (USB stays a serial port) and show its log.
# Put the board in download mode first if the webcam firmware is running:
#   hold BOOT, tap RST, release BOOT.
set -euo pipefail
cd "$(dirname "$0")/.."
. "${IDF_PATH:-$HOME/esp/esp-idf-v5.4.1}/export.sh" >/dev/null
PORT="${1:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1 || true)}"
[[ -n "$PORT" ]] || { echo "No /dev/cu.usbmodem* port. Hold BOOT, tap RST, release BOOT."; exit 1; }
idf.py -B build-diag -D SDKCONFIG=build-diag/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.diag" -p "$PORT" flash monitor
