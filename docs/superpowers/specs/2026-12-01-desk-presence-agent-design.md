# Desk presence agent: design

Date: 2026-12-01
Status: draft, awaiting approval

## Intent and the why

The owner wants to **learn embedded hardware and firmware development**: how
a board's inputs and outputs work, what their limits are, and how the parts
interact. The vehicle is a real product: the FireBeetle webcam in this repo,
extended so that when the owner sits down at their desk, something notices
and starts things (a standup, an email digest) and, later, reacts to
gestures.

The owner wants to learn **both halves**: the board firmware and the Mac
agent code. Learning is the point. A clean result that the owner didn't
understand is a failure.

## Goals

1. The board stays a working USB webcam (UVC), as it is today.
2. Step-by-step board lessons, each teaching one hardware idea and each
   leaving the project working: visibility (logs), output (LED states),
   input (button or sensor), limits (frame rate, bandwidth, light).
3. A Mac agent that reads the webcam, decides "a person is at the desk or
   not", and emits **events**.
4. A fixed **event format** between detector and consumers, so the detector
   can be replaced (for example by Swift) without touching the consumers.
5. A first trigger driven by events (a scheduler action such as a standup
   reminder), to show the loop end to end.

## Non-goals (for v1)

- Recognising *who* the person is. v1 is "a person is present", not identity.
- Gestures. They come after presence works.
- Running recognition on the board. An optional experiment later, to learn the
  board's limits; not part of the real system.
- Reading emails or calling external APIs in v1. The first trigger can be
  local (notification or a log line).
- Pushing to any remote. Everything stays in local git until the owner says so.

## Anti-goals

- Frames or images leaving the Mac. Detection runs locally; only events are
  passed on.
- Anything that can lock the owner out of the Mac. The agent never touches
  login or the lock screen.
- Changes that break the webcam in meetings. Every firmware step must keep
  the webcam working, and the last good build stays flashable.

## Constraints

- **Hardware:** DFRobot FireBeetle 2 ESP32-S3 (N16R8), OV2640 camera. USB is
  Full-Speed (12 Mbit/s), which caps frame size and rate (about 10 fps at
  720p, 15+ fps at 640x480).
- **USB port:** while the webcam firmware runs, it is a camera and not a
  serial port, so there are no logs. Flashing needs download mode: unplug,
  hold BOOT, plug in, hold 3 s, release. The reliable USB port is the one
  that worked earlier, and flashing is flaky on other ports or cables.
- **Toolchain:** ESP-IDF v5.4.1 under `~/esp`, `scripts/flash.sh`,
  `scripts/boot.sh`, `scripts/mac-check.sh`. macOS with `ffmpeg` installed.
- **Mac privacy:** camera access is granted per app. A terminal-run agent
  needs the terminal to have camera permission.
- **Known problem:** the camera has frozen mid-meeting (device on USB, no
  frames). Mitigations added: a stuck-transfer timeout, a camera restart
  after repeated capture failures, and a 4 s watchdog that reboots the board
  if the host is streaming and no frame completes. The root cause is not
  confirmed because there are no logs, so lesson 1 (visibility) matters.

## Approaches considered (Mac agent)

| Approach | Trade-off |
|---|---|
| A. Python agent (OpenCV + MediaPipe) | Fast to write and read; ready-made person, face and hand models. Heavier install; needs terminal camera permission. |
| B. Swift agent with Apple Vision | Native, efficient, can run as a real background app. Adds Swift to the learning load; Mac only. |
| **C. Python first, with a fixed event format (chosen, then revised)** | Working result fast, and the event format is the lasting design. Swift stays available later. Revised: the owner is a senior Node/JS engineer new to C, so the agent is written in Node/TypeScript instead of Python (see Working model). |

Chosen by the owner: C.

## Design

```
Board (firmware)  --USB video-->  Mac agent  --events-->  consumers
 camera, LED,                     detector                 scheduler
 button/sensor                    (Node/TypeScript v1)              (standup, digest)
```

### Board lessons (this repo, `main/`)

Each lesson is a small change, flashed and verified, then committed.

1. **Visibility.** Find a way to see the board's logs while it runs as a webcam,
   so the freeze can be diagnosed. Options for the builder to weigh: a USB
   serial channel alongside the video, or a USB-serial adapter on UART0
   (IO43/IO44). See "Left to the builder".
2. **Output.** Drive the on-board LED (IO21) in patterns that show state:
   idle, streaming, person present (the last driven from the Mac, if a
   channel exists; otherwise left for later).
3. **Input.** Add a button or sensor on a spare pin: wiring, pull-ups,
   debouncing, and how it shares pins with the camera and USB.
4. **Limits.** Measure the frame rate, bandwidth, and image quality at each
   setting, and record what each setting costs.

### Mac agent (new folder `agent/` in this repo)

- Opens the webcam by name ("FireBeetle Webcam") and processes frames at a low
  rate (a few per second is enough for presence).
