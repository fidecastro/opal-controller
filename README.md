# opal-controller

Runs the Opal C1 webcam's own firmware from RAM on Linux, under supervision,
and gives you the controls the camera has but does not offer by itself:
manual focus, white balance, exposure regions, effects, and a focus that
holds still. The microphone keeps working. **Nothing is ever written to the
camera**; unplug it and it is exactly what it was.

It is a command-line program, `opalctl`, and the record of how the camera's
firmware works that made it possible.

> Not affiliated with Opal Camera or Luxonis. This repository contains no
> Opal firmware: you copy that from the camera you own
> ([docs/GETTING-THE-FIRMWARE.md](docs/GETTING-THE-FIRMWARE.md)).

## Is this for you?

| You have | You want | Use |
|---|---|---|
| An Opal C1 on Linux | A webcam that just shows up in apps | Nothing: the camera works as a plain USB webcam as it is |
| An Opal C1 on Linux | Looks, background blur, a control panel, a virtual camera | [decomposer](https://github.com/fidecastro/decomposer), a Linux application for this camera |
| The above | Manual focus, white balance, tap-to-focus and effects **in calls, with the microphone on** | decomposer **with this controller** |
| An Opal C1 on Linux | To drive the camera from your own program, or to study it | This controller by itself |

## The problem it solves

Opal's software for the camera is a macOS application. On Linux the camera
is an ordinary USB webcam: video and a microphone, with focus, exposure and
white balance left to the camera, and no way to change them.

The controls exist. The camera is built on Luxonis's depthai platform (the
SoC and software stack of the OAK cameras), and its firmware accepts
commands over a control channel. But the firmware as stored on the camera
never opens that channel. There are two ways to get one, and each loses
something:

| | Video and picture pipeline | Microphone | Control channel |
|---|---|---|---|
| The camera as shipped (firmware started from its flash) | Opal's | yes | **no** |
| Stock Luxonis firmware booted into RAM | generic | **no** | yes |
| **Opal's own firmware booted into RAM (this project)** | Opal's | yes | yes |

The third row is what the controller does, and what these pages call
**hybrid mode**: the firmware is the camera's own, byte for byte, but it is
started by the host instead of by the camera, so the control channel is
live beside the video and the microphone.

## What you get

- **Controls**: manual focus, manual white balance, effects, scenes,
  exposure metering areas and tap-to-focus, all with the microphone on.
  (The microphone is part of the session when you pass `--mic-nodes`;
  decomposer always does.)
- **Focus that holds still.** The controller focuses the lens itself: one
  sweep, then the lens stays where the picture is sharpest and moves only
  when the scene has changed for several seconds. On the test scene it was
  sharper than the camera's own autofocus (see Autofocus).
- **A camera that is started carefully.** This firmware dies if it is
  hurried. The controller knows its timing rules (below) and keeps them, so
  a client program does not have to.
- **Supervision.** A session that has silently gone bad (a dead sensor
  link, a lost device) is ended and reported, so that it can be replaced
  before a picture is needed.
- **Settings that stick.** The firmware forgets controls sent while it is
  not streaming; the controller sends them again at each stream start.
- **A record.** Lens position, exposure and ISO from the camera's frames,
  and every session written down, event by event, with its outcome.

## What it costs

- **A one-time setup**: build the controller, copy the firmware out of
  your camera, take three files out of the copy.
  [docs/GETTING-THE-FIRMWARE.md](docs/GETTING-THE-FIRMWARE.md) is the whole
  procedure, and decomposer's `setup-hybrid` command runs it for you. The
  build took 77 seconds on the laptop this was developed on, downloads
  included; the copy took ten.
- **About 15 seconds at the start of a session**, while the camera reboots
  into RAM and settles.
- **A working USB 3 link.** The firmware needs 5 Gbit/s. A marginal cable
  or plug is the commonest cause of trouble with this camera.
- **Measured on one camera.** Everything here was worked out on a single
  Opal C1 whose firmware reports version 4.10, on one aarch64 Linux laptop.
  `opalctl extract` tells you whether your camera carries the same firmware.

## Is it safe for the camera?

- No command in this repository writes to the camera's flash, and no
  procedure in its documentation does. The firmware is booted into RAM; a
  power cycle discards it.
