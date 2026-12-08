# 11 — Findings from building the controller

Measured on one Opal C1, firmware 4.10, booted into RAM from an unmodified
image, from 2026-11-17 to 2026-12-08. Each entry says what was measured and
what the controller does about it. Where an earlier page says otherwise,
this page is the later measurement.

## 1. The settle rule

The firmware drops off the bus one to two seconds after stream-on if it is
asked to stream while it is still bringing its graph up. It gives no error.

| Firmware | Stream opened | Result |
|---|---|---|
| Stored (flash) | 3 or 5 s after enumeration | died 6 of 6 |
| Stored (flash) | 6 s or later | survived 10 of 10 |
| In RAM, with the detection network | at boot | died 8 of 10 |
| In RAM, with the detection network | 6 s after boot | survived 6 of 6 |

The controller waits 6 s (`kStreamOnSettleSeconds`) and reports `ready` only
then.

## 2. `MIPI timeout` is not a failure marker

Page 08 lists a `MIPI timeout` line as the signature of a boot that never
produces frames. The line also appears in sessions that stream cleanly from
start to end. The controller records it and draws no conclusion from it.

## 3. Host node classes must register their ports

The fork's host-side node classes never called `setInputRefs` /
`setOutputRefs`, so their port tables were sent empty. The firmware then
fails while building the graph with `'Node' '324'`, every time, as soon as
an audio node is present. With the ports registered (the UAC input is named
`input`) the graph builds 10 of 10. The classes in `deps/overlay/` do this.

## 4. The microphone needs its nodes

Without `AudioMic` and `UAC` in the host graph the USB audio interface
enumerates but delivers no audio. An earlier note that the microphone worked
without them was almost certainly a recording made after a crash, from the
stored firmware.

## 5. Controls are dropped while the sensor is idle

A `CameraControl` message sent before stream-on, or between two streams, is
accepted and has no effect. A lens position sent before stream-on never
reached the lens (frame metadata kept reporting the default, 130); the same
message sent while streaming took effect within a frame or two.

The controller keeps the latest request per setting and sends them one
second after each stream start.

## 6. Every ColorCamera control works over the host channel

With an `XLinkIn` linked to `ColorCamera.inputControl`, each of these was
confirmed by its effect on the UVC picture:

| Control | Observation |
|---|---|
| Manual lens position | sharpness follows the position; holds exactly |
| Manual white balance | chroma shifts (2500 K: U 144, V 112; 9000 K: U 95, V 153; auto: 127, 129) |
| Effect | mono gives U = V = 128; negative inverts |
| Scene | accepted; `night` changed nothing measurable in a lit room |
| Exposure region | mean level moved from 127 to 174 between two regions |
| Autofocus region | accepted |

Manual exposure and ISO set through the UVC interface show up in the frame
metadata (5000 µs, ISO 200), and automatic exposure resumes when the UVC
control goes back to Auto.

## 7. Frame metadata is a telemetry channel

A metadata-only `XLinkOut` on `preview` costs almost nothing and reports,
per frame, lens position, exposure time and ISO. This is how the findings
above were checked, and what `status` reports.

## 8. The firmware's focus loops, on the graph as first built

Item 13 corrects the PDAF part of this: the trouble was a conflict caused by
our graph, not the node.

Static scene, sharpest lens position 133 (found by sweeping by hand):