- Decides `present` / `absent` with hysteresis: for example "present" after
  a few seconds of continuous detection, "absent" after a longer gap, so it
  doesn't flap.
- Emits events in a fixed format, one JSON object per line:

  ```json
  {"ts": "2026-12-01T09:00:00Z", "type": "presence", "state": "present"}
  ```

  Later event types (`gesture`, `identity`) add fields without breaking
  existing consumers.
- Consumers read events from the agent's output. The first consumer is a
  scheduler that runs an action on `present` (for example a standup
  reminder at most once per day).
- Detection runs only on the Mac. No frames are stored or sent anywhere.

### Order of work

1. Mac agent v1 with presence events, tested against the live camera.
2. First consumer: a local standup-reminder trigger.
3. Board lessons 1 to 4, interleaved as the owner wants to learn them.
4. Gestures, then identity, as later phases with their own designs.

## Left to the builder

- How the board exposes logs (serial channel next to the video vs UART
  adapter); pick after checking what the vendored UVC component supports.
- Which person-detection model and runtime (`onnxruntime-node` or TensorFlow.js),
  the Node/TypeScript setup, and how the agent is started (terminal first).
  If Node detection proves too painful, fall back to a small Python detector
  behind the same event format, with everything else still in Node.
- How consumers subscribe to events (stdout pipe, local socket, file).
- The exact hysteresis timings and detection rate.

## Calls made by the author (not yet agreed by the owner)

- The agent lives in `agent/` in this repo and not in a new repo. The owner
  mentioned a "new repo" earlier; whether that means a separate repo is
  unclear and easy to change.
- v1 events are JSON lines on stdout.
- The first consumer is a local reminder, not a call to an external service.

### Working model (the owner's decision)

Owner background: senior engineer, writes Node and JS, new to C. So the Mac
agent is **Node/TypeScript** (author's call; Python would be a third new
language), capturing frames through `ffmpeg`. The firmware is C (ESP-IDF),
which is where the learning effort goes. Stubs and explanations for C should
assume strong general engineering skill but no C, so they explain C ideas
(pointers, headers, memory, build system) by comparison with JS.

The owner writes the **critical parts that hold the knowledge**. Claude does
the **scaffolding**. The split below is the author's proposal of what falls
on each side, for the owner to correct:

- **Owner writes:** the firmware lesson code (GPIO and LED state logic, the
  button/sensor input and debouncing, the measurements for the limits
  lesson), and in the agent the detection loop, the present/absent/unknown
  decision with its timing, and the event emission.
- **Claude scaffolds:** project layout and tooling (virtualenv, dependencies,
  build/flash/run scripts), boilerplate (camera open and reconnect plumbing,
  CLI, config), the recorded-clip test harness, the consumer plumbing around
  the standup trigger, and a short explanation and a TODO-marked stub for each
  piece the owner writes. Claude reviews the owner's code on request and
  never silently rewrites it.
- Each lesson ends with the owner explaining, in a few lines, what the code
  does and why, before moving on.

### Added after the builder check (author's calls)

- **Three states, not two.** Events carry `state: present | absent | unknown`.
  `unknown` is emitted when the camera is missing, the board is rebooting, or
  the agent is starting and has not yet seen enough frames. Camera loss never
  produces `absent`, so it can't fire false triggers. The agent emits its
  current state once at startup.
- **Mac asleep or locked:** the agent can only see the desk while the Mac is
  awake. A sleeping Mac is `unknown`. The clamshell setup keeps the Mac awake
  with power and an external display, so this is the normal case. A separate
  wake signal is out of scope for v1.
- **Camera handling:** the agent keeps one stream open at a low frame rate,
  reconnects after the board reboots or reappears on USB, and must not
  prevent a meeting app from using the camera. The builder verifies the
  sharing behaviour first. If sharing fails, the agent samples on demand
  (open, grab, close) instead.
- **Framing:** the camera is mounted on top of the external monitor at eye
  height (see README). "Present" means a person is visible, using a body or
  face detector so looking down doesn't count as absent. Other people in
  frame count as present in v1. The first agent step includes recording a few
  short clips of the real desk, so tuning and tests can run without the board.
- **Hardware loop:** the Mac agent is developed against recorded clips first,
  so it doesn't wait on the owner flashing. Board lessons are gated on the
  owner doing the BOOT sequence.
- **Parts:** the owner hasn't said which parts they have. The plan starts with
  a short parts list (USB-serial adapter for UART0, a button, optionally a
  motion or light sensor, jumper wires) and a software-only route for
  lesson 1 if no adapter is on hand.
- **Order:** the agent and lesson 1 (visibility) can start in parallel, since
  the agent must already tolerate the freeze-prone camera.
- **Standup trigger:** fires on the first `present` event of the day inside a
  configurable window (default weekdays 06:00 to 11:00, Mac local time),
  once per day, as a macOS notification. The day boundary is local midnight.
