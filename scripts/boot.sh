#!/usr/bin/env bash
# Start the webcam firmware that is already on the board, without flashing.
#
# Use this when the board is sitting in download mode (a /dev/cu.usbmodem*
# port is present, no camera). A plain RTS reset can leave the ESP32-S3 in
# download mode, so this restarts it with a watchdog reset instead.
set -euo pipefail

if ioreg -p IOUSB -w0 | grep -q "FireBeetle Webcam"; then
  echo "FireBeetle Webcam is already running."
  exit 0
fi

PORT="${1:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1 || true)}"
if [[ -z "$PORT" ]]; then
  echo "No camera and no /dev/cu.usbmodem* port found. Check the cable, or tap RST."
  exit 1
fi

IDF_DIR="${IDF_PATH:-$HOME/esp/esp-idf-v5.4.1}"
# shellcheck disable=SC1091
. "$IDF_DIR/export.sh" >/dev/null 2>&1

echo "Restarting $PORT into the webcam firmware..."
esptool.py -p "$PORT" --after watchdog_reset chip_id >/dev/null 2>&1 || true

for _ in $(seq 1 10); do
  if ioreg -p IOUSB -w0 | grep -q "FireBeetle Webcam"; then
    echo "FireBeetle Webcam is running."
    exit 0
  fi
  sleep 1
done

echo "Board did not come up as a camera within 10s. Run scripts/mac-check.sh."
exit 1
