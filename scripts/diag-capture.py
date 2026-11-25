#!/usr/bin/env python3
"""Read SHOT frames printed by the diagnostic firmware and save them as JPEGs.
Usage: diag-capture.py <port> <out_dir> [timeout_s]"""
import base64, os, sys, time
import serial

port, out = sys.argv[1], sys.argv[2]
timeout = float(sys.argv[3]) if len(sys.argv) > 3 else 120
os.makedirs(out, exist_ok=True)
s = serial.Serial(); s.port = port; s.baudrate = 115200; s.timeout = 1
s.dtr = False; s.rts = False; s.open()
name, buf, end = None, [], time.time() + timeout
while time.time() < end:
    line = s.readline().decode(errors="replace").strip()
    if not line:
        continue
    if line.startswith("SHOT "):
        parts = line.split()
        if len(parts) == 3 and parts[2].isdigit():
            name, buf = parts[1], []
        else:
            print(line)
    elif line == "ENDSHOT" and name:
        path = os.path.join(out, name + ".jpg")
        open(path, "wb").write(base64.b64decode("".join(buf)))
        print("saved", path)
        name = None
    elif line == "ALLDONE":
        break
    elif name:
        buf.append(line)
    elif "DIAG" in line or "camera" in line.lower():
        print(line)