- Two things here talk to the camera's bootloader. `opalctl` hands it a
  firmware image to run from RAM, which is how any host starts a camera of
  this family. `tools/backup_flash.py` copies the flash to a file: it first
  runs a newer bootloader from RAM (the one on the camera is too old to
  read its own flash back), then only reads. Neither writes. The script is
  short enough to read before you run it.
- What going wrong has looked like, in weeks of provoking one camera: the
  camera had to be unplugged for a minute; a plug had to be turned over to
  get its USB 3 link back; and once, after a crash of the host, a USB port
  of the *laptop* stayed silent until its driver was reloaded. The camera
  itself has come back every time
  ([failure modes](docs/knowledge-base/08-failure-modes.md),
  [the record](docs/knowledge-base/12-field-record.md)).

## How it works, in one screen

The camera shows one of three faces on USB, all under vendor id `03e7`
(the last three rows are the other things `opalctl status` can say):

| `opalctl status` says | USB id | What is running |
|---|---|---|
| `flash` | `03e7:f63d` | The firmware stored on the camera. Video and microphone only |
| `bootloader` | `03e7:f63c` | The bootloader, waiting to be given a firmware image. USB 2 only |
| `ram-opal` | `03e7:f63b` | The camera's own firmware running from RAM, put there by a host |
| `ram-stock` | `03e7:f63b` | Luxonis's stock firmware in RAM: another program (decomposer's Studio mode, a depthai script) has the camera |
| `rom` | `03e7:2485` | The chip's boot ROM. Not seen in normal use |
| `absent` | none | Nothing with vendor id `03e7` is on the bus |

A session goes like this:

```
flash ──(one USB request)──> bootloader ──(opalctl sends firmware.mvcmd)──> ram-opal
  ^                                                                            │
  └──────────────── session ends: the camera reboots itself ───────────────────┘
```

Once the firmware is up in RAM, the controller sends it a **graph**: the
list of processing nodes (camera, scaler, USB video, autofocus, microphone)
and how they connect. Each node it sends is set up exactly as in the graph
the camera ships with, because the firmware misbehaves when they differ. It
adds two nodes of its own, one that carries commands in and one that
carries a small preview and frame metadata out, and by default it leaves
out Opal's autofocus node, because the controller focuses the lens itself.
The one node that runs a program, the script that sets the video size the
host asked for, runs the controller's own script, written to do on USB 3
what the camera's does.
The microphone nodes and the camera's detection network (a small neural
network in the shipped graph; nothing here uses its output, but the graph
is not stable without it) are included when you pass `--mic-nodes` and
`--detection-blob`. Then it waits for the
firmware to settle and reports `ready`. The video and the microphone appear
to the system as the same USB devices as always; any program can open them.

## The camera's rules

These were each measured, usually the hard way. The controller keeps most
of them for you; the ones in bold are yours.

| Rule | What happens otherwise | Who keeps it |
|---|---|---|
| Do not boot a camera that has only just arrived on its stored firmware | Booted within about 8 s, the session died 3 s later, 9 times in 9 | `opalctl` waits until it has been there 12 s |
| Do not open the video within 6 s of the boot | The camera leaves the bus 1 to 2 s after stream-on | `session` waits; `serve` says `ready` only then |
| Send the shipped graph exactly, with the detection network | Every second stream start fails | `opalctl`, if you pass `--detection-blob` |
| Leave the host watchdog off | 1 stream restart in 15 resets the camera | `opalctl` (default) |
| **Boot only at 5000 Mbit/s** | A boot at 480 died and left the port silent | **You**: check `opalctl status` first |
| **Nothing may stream the microphone before the video is open** | The session dies 3 s after boot, every time | **You**, or decomposer's WirePlumber rule |
| **Give `--mic-nodes` if you want sound** | The microphone enumerates but is silent | **You** |

The measurements behind each are in
[knowledge base page 11](docs/knowledge-base/11-controller-findings.md).

## Getting started

1. Follow [docs/GETTING-THE-FIRMWARE.md](docs/GETTING-THE-FIRMWARE.md). It
   ends with a first session.