- **PDAF node** (the shipped graph's loop): never settles. The log shows
  `Retriggering contrast based focus search` continuously and the lens
  moving between 136 and 205. It also takes the lens back from a manual
  position within a second. The detection network feeding it makes no
  difference. On the stored firmware the same node settles; the difference
  has not been found (candidates: the ColorCamera property block is 94
  bytes against the shipped 99, ImageManip 115 against 119).
- **Built-in continuous autofocus** (`CONTINUOUS_VIDEO`): moves, but not to
  the peak. It rested at 139, later at 106, and after three re-triggers at
  127, 120 and 106. At 106 the picture is about half as sharp as at 133.
  It also has to be switched on by a control message after stream-on;
  `initialControl` alone leaves the lens at 130.

## 9. Host autofocus

The controller measures sharpness on the 300x300 preview (480x270 when these runs were made) (mean absolute
Laplacian of the green plane, middle half of the frame) and drives the lens
(`core/focus.hpp`). Three alternating 45 s runs against the stored firmware,
same scene, sharpness measured on the 1080p UVC picture after the first 6 s:

| Run | Host autofocus | Stored firmware |
|---|---|---|
| 1 | 3.97 (3.95 to 3.99) | 3.31 (3.29 to 3.33) |
| 2 | 4.04 (4.02 to 4.06) | 3.81 (3.78 to 3.83) |
| 3 | 4.11 (4.09 to 4.12) | 3.77 (3.75 to 3.79) |

The sweep takes about 3 s. The preview at 30 frames a second next to the
1080p UVC stream caused no instability in these runs.

## 10. Lens response

Near the peak, sharpness is flat: positions 130 and 140 differ by 3.5%, so
a probe step of 3 lens units changes it by under 1%. Away from the peak it
is steep: 110 to 120 is +29%. This is why a small-step probe is invisible
when focus is right and still finds its way when focus is wrong.

## 11. One hour

One uninterrupted hour through a client (1080p video read the whole time,
preview at 30 frames a second, host autofocus on, static scene): one
session, 110,058 preview frames, no device loss, no restart. The lens was
probed about 220 times and never left position 136. The firmware console
was silent after boot except for `UAC timeout`, which appeared at the
moments the microphone stream was closed.

After 35 minutes with nothing streaming, the same session delivered 150
frames within 5.6 s of the video being opened, and focus resumed from the
held position with a small step (133) instead of a sweep.

## 12. A session can outlive its host

If the host process dies while the video is streaming, the camera reboots:
bootloader after about 2 s, stored firmware after about 17 s. If it dies
while nothing is streaming, the firmware carries on in RAM with no host. The
UVC interface still works, the control channel is gone, and the camera was
still in that state 90 s later. It does not return to flash by itself. The
mode-switch control request (`bmRequestType 0x00, bRequest 0xF5, wValue
0x0DA1`) sends it to the bootloader, from where it boots its stored
firmware as usual. `serve --reclaim` does this.

## 13. The host graph must be the shipped graph, exactly

Opening and closing the video stream repeatedly exposed faults in the
host graph. One was ours and is fixed; one remains. Each cycle: open the
1080p UVC stream for 5 s, close it, wait, open again. A failure is the
camera leaving the bus at the reopen.

| Configuration | Gap | Failed reopens |
|---|---|---|
| Stored firmware | 1 s | 0 of 12 |
| Stored firmware | 4 s | 0 of 30 |
| In RAM, host graph as first built | 1 s | 15 of 30: every reopen |
| In RAM, host graph as first built | about 4 s | 3 of about 69 |
| In RAM, host graph as first built | 12 s | 2 of 30 |

Autofocus, the preview pixels, sensor supplies held across stream-off, lens
commands across the stops and the scaler's blocking input were each ruled
out at the 1 s gap.

The pipeline the camera ships with is stored in the firmware image
(`pipeline`, 1519 bytes, in the serialization of page 06). Decoded and laid
beside ours, it differed in five nodes:

| Node | Shipped | Ours, as first built |
|---|---|---|
| ColorCamera `initialControl` | command mask `0x04000410`: lens moved to 130, autofocus mode set to off, anti-banding set to off | empty: nothing commanded |
| ColorCamera | orientation 3 (rotated 180 degrees); raw output metadata-only | orientation automatic; raw output full frames |
| ImageManip | starts configured: resize 1920x1080, frame type NV12, resize and format enabled, 24,883,200-byte output | starts unconfigured, waits for the script; 12,441,600 bytes |
| Script | runs on the CSS processor | runs on the MSS processor |
| PDAF | Kalman start value 130 | 128 |
| AudioMic | gain 28 | gain 1 |

`ImageManip.inputImage` is also non-blocking as shipped. With every one of
these matched, `opalctl graph` prints property bytes identical to the
shipped graph for all eight nodes. Results on the matched graph:

| Configuration | Gap | Failed reopens |
|---|---|---|
| Shipped graph (PDAF node, detection network) | 1 s | 0 of 12 |
| Host autofocus, detection network present | 1 s | 0 of 12 |
| Host autofocus, no detection network | 1 s | 7 of 14 |
| PDAF node, no detection network | 1 s | 4 of 8 |
| No autofocus, no detection network | 1 s | 4 of 8 |

So two things were needed for the quick reopen: the matched properties, and
the detection network in the graph. Which of the property differences did
the harm was not separated out; the unconfigured scaler is the likeliest,
since it hands sensor-size frames to the video output until the script's
first message.

**What remains.** At a 1 s gap the firmware does not actually stop the
sensor on the matched graph (the controller sees the preview run on), so
those cycles are not real restarts. With gaps long enough for a real stop:

| Matched graph, host autofocus, detection network | Gap | Failed restarts |
|---|---|---|
| Console at debug level | 1 s (no real stop) | 0 of 30 |
| Console at debug level | 4 s | 1 of 30 |
| Console at debug level | 9 s | 2 of 20 |
| Console off (`--firmware-log off`) | 4 s | 3 of 40 |
| The shipped graph alone: no control input, no preview output, console off | 4 s | 2 of 36 |
| Stored firmware, for comparison | 4 s | 0 of 30 |

About one real restart in fifteen still takes the camera off the bus (8 of
126 across these runs), as before the graph was matched. It is not the
firmware's console level and it is not the two nodes the host adds: the
shipped graph by itself, byte for byte, fails at the same rate when it is
booted into RAM with a host attached. What then differs from the camera on
its own is how the firmware was started (from RAM by a host, not from flash
by the bootloader) and the open host connection. That is where to look
next; it is outside what a graph can change.

**The watchdog.** A host that boots the firmware into RAM also arms a
watchdog in it: the firmware resets itself if the host's keepalive is not
handled within 1.5 s (the host library's default). The camera booting on its
own has no such watchdog. With the timeout raised to 10 s
(`DEPTHAI_WATCHDOG=10000`; the firmware logs `initial keepalive, countdown:
9`):

| Matched graph, host autofocus, watchdog 10 s | Gap | Failed restarts |
|---|---|---|
| | 4 s | 0 of 45 |
| | 9 s | 1 of 23 |
| | 4 s | 0 of 48 |

A larger sample followed, all at a 4 s gap:

| Configuration | Failed restarts |
|---|---|
| Controller, watchdog 10 s, lens covered (autofocus idle) | 2 of 149 |
| Controller, watchdog 10 s, lens uncovered | 2 of 88 |
| Stored firmware | 0 of 150 |

The lens cover may also have been on for the three batches in the table
above. Altogether at 10 s: 5 of 353 (1.4%), against 8 of 126 (6.3%) at
1.5 s. So the timeout mattered, but lengthening it was not enough.

With the watchdog switched off (`DEPTHAI_WATCHDOG=0`), lens uncovered:

| Controller, watchdog off | Gap | Failed restarts |
|---|---|---|
| | 4 s | 0 of 150 |
| | 4 s | 0 of 100 |
| | 9 s | 0 of 50 |
| Stored firmware, for comparison | 4 s | 0 of 180 |

0 of 300. Had the 10 s rate still applied, a clean run of 300 would have
about a 1.5% chance. The watchdog the host arms was the cause of the failed
restarts, and the controller now leaves it off (`--watchdog-ms 0`, the
default). Why the firmware misses a keepalive even within 10 s during a
restart is not known.

The cost: firmware whose host has died is never reset by the watchdog. In
practice it was not reset with the watchdog on either (item 12), and
`serve --reclaim` resets such a session before starting its own; that was
checked again with the watchdog off.

What this means for a client: stopping and starting the stream is now as
reliable in these tests as on the stored firmware. Keeping the stream open
(an hour without a fault, twice) remains a safe choice but is no longer a
necessity.

Other effects of the matched graph:

- **Microphone level.** With gain 28 a quiet room records at -40 dBFS; with
  gain 1 it was -71 dBFS. This was the faint microphone noted earlier.
- **The PDAF node.** With the sensor's own autofocus switched off as
  shipped, the node no longer retriggers its search (0 retriggers in 40 s,
  against continuously before). Item 8 described a conflict we had caused.
  On the static test scene it left the lens at 130 and sharpness was 3.36,
  steady; host autofocus reaches 3.97 to 4.11 on the same scene.

A related state was seen once on the unmatched graph: after a stream stop
the firmware logged `MIPI timeout` about 15 times a second for 90 s with
nothing streaming, and the next open stalled within a second. `serve`
watches for this while idle and ends the session (`sensor_link_lost`) so
that it is replaced before anyone asks for a picture.

## 14. Do not boot a camera that has only just arrived

Firmware booted into RAM within about 8 s of the camera's own firmware
appearing on the bus dies about three seconds after the boot, before it is
ready. On 2026-11-18 every session started that soon was lost (9 of 9, at
every watchdog setting); sessions started on a camera that had been resting
were not. The firmware's console shows only its normal start, with
`initial keepalive, countdown: 9` where later boots show 8.

12 s is that figure with a margin; where exactly the edge lies was not
measured. The service used to wait 3 s. It now waits until the camera has
been on its own firmware for 12 s, as `session` and `soak` do, taking the time from the system's own record of the
connection (`power/connected_duration`), so a camera that was already
resting is booted without delay. Seen from decomposer: restarting its
service, which ends one session and starts the next at once, fell back to
the stored firmware two times in three before the change, and came up under
the controller six times in six after it.

Two more things seen through decomposer, with the camera paused and resumed
60 times (12 s on, 14 s off): one resume lost the camera after the sensor
had started (`MIPI Start`, then nothing), and once the idle firmware began
flooding `MIPI timeout` and the service replaced the session. Neither
happened in 300 direct stop-and-start cycles. Decomposer therefore still
keeps the camera on by default.

## 15. The microphone must not stream before the video is open

From 2026-12-07 every boot was lost about three seconds after it completed.
Measured on 2026-12-08 at 5000 Mbit/s, `--mic-nodes`, video opened 6 s after
the boot (times below are from the moment the RAM firmware enumerated; the
boot completes about 2.1 s after that):

| Host-side microphone activity | Result |
|---|---|
| PipeWire opens it at 0.1 s and closes it at 5.0 s (its usual look at a new device) | clean, 5 of 5 |
| kept streaming by a session-manager rule that holds inputs ready | lost, 2 of 2 |
| kept streaming by `pw-record` from 0.1 s | lost at 5.4 s |
| PipeWire's look, then `pw-record` from 6.0 s | lost at 7.6 s |
| `pw-record` from 11 s (video open since 8.1 s), held 12 s | clean |
| card kept on its "off" profile until 5 s after the video, then held open | clean, 3 of 3 |

- The trigger is the host streaming the microphone in the seconds before
  the video is opened, whichever program does it. With the video open, a
  held microphone is harmless.
- The margin is thin: a held stream killed the firmware 5.31 s after it
  began, and PipeWire's own look ends at 5.00 s.
- It is not the kernel (same kernel, both results) and not link power
  management (the `k` quirk on `03e7:f63b` changed nothing).
- A usbmon capture of a dying boot and a clean one is the same until the
  device leaves the bus: the same requests, `SET_INTERFACE` alternate 1 on
  the audio interface at 0.16 s, 288-byte packets every 125 µs, real
  samples from about 0.2 s after the boot. In the clean run the host's
  `SET_INTERFACE` alternate 0 at 5.00 s is answered by `Audio Stop` and
  `I2S off` on the console. In the dying run the console prints nothing.
- Not established: what fails inside the firmware, and whether this and
  item 14 (the same three seconds, the same silent console) share a cause.

The controller cannot prevent this: the microphone is opened by the host's
sound system, not through the controller. decomposer does, from its version
after 1.3.0: a WirePlumber rule starts the RAM-booted camera's sound card on
its "off" profile, and its daemon switches the card on five seconds after
the video starts. Anything that restarts the sound session during a boot
reopens the microphone, so it carries the same risk.

## 16. A stream start after a 4K stream lost the camera

Measured 2026-12-08, firmware in RAM at 5000 Mbit/s, video opened directly
(50 frames each, 5 s between a close and the next open) in the order
1920x1080, 1280x720, 2560x1440, 3840x2160, 1920x1080. Each of the four
sizes streamed frames of the right size. The fifth start, 1920x1080 after
the 4K stream, lost the camera about a second after stream-on, 2 times in
2. The firmware's console shows a normal start and then nothing.

Not established: whether it is the start after a 4K stream, the step down
in size, or the fifth start of a session at 5 s gaps. The 300 clean
restarts of item 13 were all at 1920x1080. Until it is narrowed down,
treat a change of resolution within a session as able to cost the session.

## Not yet measured

- Which part of the sequence in item 16 loses the camera.

- Host autofocus with a person in the frame.
- Sessions longer than an hour.
- Behaviour on a High-Speed (USB 2) link with the preview enabled.
