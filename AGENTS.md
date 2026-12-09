# For agents (and people) working with this repository

Read this before running anything against a real camera or changing the
code. The README says what the project is; this page is the rules.

## What this is, in three lines

`opalctl` boots an Opal C1 webcam's own firmware into RAM and supervises it.
The firmware files come from the owner's camera and are never in this
repository. The camera is fragile about timing; the rules below are measured,
not cautious guesses.

## Never

- **Never write to the camera's flash.** No bootloader upgrade, no firmware
  flash, no "factory reset" through any depthai tool, even if a library
  prints advice to upgrade. Everything here boots into RAM only.
- **Never commit or publish** `firmware.mvcmd`, `camTuning.bin`,
  `detection.blob`, a flash dump, or the camera's serial number (it appears
  in USB descriptors, PipeWire node names and firmware log lines).
- **Never start a session at 480 Mbit/s.** Check `opalctl status` first; it
  must say `flash … 5000 Mbps`.
- **Never work around the two waits.** A camera that has just returned to
  its stored firmware is rested until it has been there 12 s, and the video
  is not opened within 6 s of a boot. `opalctl` keeps both; do not shorten
  them (`--video-delay`) or boot the camera by other means to save time.
- **Never open or hold the camera's microphone while it boots.** That
  includes restarting the sound service (PipeWire, WirePlumber) during a
  boot, which reopens it.

## Before a test on a camera

1. Ask the owner. A session takes the camera away from whatever is using
   it, for about 40 s.
2. `opalctl status`: expect `flash  port X  5000 Mbps`.
3. Make sure nothing else holds the camera: a running `opalctl serve`
   (decomposer starts one), a browser tab, a recorder.
4. Close every test stream with `drain` (and say `resume` after the next
   open), unless closing without it is the thing under test. Streams
   closed plainly lose the camera a few starts later, by a rule nobody
   has found: a loop of `v4l2-ctl --stream-count=100` lost its fifth
   start 21 times in 21. A test that does not account for this measures it.
5. Judge a stream by the frames it delivered, not by whether the camera
   is still on the bus. A start can deliver nothing while the camera
   stays up and the service keeps answering.

## Reading what happened

- `opalctl status` says which firmware is running: `flash` (stored),
  `bootloader`, `ram-opal` (the camera's firmware in RAM), `ram-stock`
  (another program's stock firmware in RAM), `rom`, `absent`.
- Every run writes `~/.local/state/opal-controller/runs/<time>.jsonl`, one
  JSON object per line: bus changes, `boot_ok`, `video_open`, every firmware
  console line, and an `outcome`. Read that before guessing.
- The outcomes are listed in the README; what to do about the common ones
  is in `docs/GETTING-THE-FIRMWARE.md`; every failure seen so far, with its
  signature, is in `docs/knowledge-base/08-failure-modes.md`.
- A camera alternating between `bootloader` and `absent` had, the one time
  it was run to ground, no USB 3 link, and software did not cure it. The
  fix was physical (turning the USB-C plug over); ask the owner rather than
  trying more software.

## Changing the code

- Layers: `core/` and `ports/` use the standard library only; `app/`
  depends on those two; hardware and third-party libraries live in
  `adapters/`; `cmd/opalctl.cpp` wires them. `tests/check_architecture.sh`
  fails the build on a violation.
- Decisions go in `core/` as pure functions over facts, with a test in
  `tests/test_core.cpp` that replays the camera's behaviour without a
  camera. A fix that cannot be tested that way is in the wrong layer.
- `ctest --test-dir build` must pass. It needs no camera and no host
  library.
- Each node `opalctl` sends must stay set up exactly as in the camera's
  own graph (`opalctl graph` prints ours); knowledge base page 11, item 13
  says what happened when five of them were not. The Script node's
  program is the controller's own (`kResizeScript`); if you change it, it
  must still send what the camera's script sends for each frame index
  (knowledge base page 02).
- A number in the documentation is a measurement. If you change a
  statement, say what was measured, on what, and when. If you could not
  measure it, write "not established".

## Where findings go

New behaviour of the camera belongs in
`docs/knowledge-base/11-controller-findings.md` (what was measured) and, if
it is a way of failing, `08-failure-modes.md` (signature, cause, fix). A
real call or a forced power cycle gets a line in `12-field-record.md`.
