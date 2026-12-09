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

Narrowed down the same day, one new session per row, 100 frames per
stream:

| Streams in the session | Gap | Result |
|---|---|---|
| 1920x1080 five times | 5 s | all five clean |
| 2560x1440, then 1920x1080 | 5 s | clean |
| 3840x2160, then 1920x1080 | 5 s | lost on the second |
| 3840x2160, then 1920x1080 | 20 s | lost on the second |
| 3840x2160, then 3840x2160 | 5 s | lost on the second |
| 3840x2160, then 1280x720 | 5 s | lost on the second |

So it is the 4K stream: the stream start that follows one loses the
camera, 6 times in 6 with the two runs above, whatever the next size and
however early in the session. It is not the step down in size (4K after
4K fails, 1440p to 1080p does not) and not the number of starts. In each
loss the controller counted two frames of the new stream before the
camera left the bus. A longer gap did not help at 20 s; longer ones were
not tried.

### What causes it

Measured the same day with a diagnostic build (branch
`diag/firmware-telemetry`), one new session per row unless said. The
microphone was closed throughout.

**It is leftover 4K data in the firmware's video sender.** When the host
closes a 4K stream, part of a 4K frame is still in the sender. On the next
stream start the sender transmits what was left before anything new, and
after a 4K stream it stops there for good. When the sender is empty at the
moment the 4K stream is closed, the next start is clean.

The test that shows it: a host path to the scaler was added (diagnostic
only), and the scaler was switched to 1920x1080 shortly before each 4K
stream was closed. The sender does not transmit frames of the wrong size
for the selected mode, so it ran dry while the host was still reading.

| Before closing the 4K stream | Following stream starts |
|---|---|
| nothing (control, same graph) | hung, no frames |
| scaler switched 1.5 s before | 2 of 2 clean |
| scaler switched 0.3 s before | 3 of 3 clean |

The clean starts had no faulty frames at all. An ordinary healthy restart
(1440p then 1080p here, or 4K then 1080p on the stored firmware) begins
with two buffers the host marks faulty, then a pause of 0.1 to 0.2 s, then
good frames: leftovers of the previous stream, sent and survived. After a
4K stream the host received six faulty 1920x1080-sized buffers, about one
and a half 4K frames, and then nothing.

**What the failure is.** A hang, not a crash. With the firmware asked for
its readings twice a second it stayed on the bus for more than 30 s after
the failed start and kept answering, both processors at 0 to 1 % load. Its
console shows the scaler producing one frame, none of the nine control
replays that follow a healthy start, and the preview stopping after two
frames: the sender stops, the scaler waits for it, and the camera runs out
of buffers. Without those questions the firmware left the bus about 5 s
later (5.3 s in the run timed).

**What was ruled out.**

| Tried | Result |
|---|---|
| Memory: DDR 218 of 345 MB and CMX 2.4 of 2.5 MB constant; CSS heap 20 MB idle and 28 MB streaming at any size, of 79 MB | nothing near its limit; the MSS heap is 3 MB higher after a 4K stream (8 of 42 MB) |
| Sensor at 20 fps (4K arriving at 20.8 fps, the link not full) | still hung |
| Sensor supplies held across the stop | still hung |
| The camera's own focus node in place of host autofocus | still hung |
| Firmware console off | still hung |
| Host selects 4K, scaler sends 1920x1080, 3072x1728 or 3328x1872 | nothing reaches the host; the 6 streams that followed were clean |
| Scaler configured for 4K from the start | first 4K stream clean, second hung |
| USB descriptors of the stored and the RAM firmware | identical |

So the scaler having worked at 4K is not enough, and neither is the video
interface having been in its 4K mode: 4K frames have to have been on
their way to the host when the stream was closed.

**The stored firmware does not do it.** Same camera, port and host
program, microphone closed: 4K, 1080p, 4K, 4K, 720p in one firmware life,
all clean.

Not established: why 4K leftovers stop the sender when smaller ones do
not (a 4K frame is the only one larger than the 8.3 MB the firmware
allocates when video starts, which is a lead, not a finding); why the
stored firmware recovers with the same graph and descriptors; what resets
the firmware 5 s into the hang.

Two things seen on the way and not followed up. The shipped graph alone
(no preview, no control input) under RAM boot left the bus 2.8 to 3.4 s
into its first 4K stream, 3 of 3. And stopping the sensor by control
message before closing the stream gave one clean start and two sessions
in which the sensor did not restart (MIPI timeouts): not a usable remedy.

