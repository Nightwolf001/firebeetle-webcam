#!/usr/bin/env bash
# Confirm macOS sees the FireBeetle as a camera.
set -uo pipefail

echo "== USB =="
ioreg -p IOUSB -w0 | grep -i "FireBeetle Webcam" || echo "FireBeetle Webcam not on USB (data cable? tapped RST after flashing?)"
echo
echo "== Cameras macOS can use =="
system_profiler SPCameraDataType
