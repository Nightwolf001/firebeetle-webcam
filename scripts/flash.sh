#!/usr/bin/env bash
# Build and flash the webcam firmware.
#
# Once the webcam firmware is running, the USB port acts as a camera and no
# longer as a serial port. To re-flash, put the board in download mode first:
#   hold BOOT (IO0), tap RST, release BOOT  -> a /dev/cu.usbmodem* port appears.
set -euo pipefail
cd "$(dirname "$0")/.."

IDF_DIR="${IDF_PATH:-$HOME/esp/esp-idf-v5.4.1}"
# shellcheck disable=SC1091
. "$IDF_DIR/export.sh" >/dev/null

PORT="${1:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1 || true)}"
if [[ -z "$PORT" ]]; then
  echo "No /dev/cu.usbmodem* port found."
  echo "Hold BOOT, tap RST, release BOOT, then run this again (and use a data USB-C cable)."
  exit 1
fi

idf.py set-target esp32s3 >/dev/null 2>&1 || true
idf.py build
idf.py -p "$PORT" flash
esptool.py -p "$PORT" --after watchdog_reset chip_id >/dev/null 2>&1 || true
echo
echo "Flashed and restarted. Run scripts/mac-check.sh"