2. Then either let [decomposer](https://github.com/fidecastro/decomposer)
   run the controller for you (set `DECOMPOSER_HYBRID=1`; its
   `docs/SETUP.md` has the details), or use `opalctl serve` from your own
   program (Service mode, below).

## Build

```
deps/build.sh                      # once: fetch, pin, patch and build the host library
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
install -Dm755 build/opalctl ~/.local/bin/opalctl
```

Requirements: Linux, a C++17 compiler, CMake, Ninja, git, Python 3 with
`venv` and `pip`, and the development files of libusb-1.0 and zlib (on
Arch `libusb zlib`, on Debian and Ubuntu `libusb-1.0-0-dev zlib1g-dev`).
The last line assumes `~/.local/bin` is on your `PATH`. Built and run on
aarch64 only so far; nothing in it is specific to that, but x86_64 is
untested.

`deps/build.sh` is most of the build (77 seconds in all on the laptop this
was developed on, from nothing) and needs network access the first time. It is there because the firmware reads the graph positionally, so the
host library has to match it exactly: Luxonis's depthai-core v2.15.1, built
against Opal's fork of depthai-shared at commit `d4200a6`
([knowledge base page 05](docs/knowledge-base/05-host-protocol.md) says how
that was pinned down). The script clones both at those revisions into
`deps/src/`, applies `deps/patches/`, adds `deps/overlay/` (host-side
classes for the camera's video, autofocus and audio nodes) and builds. It
installs CMake 3.31 into a private virtualenv, because that library
predates CMake 4.

Without the host library, the core, the application layer and the tests
still build and run; only the `opalctl` binary is skipped.

## Commands

```
opalctl version                     the release this binary was built from
opalctl status                      which firmware the camera is running, and at what speed
opalctl reset                       send the camera back to its bootloader (it then boots
                                    its stored firmware as usual)
opalctl extract FLASH_DUMP [--out DIR] [--force]
                                    take the three files below out of a copy of your
                                    camera's flash (no camera needed)
opalctl session --fw F --tuning T [options]             one supervised session
opalctl soak    --fw F --tuning T --boots N [options]   repeat it, tally outcomes
opalctl serve   --fw F --tuning T [--socket PATH] [graph options]
                                    hold a session for a client program
opalctl observe [--seconds N]       measure the camera on its stored firmware
opalctl graph   [graph options]     print the graph that would be sent
```

`F`, `T` and the `--detection-blob` file are `firmware.mvcmd` (the firmware
image, in the Movidius boot format), `camTuning.bin` and `detection.blob`,
which `opalctl extract` writes to `~/.local/share/opal-controller/`
(`$XDG_DATA_HOME/opal-controller/` if that is set). They come from your own
camera and are never committed here.

`session` and `soak` also take `--seconds N` (how long each session
streams, default 60), `--label TEXT` (stored with the run) and
`--record FILE` (where the run is written, instead of the default below).
`soak` runs 10 sessions unless `--boots` says otherwise.

Exit status: 0 when every session ended `clean`; 1 when one did not; 2 for
a command line that cannot be used; 3 when the camera did not come back to
its stored firmware after a session; `serve` exits 0 when told to stop and
4 when the session ended any other way.

A session you can copy:

```
D=~/.local/share/opal-controller
opalctl session --fw $D/firmware.mvcmd --tuning $D/camTuning.bin \
  --detection-blob $D/detection.blob --mic-nodes --seconds 20
```

`session` and `soak` boot the camera only from its stored firmware or its
bootloader. In any other state they end with `refused` and say which:
`ram-stock` or `ram-opal` (a program has the camera, or left it running;
see the next paragraph), `absent`, `rom`. `serve` waits up to 90 seconds
for the camera to be bootable before it gives up the same way.

A host that dies while nothing is streaming leaves the firmware running in
RAM with nobody attached, and it stays that way. `serve --reclaim` resets
such a camera to its bootloader after seeing it for four seconds. Use it
only where no other controller can own the camera; `opalctl reset` does the
same by hand.

### Graph options

| Option | Effect |
|---|---|
| `--mic-nodes` | microphone and USB-audio nodes; without them the mic delivers no audio |
| `--autofocus host\|builtin\|pdaf\|off` | who focuses; `host` is the default (see Autofocus) |
| `--detection-blob FILE` | the shipped detection network. Give it always: the graph is not stable without it |
| `--no-control`, `--no-preview`, `--preview-pixels`, `--hold-sensor-power`, `--usb2` | one experimental variable each (`--no-control --no-preview --autofocus pdaf` is the shipped graph and nothing else) |
| `--firmware-log debug\|warn\|off` | how much of its console the firmware sends (default debug; the record and the sensor-link watch need it) |
| `--watchdog-ms N` | how long the firmware waits for the host before resetting itself (default 0: off) |
| `--video-delay N` | seconds between boot and stream-on (default 6; see below) |

### The settle rule

The firmware must not be asked to stream while it is still bringing its graph
up: it drops off the bus one to two seconds after stream-on, silently.
Measured on firmware 4.10, both on the flash firmware (opened under 6 s after
enumeration: died 6 of 6; at 6 s or later: survived 10 of 10) and RAM-booted
with the detection network (opened at boot: died 8 of 10; 6 s later: survived
6 of 6). `session` waits before opening the video; `serve` reports `ready`
only after the wait. The constant and its measurements are in
`core/include/opalctl/core/model.hpp`.

### Outcomes

Every session ends with one of these, on the last line and in the record:

| Outcome | Meaning |
|---|---|
| `clean` | ran for the requested time |
| `interrupted` | stopped by you |
| `refused` | the camera was not on its stored firmware or in its bootloader; the line says what it was |
| `boot_failed` | the RAM boot or the graph build failed |
| `no_video_node` | booted, but the video device never appeared |
| `no_frames` | video opened, but the sensor never produced |
| `stalled` | frames flowed, then stopped, camera still present |
| `device_lost` | the camera left the bus mid-session |
| `host_link_lost` | the control channel died; the video may still be running |
| `sensor_link_lost` | the firmware kept reporting a dead sensor link while idle |

[docs/GETTING-THE-FIRMWARE.md](docs/GETTING-THE-FIRMWARE.md) has a table of
what to do about the common ones.

### Service mode

`opalctl serve` boots the camera, waits out the settle time and then holds
the session. It does not open the video device: that belongs to the client.
Requests are one text line per connection on a Unix socket (default
`$XDG_RUNTIME_DIR/opal-controller.sock`), answered with one line.

To try it by hand, start the service in one terminal:

```
D=~/.local/share/opal-controller
opalctl serve --fw $D/firmware.mvcmd --tuning $D/camTuning.bin \
  --detection-blob $D/detection.blob --mic-nodes
```

and talk to it from another (`socat` is one way to send a line):

```
$ echo status | socat - UNIX-CONNECT:$XDG_RUNTIME_DIR/opal-controller.sock
ok ready streaming=1 frames=24464 lens=156 exposure_us=11781 iso=100 focus=locked
$ echo 'wb 4500' | socat - UNIX-CONNECT:$XDG_RUNTIME_DIR/opal-controller.sock
ok
```

(The first reply is from a session with the video open.) Once `status`
says `ready`, open the camera's video as you would any webcam
(`v4l2-ctl --list-devices` shows it as "Opal C1"; a browser, OBS, `ffplay`
or `mpv` will do). Settings take effect when the video is streaming.

The requests:

```
status              ok waiting | ok booting | ok settling
                    ok ready streaming=0|1 frames=N lens=N exposure_us=N iso=N focus=STATE
focus N | auto      lens position 0..255, or continuous autofocus
wb K | auto         white balance 1000..12000 K, or automatic
effect NAME         off mono negative solarize sepia posterize whiteboard blackboard aqua
scene NAME          off face_priority action portrait landscape night ... (core/control.hpp)
ae-region X Y W H   meter exposure from this area, in sensor pixels (3840x2160)
af-region X Y W H   focus once on this area
drain               say this before you close the video
resume W H          say this once the video is open again, with its size
quit                end the session; the camera returns to its flash firmware
```

`lens`, `exposure_us` and `iso` are what the camera last reported in its
frame metadata, so a client can see what automatic focus and exposure chose.
`focus` is `sweep`, `refine`, `climb`, `settle` or `locked` under host
autofocus, `manual` after `focus N`, and `idle` while nothing streams; with
`--autofocus` set to anything but `host` it is `firmware` or `off`.

A reply starts with `ok` or `error`. The errors: `error not ready` (a
setting sent before `ready`), `error the camera is not streaming`
(`af-region` with no video open), `error unknown command`, and
`error` followed by what was wrong with a value. `status` answers
`ok ended` once the session is over.

The firmware silently ignores a control that arrives while the sensor is not
streaming (measured: a lens position sent before stream-on never reached the
lens). The service therefore keeps the latest request per setting and sends
them all one second after the video stream starts, and again each time it
restarts. Clients may send settings at any time after `ready`. `af-region`
is a one-off action, not a setting, and is refused while nothing streams.

`drain` and `resume` are for a client that opens and closes the video
itself, and such a client should say them at every close and open. What a
closed stream leaves in the firmware's video sender stops a later stream
from starting: the next one after a 3840x2160 stream, and at the smaller
sizes one some streams later (known limits, below). `drain` stops the
camera feeding the sender, so that
it is empty when the stream closes: send it, wait half a second, close the
video. Open the next stream first and then send `resume` with its size
(`resume 1920 1080`); until then no frames arrive. Between the two the
service reports `streaming=0` and holds settings back, whatever the sensor
does. A client that says `drain` and never `resume` is believed for 20
seconds. Do not say `resume` with no stream open: the service then waits
for frames that cannot come and ends the session after a few seconds.

Requests are not answered while the boot itself is in progress (about five
seconds); clients should retry. The service exits when the camera or the
control link is lost (exit status 4), and with status 0 on `quit` or SIGTERM.

### Autofocus

A lens position set by hand holds exactly. For automatic focus there are
three choices (`--autofocus`):

- `host`, the default: the controller focuses. On one static test scene,
  in three 45-second runs each, it reached sharpness 3.97 to 4.11 where the
  stored firmware reached 3.31 to 3.81. (Sharpness here is the mean
  absolute Laplacian of the green plane over the middle of the picture: a
  number that rises with fine detail and means nothing across scenes.)
- `pdaf`: Opal's own autofocus node (phase-detection autofocus), as in the
  shipped graph. It runs quietly now
  that the graph matches the shipped one (an earlier version of this page
  said it never settles; that was a conflict our graph caused). On the same
  scene it left the lens at 130 and sharpness was 3.36.
- `builtin`: the firmware's continuous autofocus. It wanders off the peak
  (it came to rest at lens 139, then 106, where the picture was half as
  sharp as at 133).

With `host` the controller takes the shipped 300x300 preview next to the
video, measures fine detail in the middle of it, and drives the lens:

1. Once per session: a sweep of the lens range and a closer look around the
   best position, about three seconds.
2. Then the lens is held, and probed: every 15 seconds (sooner if sharpness
   changed by a third and stayed changed for three seconds) it tries one
   lens step either side. A step is three lens units, under 1% of sharpness
   near the peak, so it cannot be seen.
3. If one side is clearly sharper, the lens follows it step by step while
   it keeps improving. "Clearly" is measured against how much the picture
   itself changed during the probe, so a moving subject does not push the
   lens around: simulated with 4% frame-to-frame jitter, it stayed within
   5 units of the peak for five minutes and still followed a real change.
4. If the picture is far softer and small steps find nothing, a new sweep.
5. In the dark it does nothing; when light returns it looks again.

`focus N` ends it, `focus auto` starts a new sweep, `af-region` sweeps for a
chosen area of the picture. The logic is `core/focus.hpp`, tested against a
simulated lens. On a High-Speed (USB 2) link the picture copy is limited to
8 frames a second, so a sweep takes longer.

### Records

Every run writes one JSON object per line under
`~/.local/state/opal-controller/runs/`: bus changes, boot time, time to first
frame, every firmware console line, image brightness and sharpness once a
second, and an `outcome` per session (the table under Outcomes). The
directory is `$XDG_STATE_HOME/opal-controller/runs/` if that is set.

## Known limits

- **Measured on one camera**, firmware 4.10, Linux on aarch64.
- **The host must not stream the camera's microphone before the video is
  opened**, or the firmware drops off the bus (knowledge base, page 11,
  item 15). The controller cannot prevent that by itself, because the
  microphone is opened by the system's sound service, not through the
  controller. decomposer prevents it with a WirePlumber rule.
- **The host watchdog is off, on purpose.** A host that boots the firmware
  into RAM normally arms a watchdog in it, and that watchdog reset the
  camera on stream restarts (8 of 126 at the library's 1.5 s). With it off,
  0 of 300 restarts failed, level with the stored firmware's 0 of 180
  (knowledge base, page 11, item 13). Those restarts were all of one
  length, which turned out to matter: see the limit on streams closed
  without `drain`, below. That is the controller alone:
  paused and resumed through decomposer, 2 of 60 cycles went wrong (item
  14), which is why decomposer keeps the camera on. The consequence: if the host dies,
  the firmware stays up in RAM until something resets it. `serve --reclaim`
  does that on the next start, and `opalctl reset` does it by hand.
- **The detection network must be in the graph.** `--detection-blob` is
  optional on the command line but not in practice: without it every second
  stream start fails.
- Host autofocus has been measured on the camera with static scenes only.
  A moving subject has been simulated, not yet measured.
- **Streams closed without `drain` cost the session, sooner or later.**
  After a 4K stream it is the very next start, 6 times in 6 (knowledge
  base, page 11, item 16). At 1080p it is a later one: in four sessions
  of streams of varying length the 3rd, 5th, 12th and 18th start failed,
  and what decides which was not found (item 18). With `drain` before
  each close and `resume` after the next open, 88 streams were closed, 12
  of them 4K, and all 83 starts that followed were clean, among them the
  two sequences that had lost the 5th and the 18th. decomposer says both
  by itself. A program that opens the camera directly, a browser for
  example, says neither: under it the session ends at some stream start,
  `opalctl serve` exits, and a new session has to be started.
  [Page 13](docs/knowledge-base/13-starting-and-stopping.md) is the short
  account.
- The longest session measured so far is one hour (clean: no device loss,
  no restart), and real use so far is one camera on one desk; see
  [the record](docs/knowledge-base/12-field-record.md).
- Linux only: the controller reads sysfs and V4L2.

## How to judge it

The Opal C1 has a reputation for being unreliable on its stock software.
Three things decide whether this controller is better, as set by the owner
of the camera it was built on: whether full power cycles (unplugging the
camera to revive it) can be brought to zero; whether the camera or
microphone fails midway through real video calls; and whether it exposes
features the stock software cannot. The running record, including the days
it failed, is
[knowledge base page 12](docs/knowledge-base/12-field-record.md).

## For contributors, and for agents

- [AGENTS.md](AGENTS.md) is the short list of rules for anyone, human or
  agent, who runs commands against a real camera or changes this code.
- The code is hexagonal, and the test step enforces it.

### Layout

```
core/      domain facts and decisions: USB personalities, the graph spec,
           session supervision, log classification. Standard library only.
ports/     the interfaces the application needs: camera link, USB bus,
           video consumer, recorder, clock. Standard library only.
app/       one supervised session, and the soak that repeats it.
           Depends on core/ and ports/ only.
adapters/  depthai (one file), sysfs + libusb, V4L2, JSONL, system clock.
cmd/       opalctl, the composition root.
tests/     core and app tests against fake ports; the architecture tripwire.
docs/      GETTING-THE-FIRMWARE.md: an owner's way in.
           knowledge-base/: how the firmware works.
tools/     backup_flash.py: copy a camera's flash to a file, read-only.
```

`tests/check_architecture.sh` fails the test step if an inner layer includes
anything beyond the standard library, or if depthai appears outside
`adapters/src/depthai_camera.cpp`.

## Documentation

| Page | Read it when |
|---|---|
| [docs/GETTING-THE-FIRMWARE.md](docs/GETTING-THE-FIRMWARE.md) | You own a camera and want a first session |
| [AGENTS.md](AGENTS.md) | You, or an agent working for you, will run commands against the camera |
| [Knowledge base](docs/knowledge-base/README.md) | You want to know how the firmware works, or why a rule exists |
| [08 – Failure modes](docs/knowledge-base/08-failure-modes.md) | Something went wrong |
| [11 – Controller findings](docs/knowledge-base/11-controller-findings.md) | You want the measurement behind a statement on this page |
| [12 – The record](docs/knowledge-base/12-field-record.md) | You want to know how it has held up in use |
| [13 – Starting and stopping the video](docs/knowledge-base/13-starting-and-stopping.md) | You write a program that opens the camera, or want to know what was tested about stream starts and stops |

## Licence

The project code and documentation are licensed under the [MIT License](LICENSE).
The DepthAI patches and node overlays include material covered by the
[Luxonis MIT notice](THIRD-PARTY-NOTICES.md). The camera firmware belongs
to its respective rights holders and is supplied by the camera owner.
