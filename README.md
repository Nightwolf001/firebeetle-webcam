# FireBeetle Webcam

Turns a **DFRobot FireBeetle 2 ESP32-S3** with its OV2640 camera into a plug-and-play **USB webcam** for meetings when the MacBook runs in clamshell mode (lid closed, external display).

The board shows up as a standard UVC camera called **"FireBeetle Webcam"**, so macOS, Zoom, Google Meet, Teams and FaceTime use it without any driver or app on the Mac.

## What you get

| Resolution | FPS (target) | Notes |
|---|---|---|
| 1280×720 | 10 | Default and 16:9, so meeting apps usually pick it (the OV2640 maxes out around 12 fps here) |
| 640×480 | 20 | Smoother motion: pick this in the app if 10 fps feels laggy |
| 480×320 | 25 | |
| 320×240 | 30 | |

- The on-board LED (IO21) lights while an app is using the camera.
- JPEG compression adapts automatically, so busy or bright scenes don't overflow the USB link and drop frames.
- Frames are MJPEG. The ESP32-S3's USB is Full-Speed (12 Mbit/s), and that caps resolution and frame rate. Expect "decent laptop webcam from 2012" quality, not a Logitech Brio.

## Hardware

- DFRobot FireBeetle 2 ESP32-S3 (DFR0975), ESP32-S3-WROOM-1-N16R8 module
- OV2640 camera on the board's camera connector
- A **data** USB-C cable plugged straight into the Mac or a powered dock (charge-only cables are a common reason the board doesn't show up)

The camera is powered through the board's AXP313A power chip, which this firmware switches on at boot (`main/axp313a.c`).

## Build and flash

One-time toolchain setup (ESP-IDF v5.4.1):

```sh
mkdir -p ~/esp && cd ~/esp
git clone -b v5.4.1 --recursive --depth 1 --shallow-submodules https://github.com/espressif/esp-idf.git esp-idf-v5.4.1
./esp-idf-v5.4.1/install.sh esp32s3
```

Then put the board into download mode: **hold BOOT, tap RST, release BOOT**. Then run:

```sh
./scripts/flash.sh            # auto-detects /dev/cu.usbmodem*
```

The script restarts the board into the webcam firmware for you. Check that the Mac sees the camera:

```sh
./scripts/mac-check.sh
```

In Zoom, Meet or Teams, choose **FireBeetle Webcam** as the camera.

> After flashing, the USB port acts as a camera, not a serial port. To flash again, put the board in download mode each time: unplug it, hold BOOT, plug it in, then release BOOT.
>
> If the board sits in download mode after flashing (still `/dev/cu.usbmodem*`, no camera), run `esptool.py -p /dev/cu.usbmodem* --after watchdog_reset chip_id`. A plain RTS reset can leave the ESP32-S3 in download mode. Logs go to UART0 (TX=IO43, RX=IO44) at 115200 baud if you attach a USB-serial adapter.

## Tuning

`idf.py menuconfig` → **FireBeetle Webcam**:

- **Flip vertically / Mirror horizontally**: use these if the image is upside down for how you mount the camera. Leave mirror off, because meeting apps already mirror your self-view.
- **Sensor power profile**: switch this if you swap in an OV7725.
- **XCLK**: 20 MHz by default.

To change the resolutions offered to the Mac, go to `menuconfig` → **USB Device UVC**, or edit `sdkconfig.defaults`, then run `idf.py fullclean build`.

## Clamshell tips

- Mount the board on top of the external monitor, at eye height, with the lens centred.
- The Mac only stays awake in clamshell mode with power and an external display connected. The webcam doesn't change this.
- If the image is dark, light your face from the front. The OV2640 is a small sensor and needs light.

## Troubleshooting

| Symptom | Fix |
|---|---|
| Nothing appears in `ioreg` / no `usbmodem` port | Try a different (data) cable or port, or skip the hub. Use BOOT+RST for flashing. |
| "FireBeetle Webcam" listed but the image is black | Reseat the camera ribbon (contacts facing the board) and check the UART log for `camera init` errors. |
| No frames / app shows black | Flash `./scripts/diag.sh`: it keeps USB as a serial port and logs frame counts, sizes and fps for each resolution. |
| Choppy at 720p | Pick 640×480 in the meeting app's video settings. |
| Frames dropped (`dropping ... frame` in log) | Raise the JPEG quality number for that size in `main/main.c` (a higher number means a smaller file). |

## Diagnostics

`./scripts/diag.sh` builds a variant that doesn't start the webcam. Instead, it captures 30 frames at each resolution and logs the results over USB serial, for example:

```
DIAG 1280x720: 30 ok, 0 dropped, 0 over target 61440 B, max 41358 B, quality 20, 12.0 fps
DIAG 640x480:  30 ok, 0 dropped, 0 over target 61440 B, max 30960 B, quality 12, 24.2 fps
```

## Credits

Based on Espressif's [esp-iot-solution `usb_webcam`](https://github.com/espressif/esp-iot-solution/tree/master/examples/usb/device/usb_webcam) example (Apache-2.0). `components/usb_device_uvc` is a vendored copy of Espressif's v1.3.1 component. The only change is that the video interface string uses `CONFIG_TUSB_PRODUCT`, so macOS lists the camera as "FireBeetle Webcam" instead of "UVC CAM1". The AXP313A register sequence comes from DFRobot's driver.
