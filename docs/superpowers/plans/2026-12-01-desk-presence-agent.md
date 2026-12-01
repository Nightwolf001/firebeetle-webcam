# Desk Presence Agent Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.
>
> **Working model (owner's decision):** tasks marked **YOU** are written by the owner, who is a senior Node/JS engineer new to C. Claude writes the failing tests and a stub for those, then reviews the owner's code only when asked, and never rewrites it silently. Tasks marked **CLAUDE** are scaffolding that Claude writes. After each YOU task, the owner adds 3 to 5 lines to `agent/NOTES.md` on what the code does and why. Update the tracker (https://claude.ai/artifact/FbGaEYEPAnzohJaf9SE7iG) after every task.

**Goal:** A Node/TypeScript agent that reads the FireBeetle webcam, decides whether a person is at the desk, emits `present | absent | unknown` events as JSON lines, and fires a once-a-day standup notification on the first `present`.

**Architecture:** `ffmpeg` decodes the webcam into raw RGB frames at a few frames per second. A detector says whether a person is in a frame. A presence tracker turns noisy per-frame answers into stable states with timing rules. States become JSON-line events on stdout, and a standup consumer reads them. Camera, detector, tracker, events and consumer are separate modules joined by small typed interfaces, so the detector can be swapped later (for example for Swift) without touching the rest.

**Tech Stack:** Node 24 (runs `.ts` files directly, no build step; imports use the `.ts` extension), TypeScript for types only, `vitest` for tests, `ffmpeg` (Homebrew, already installed) for capture, `onnxruntime-node` or TensorFlow.js for the detector (owner's choice in Task 6).

**Spec:** `docs/superpowers/specs/2026-12-01-desk-presence-agent-design.md`

**Scope note:** this plan covers the Mac agent and the first trigger (Phases 2 and 3 of the tracker). The board lessons (Phase 4) get their own plan, because they are an independent subsystem and lesson 1 depends on what the owner's hardware allows.

## Global Constraints

- Agent lives in `agent/` in this repo. Nothing is pushed anywhere; commit locally only.
- States are exactly `present`, `absent`, `unknown`. Camera loss, board reboot, startup and a sleeping Mac are `unknown`, never `absent`.
- Event line format: `{"ts":"2026-12-01T09:00:00.000Z","type":"presence","state":"present"}` (ISO-8601 UTC `ts`). The agent emits its current state once at startup.
- Detection runs only on the Mac. No frames are written to disk by the agent or sent anywhere. Recorded clips are for tuning only and must never be committed.
- Camera is opened by name: `FireBeetle Webcam` (macOS device indexes change between replugs). The board offers 320x240, 480x320, 640x480 and 1280x720, all at 15 fps. Capture at 640x480 and process 3 frames per second.
- Standup reminder: first `present` event of the local day, inside a window (default weekdays 06:00 to 11:00, Mac local time), once per day, delivered as a macOS notification. Day boundary is local midnight.
- The agent must not stop a meeting app from using the camera. Task 2 verifies sharing first; if sharing fails, the fallback is open, grab one frame, close.

## Review Focus

1. Camera unplugged, or the board rebooting mid-run: state goes to `unknown`, the agent keeps running and recovers by itself (Tasks 2 and 7).
2. One missed detection while seated (looking down, a glitchy frame) must not flip to `absent` (Task 4).
3. A backwards or repeated timestamp (clock change, sleep and wake) must not produce a wrong state or a crash (Task 4).
4. Standup fires only once per day even if the agent restarts mid-morning, and does not fire at 11:00 exactly or on a weekend; a Mac asleep over midnight fires once the next morning (Task 8).
5. `ffmpeg` missing, or camera permission denied, must give a clear error and a non-zero exit, not silent `unknown` forever (Tasks 2 and 7).
6. A video chunk that ends mid-frame must not corrupt later frames (Task 2).

---

### Task 1: Project scaffold (CLAUDE)

**Files:**
- Create: `agent/package.json`, `agent/tsconfig.json`, `agent/.gitignore`, `agent/NOTES.md`, `agent/README.md`
- Create: `agent/src/types.ts`
- Test: `agent/test/types.test.ts`

**Interfaces:**
- Produces (`agent/src/types.ts`):
  - `type PresenceState = "present" | "absent" | "unknown"`
  - `type Observation = "seen" | "not-seen" | "no-camera"`
  - `type Frame = { width: number; height: number; data: Buffer }` (`rgb24`, `data.length === width * height * 3`)
  - `type PresenceEvent = { ts: string; type: "presence"; state: PresenceState }`

- [ ] **Step 1: Write the failing test** `types.test.ts`: `import { assertFrame } from "../src/types.ts"`; `assertFrame({width:2,height:2,data:Buffer.alloc(12)})` does not throw; with `Buffer.alloc(11)` it throws `/frame size/`.
- [ ] **Step 2: Run** `cd agent && npm test` and expect FAIL (`assertFrame` is not exported).
- [ ] **Step 3: Implement** `assertFrame(f: Frame): void` in `src/types.ts` together with the types above. `package.json` scripts: `test` = `vitest run`, `agent` = `node src/index.ts`, `replay` = `node src/replay.ts`, `record` = `node src/record.ts`, `check-camera` = `node src/check-camera.ts`. `agent/.gitignore` lists `node_modules/`, `clips/`, `*.ppm`.
- [ ] **Step 4: Run** `npm test` and expect PASS.
- [ ] **Step 5: Commit** `agent: scaffold Node/TypeScript project`.

### Task 2: Camera capture with reconnect (CLAUDE)

**Files:**
- Create: `agent/src/camera.ts`, `agent/src/check-camera.ts`
- Test: `agent/test/camera.test.ts`

**Interfaces:**
- Consumes: `Frame` from Task 1.
- Produces (`camera.ts`):
  - `type Source = { kind: "device"; name: string } | { kind: "file"; path: string }`
  - `buildFfmpegArgs(source: Source, opts: { width: number; height: number; fps: number }): string[]` (device input: `-f avfoundation -framerate 15 -video_size 640x480 -i <name>`; both kinds output `-vf fps=<fps>,scale=<w>:<h> -pix_fmt rgb24 -f rawvideo -` and `-nostdin -loglevel error`)
  - `createFrameSplitter(frameBytes: number): (chunk: Buffer) => Buffer[]` (buffers partial frames across calls)
  - `nextBackoffMs(attempt: number): number` (500 ms doubling, capped at 10000)
  - `startCamera(source: Source, opts, handlers: { onFrame(f: Frame): void; onOpen(): void; onLost(reason: string): void }): { stop(): void }` (spawns ffmpeg; on exit calls `onLost` then retries after `nextBackoffMs`; a missing `ffmpeg` binary or a camera permission error is fatal: throws `CameraFatalError` with a readable message instead of retrying)

- [ ] **Step 1: Write the failing tests** in `camera.test.ts`:
  - `buildFfmpegArgs` for the device source contains `"avfoundation"`, `"FireBeetle Webcam"`, `"640x480"`, and ends with `"-"`.
  - Splitter: with `frameBytes = 6`, feeding `Buffer.alloc(4)` returns `[]`, then feeding `Buffer.alloc(10)` returns 2 buffers of length 6 (4 + 10 = 14 = 2 frames + 2 spare), and a following `Buffer.alloc(4)` returns 1 (spare 2 + 4 = 6).
  - `nextBackoffMs(0) === 500`, `nextBackoffMs(1) === 1000`, `nextBackoffMs(10) === 10000`.
- [ ] **Step 2: Run** `npm test -- camera` and expect FAIL.
- [ ] **Step 3: Implement** the three pure functions, then `startCamera` using `child_process.spawn`. Detect fatal errors from `spawn` `ENOENT` and from ffmpeg stderr containing `not authorized` or `Permission denied`.
- [ ] **Step 4: Run** `npm test -- camera` and expect PASS.
- [ ] **Step 5: Manual check** with `src/check-camera.ts`, which opens the device source, waits for 3 frames, writes the last as `/tmp/frame.ppm` (a throwaway file outside the repo), prints the frame size and exits. Run `npm run check-camera`. Expect `3 frames 640x480`; open the PPM to see yourself. First run macOS asks Terminal for camera permission.
- [ ] **Step 6: Sharing check.** While `check-camera` is running, open the camera in another app (Photo Booth or a Meet tab). Record in `agent/NOTES.md` whether both get frames. If the second app gets none, implement the fallback in `startCamera` as `grabOnce(source, opts): Promise<Frame>` and say so in the tracker.
- [ ] **Step 7: Commit** `agent: ffmpeg camera capture with reconnect`.

### Task 3: Record desk clips (CLAUDE scaffolds, YOU record)

**Files:**
- Create: `agent/src/record.ts`

**Interfaces:**
- Produces: `npm run record -- <name> <seconds>` writes `agent/clips/<name>.mp4` from the camera (H.264, 640x480). Expected clip set: `present`, `absent`, `looking-down`, `someone-else`, `dim-light` (5 to 20 s each).

- [ ] **Step 1: Implement** `record.ts` using `ffmpeg -f avfoundation ... -t <seconds> -c:v libx264 clips/<name>.mp4`.
- [ ] **Step 2: YOU record** the five clips at your real desk and framing. Confirm with `git status` that `clips/` does not appear (it is ignored).
- [ ] **Step 3: Commit** `agent: clip recording script` (script only, no clips).

### Task 4: Presence tracker (YOU)

**Files:**
- Create: `agent/src/presence.ts` (Claude writes the stub that throws `TODO`)
- Test: `agent/test/presence.test.ts` (Claude writes the tests; you make them pass)

**Interfaces:**
- Consumes: `Observation`, `PresenceState` from Task 1.
- Produces: `createPresenceTracker(opts: { presentAfterMs: number; absentAfterMs: number }): { observe(obs: Observation, nowMs: number): PresenceState; readonly state: PresenceState }`. Initial `state` is `"unknown"`. Defaults used by the agent: `presentAfterMs = 3000`, `absentAfterMs = 30000`.

Behaviour the tests pin (with `presentAfterMs = 3000`, `absentAfterMs = 30000`):

- [ ] **Step 1: Tests** (names and assertions):
  - `starts unknown`: `state === "unknown"`.
  - `becomes present after continuous sightings`: `seen` at t=0, 1000, 2000 gives `unknown`, then `seen` at 3000 gives `present`.
  - `becomes absent only after a long gap`: from `present`, `not-seen` at t=0 to 29000 stays `present`; `not-seen` at 30000 gives `absent`.
  - `one missed frame does not flip`: from `present`, `not-seen` at 0, then `seen` at 1000 keeps `present`, and the 30 s absence timer restarts.
  - `no-camera gives unknown immediately`: from `present`, `no-camera` gives `unknown`, and a following `seen` has to earn `present` again over 3 s.
  - `absent needs sightings to return`: from `absent`, one `seen` stays `absent`; sightings spanning 3000 ms give `present`.
  - `backwards time is ignored`: `observe("seen", 5000)` then `observe("not-seen", 1000)` neither throws nor changes `state`.
  - `same timestamp twice is fine`: two observations at the same `nowMs` do not throw and give the same state.
- [ ] **Step 2: Run** `npm test -- presence` and expect FAIL with `TODO`.
- [ ] **Step 3: YOU implement** `createPresenceTracker` in `presence.ts`. Choose the data structure yourself.
- [ ] **Step 4: Run** `npm test -- presence` and expect PASS.
- [ ] **Step 5: YOU write** 3 to 5 lines in `agent/NOTES.md`: why two different delays, and what flapping would look like without them.
- [ ] **Step 6: Commit** `agent: presence tracker with hysteresis`.

### Task 5: Event output (YOU)

**Files:**
- Create: `agent/src/events.ts` (stub)
- Test: `agent/test/events.test.ts`

**Interfaces:**
- Consumes: `PresenceState`, `PresenceEvent` from Task 1.
- Produces: `formatEvent(state: PresenceState, at: Date): string` (one JSON line, no trailing newline); `createEventEmitter(write: (line: string) => void): { onState(state: PresenceState, at: Date): void }` which writes a line on the first call and then only when the state differs from the previous one.

- [ ] **Step 1: Tests:**
  - `formatEvent("present", new Date("2026-12-01T09:00:00Z"))` equals `{"ts":"2026-12-01T09:00:00.000Z","type":"presence","state":"present"}`.
  - Emitter: calling `onState("unknown")`, `onState("unknown")`, `onState("present")` writes exactly 2 lines (startup state, then the change).
- [ ] **Step 2: Run** `npm test -- events` and expect FAIL.
- [ ] **Step 3: YOU implement** both functions in `events.ts`.
- [ ] **Step 4: Run** `npm test -- events` and expect PASS.
- [ ] **Step 5: YOU write** 3 lines in `NOTES.md`: why a fixed event format, and what could be added later without breaking consumers.
- [ ] **Step 6: Commit** `agent: JSON-line presence events`.

### Task 6: Person detector (YOU)

**Files:**
- Create: `agent/src/detector.ts` (stub), `agent/src/replay.ts` (Claude)
- Test: `agent/test/detector.clips.test.ts`

**Interfaces:**
- Consumes: `Frame`, `Source` (file kind) and `startCamera`.
- Produces: `detectPerson(frame: Frame): Promise<boolean>` (true when a person is visible). `replay.ts` runs `npm run replay -- clips/present.mp4` and prints, for each processed frame, the detector's answer, then a summary `seen N of M frames`.

- [ ] **Step 1: Claude writes** `replay.ts` and the stub, and a clip test that is skipped when `clips/` is missing: for `present.mp4` and `looking-down.mp4`, at least 80% of frames are detected; for `absent.mp4`, at most 5% are.
- [ ] **Step 2: YOU choose** the model and runtime (`onnxruntime-node` with a small COCO person detector, or TensorFlow.js) and install it; record the choice and why in `NOTES.md`. Check the model's licence for personal use.
- [ ] **Step 3: YOU implement** `detectPerson`. Run `npm run replay -- clips/present.mp4` and `npm run replay -- clips/absent.mp4` while tuning the threshold.
- [ ] **Step 4: Run** `npm test -- detector` and expect PASS (or a documented, owner-approved threshold for `dim-light` and `someone-else`, which are tracked as known limits and not asserted).
- [ ] **Step 5: Commit** `agent: person detector and clip replay`.

### Task 7: Wire the agent (CLAUDE)

**Files:**
- Create: `agent/src/index.ts`
- Test: `agent/test/wiring.test.ts`

**Interfaces:**
- Consumes: `startCamera`, `detectPerson`, `createPresenceTracker`, `createEventEmitter`.
- Produces: `createAgent(deps: { detect(f: Frame): Promise<boolean>; now(): number; write(line: string): void; presentAfterMs: number; absentAfterMs: number }): { onFrame(f: Frame): Promise<void>; onLost(): void; onOpen(): void; start(): void }` (pure wiring, testable with fakes). `index.ts` builds the real dependencies, handles `CameraFatalError` by printing it to stderr and exiting 1, and handles SIGINT.

- [ ] **Step 1: Tests** with fake `detect` and `write`:
  - `start()` writes one `unknown` event.
  - Frames detected as true across 3 s write one `present` event.
  - `onLost()` after `present` writes `unknown`, never `absent`.
  - Events keep flowing after `onLost()` then `onOpen()` plus new frames.
  - A `detect` that throws is treated as `unknown` for that frame, and the agent keeps running.
- [ ] **Step 2: Run** `npm test -- wiring` and expect FAIL.
- [ ] **Step 3: Implement** `createAgent` and `index.ts`.
- [ ] **Step 4: Run** `npm test` and expect all PASS.
- [ ] **Step 5: Live check.** `npm run agent` with you at the desk prints `unknown`, then `present` after about 3 s. Step away for over 30 s and see `absent`. Unplug the board and see `unknown`; replug and see recovery. Note the result in the tracker.
- [ ] **Step 6: Commit** `agent: wire camera, detector, tracker and events`.

### Task 8: Standup trigger (CLAUDE with YOU)

**Files:**
- Create: `agent/src/standup.ts`, `agent/src/notify.ts`, `agent/src/consume.ts`
- Test: `agent/test/standup.test.ts`

**Interfaces:**
- Consumes: `PresenceEvent`.
- Produces (`standup.ts`): `createStandupTrigger(opts: { windowStart: string; windowEnd: string; weekdays: number[]; notify(message: string): void; store: { read(): string | null; write(day: string): void } }): { onEvent(e: PresenceEvent, now: Date): void }` where `windowStart`/`windowEnd` are `"HH:MM"` in local time and `weekdays` uses 1 to 5 for Monday to Friday. `store` holds the last local day (`"YYYY-MM-DD"`) the reminder fired. `notify.ts` exports `macNotify(message: string): void` using `osascript` (`display notification`). `consume.ts` reads JSON lines from stdin and feeds the trigger, so it runs as `npm run agent | npm run consume`.

- [ ] **Step 1: Tests** with a fake `notify` and an in-memory store (dates in local time, window 06:00 to 11:00, weekdays 1 to 5):
  - `present` on Tuesday 09:00 notifies once; a second `present` that day does not.
  - `present` at 11:00:00 exactly does not notify; at 10:59 does.
  - `present` on Saturday does not notify.
  - `absent` and `unknown` events never notify.
  - A new trigger created with the same store, after a restart at 09:30 the same day, does not notify again.
  - `present` on the next weekday at 08:00 notifies again.
- [ ] **Step 2: Run** `npm test -- standup` and expect FAIL.
- [ ] **Step 3: Implement** `standup.ts`. YOU choose the message text and the window defaults you want in `consume.ts`. File-backed store at `~/.desk-presence/last-standup`.
- [ ] **Step 4: Run** `npm test` and expect PASS.
- [ ] **Step 5: Live check.** Temporarily set the window to include now, run `npm run agent | npm run consume`, sit down, and confirm one macOS notification.
- [ ] **Step 6: Commit** `agent: standup reminder trigger`.

### Task 9: Wrap up (CLAUDE)

**Files:**
- Modify: `agent/README.md`, `docs/superpowers/specs/2026-12-01-desk-presence-agent-design.md` (status line only)

- [ ] **Step 1:** `agent/README.md`: how to run the agent, record clips, replay, run tests, and the camera-permission note.
- [ ] **Step 2:** Run `npm test` in `agent/` and confirm everything passes; run `git status` and confirm no clips or frames are tracked.
- [ ] **Step 3:** Mark the design `Status: v1 built`, update the tracker, and commit `agent: v1 docs`.

---

## Self-review notes

- **Spec coverage:** event format and three states (Tasks 1, 4, 5, 7); startup emission (Task 7); camera by name, reconnect, sharing check and fallback (Task 2); recorded clips for tuning and tests (Tasks 3, 6); hysteresis (Task 4); first trigger with window, once per day and notification (Task 8); local-only detection and no committed frames (Global Constraints, Tasks 1 and 9); owner writes the critical parts and notes after each (Tasks 4 to 6). Board lessons are intentionally in a separate plan.
- **Types:** `Frame`, `Observation`, `PresenceState`, `PresenceEvent`, `Source` are defined once in Tasks 1 and 2 and reused by name.
- **Left to the builder, as the spec says:** the detection model and runtime (Task 6, owner's choice), the hysteresis defaults (3 s and 30 s, adjustable after live use), and the consumer transport (stdin pipe in v1).