### The remedy: empty the sender before the close

The video sender transmits only frames of the selected video mode's size.
A scaler set to any other size therefore lets it run dry while the host
is still reading, and a stream closed then leaves nothing behind. The
controller's graph has a second sender to the scaler's configuration for
this (an `XLinkIn` beside the script; the camera's own graph has none),
and the service two requests: `drain` sets the scaler to 640x360, which
no video mode uses, and `resume W H` sets it to the size of the stream
that is open. The second is needed because the camera's script sends a
size only when the host selects a different mode: without it a stream of
the same size as the last would get no frames.

Measured 2026-12-08, half a second between `drain` and the close:

| Session | Closed with `drain` | Result |
|---|---|---|
| 4K, 4K, 1080p, 4K, 720p, 1440p, 4K | the 4K streams | all seven clean |
| 1080p, 720p, 720p, 1440p, 4K, 4K, 1080p | every stream | all seven clean |
| Through decomposer: 22 streams, six of them after a 4K stream | every stream | all clean, one session |
| Control: 4K then 1080p, same graph, no `drain` | none | hung on the second |

In all, 32 streams closed this way, 12 of them 4K, and the 30 starts that
followed were clean. In a diagnostic build 0.3 s and 1.5 s were clean
too, 5 starts of 5. Ten 1080p streams with `resume` at each start and no
`drain` were clean as well, so a `resume` that was not needed does no
harm, and the added node, unused, did not change the restart behaviour
(item 18 is the same with and without it).

Two things to know. After a drained close the sensor keeps running: the
sender does not act on the close while it has nothing to send, and the
firmware prints no "MIPI Stop" until the next stream starts (none in 21
drained closes). So the service takes the client's word and not the
frames between `drain` and `resume`. And a client that drains must
resume: the scaler stays at 640x360 until someone sets it, and the
camera's script does so only for a different size.

A client that cannot announce its close, a browser for example, still
has to end the session after a 4K stream.

## 17. The stored firmware resets at its first video start if the microphone has streamed since boot

Measured 2026-12-08, stored firmware at 5000 Mbit/s, video opened directly
after 15 s of rest. With the microphone's capture stream running since
the camera booted (a dictation program keeping inputs ready, or a
recording started 0.3 s and 4.4 s after the microphone appeared), the
camera left the bus 1.7 to 2.5 s into its first video stream, 7 times in
7; six to eight frames arrived. It then boots again, the program takes the
microphone again, and the next start does the same.

What does not reset it, each on a camera that had just been rebooted with
the microphone held as above:

| Order of events | Result |
|---|---|
| Sound card switched off (profile off, not saved), then the first video | clean, 12 of 12 |
| ... then the card switched on and recorded from, 6 s into that video | clean, 3 of 3 |
| ... then video started again with the microphone streaming | clean, 13 of 13 |

And a microphone opened later is harmless: opened 15 s after a reboot and
3 s before the first video, clean once; on a firmware that had streamed
video before, a recording started 0.5 to 25 s before the video was clean
5 times in 5. So it is the microphone held from the boot through the
first video start. How early it has to have been opened is not
established.

This is the stored-firmware counterpart of item 15, and it made a fallback
to the stored firmware fail on a machine where something holds the
microphone open. decomposer closes the microphone for the first video
start after each boot of the camera and switches it back on six seconds
later; with that, the daemon's start on such a camera was clean, and
without it the camera reset twice in the 36 s the control ran.

## 18. Streams closed without `drain` lose a later start

Measured 2026-12-08, firmware in RAM at 5000 Mbit/s, the controller's
service running, the microphone closed, video read directly at 1920x1080,
about 5 s between a close and the next open. One session per row. "Lost
at the Nth" means that streams 1 to N-1 delivered every frame asked for
and the Nth did not.

**Streams of varying length lost the camera in every session.** Lengths
drawn at random from 40 to 300 frames (1.4 to 10 s), 24 streams asked
for:

| Lengths in frames | Closed | Result |
|---|---|---|
| 259, 70, 255, 294, 255, 287, 217, 56, 267, 132, 166 | plainly | lost at the 12th |
| 269, 51, 40, 97 | plainly | lost at the 5th |
| 104, 189, 140, 278, 293, 71, 100, 216, 174, 276, 224, 167, 176, 293, 96, 192, 192 | plainly | lost at the 18th |
| 101 and 60 in turn | plainly | lost at the 3rd |
| the second sequence, continued to 24 streams | `drain` half a second before each close | 24 of 24 |
| the third sequence, continued to 24 streams | `drain` half a second before each close | 24 of 24 |

**Streams of one length are clean for most lengths, and not for some.**
Up to eight streams per session, the reader ending each one itself
straight after the last frame:

| Frames per stream | Result |
|---|---|
| 30 | lost at the 4th |
| 60, 65 | eight clean |
| 100 | lost at the 5th, 21 sessions of 21 |
| 101 | lost at the 4th |
| 102 | lost at the 3rd |
| 103 (twice), 104, 105, 106, 107 | eight clean |
| 135, 165 | eight clean |
| 170 | lost at the 5th |
| 100 and 97 in turn | 14 clean |
| reader killed after 3.0, 3.3, 3.6 or 4.7 s | clean, 64 streams in 8 sessions |
| reader killed after 4.0 s (115, 111 and 112 frames) | lost at the 4th |
| 100 frames' time, `drain` half a second before the end | eight clean |

This is why the 300 restarts of item 13 were clean: they were all of one
length. That figure stands as measured, and says less about real use than
it seemed to.

**How the stream is ended makes no difference.** 100 frames per stream,
lost at the 5th in every row:

| Varied | |
|---|---|
| The end of the stream | STREAMOFF, close without it, or the process just exiting; the last buffer handed back or not |
| The time the video stays closed | 4, 5 or 8 s |
| The scaler's pool | 8 frames or 2 instead of 4 |
| The build | as released, with the scaler input of item 16, a build from 2026-11-18 |
| Host commands | autofocus off, in which the host sends the camera nothing |
| The microphone, USB power management | closed and active throughout, both watched |

**A failed start takes one of two forms.** Most often the camera leaves
the bus 1.6 to 5.8 s after the open, the reader having got 8 frames or
none (`device_lost`). In the random-length sessions the stream started,
delivered 9 frames and stalled, and the camera stayed on the bus and went
on answering the service for the 15 to 22 s until the session was ended;
one such camera took four more opens over 45 s and gave no frame to any.
In both the firmware's console shows an ordinary start.

**No rule was found.** The result depends on the lengths of the streams so
far, and repeatably (21 of 21). But not on the last stream's length alone
(100 frames is survived four times, and then not), not on a set of bad
lengths (101 then 60 lost the 3rd start; 101 alone lost the 4th, 60 alone
none), and not on a running total: a search for a period and a per-stream
offset such that a start fails exactly when the total of the earlier
streams' frames falls in one part of the period found none, over 9 failed
and 126 clean starts and periods of 6 to 420 frames.

**The stored firmware does not do it.** The second and third sequences,
read the same way from the camera running by itself (no controller,
microphone closed), ran 24 streams each without a fault. As with the 4K
hang, this belongs to the firmware as booted into RAM with a host
attached, not to the firmware as such. What differs is not established;
item 13 ends on the same question.

**`drain` prevents it** as it prevents the 4K hang (item 16), and
plausibly for the same reason: with nothing in the sender, the close
leaves nothing behind. With the sessions of item 16, 88 streams have been
closed with `drain`, 12 of them 4K, and the 83 starts that followed were
all clean.

Not established: what a plain close leaves behind in the firmware and why
it takes several to matter; whether streams longer than 300 frames behave
differently (a call is thousands of frames long, and nothing that long
was tried in a varying sequence); and one session that does not fit, the
five 100-frame streams of item 16's first table, which were all clean on
the same day and build.

In practice. A client that can say `drain` and `resume` should say them
at every close and open, at any size; decomposer does. A program that
opens the camera directly, a browser for example, cannot: under it the
session ends at some stream start, the third at the earliest in these
tests and the eighteenth at the latest. `opalctl serve` then exits, the
camera returns to its stored firmware by itself, and a new session can be
started. Tests on the bench must use `drain` as well, or they measure this
finding and not what they set out to: a loop of `v4l2-ctl
--stream-count=100` loses its fifth start.

## Not yet measured

- Why leftover 4K data stops the video sender, and why the stored firmware
  recovers from the same situation (item 16).
- How early after boot the stored firmware's microphone must have been
  opened for the first video start to reset it (item 17).
- What a close without `drain` leaves behind in the firmware, and whether
  streams of thousands of frames behave like the short ones measured
  (item 18).
- Host autofocus with a person in the frame.
- Sessions longer than an hour.
- Behaviour on a High-Speed (USB 2) link with the preview enabled.
