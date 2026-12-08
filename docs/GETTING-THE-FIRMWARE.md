# Getting your camera's firmware

opal-controller runs the Opal C1's own firmware from RAM. It does not
contain that firmware and never will: the firmware is Opal's, and the only
copy you may use is the one inside the camera you own. This page takes an
owner from a camera in a drawer to a first session under the controller.

Two promises hold throughout:

- **Nothing is written to the camera.** Every step reads from it or boots
  into its RAM. Unplugging the camera returns it to exactly what it was.
- **Nothing leaves your machine.** The copy of the firmware you make stays
  in a file of yours. Do not publish it.

Everything here was worked out and measured on one camera, whose firmware
reports version 4.10. If yours differs, step 4 will tell you.

## What you need

- An Opal C1 and a Linux machine.
- **A working USB 3 link.** This matters more than anything else on the
  page. Use a USB 3 port, directly, and a cable that carries USB 3 data.
- A C++17 compiler, CMake, Ninja, git, Python 3 with `venv` and `pip`, the
  development files of libusb-1.0 and zlib (on Arch `libusb zlib`, on
  Debian and Ubuntu `libusb-1.0-0-dev zlib1g-dev`), and
  [uv](https://docs.astral.sh/uv/) for one script.
- `~/.local/bin` on your `PATH`.
- Time: on the laptop this was developed on, the build took 77 seconds
  from nothing, the copy ten, and the first session under a minute.

It was all done on one aarch64 laptop. Nothing is specific to that, but an
x86_64 machine is untested.

## 1. Let your user open the camera

The camera shows three faces on USB, all under vendor id `03e7`: its
bootloader (`f63c`), its stored firmware (`f63d`) and firmware running from
RAM (`f63b`). Your user must be allowed to open all three:

```
echo 'SUBSYSTEM=="usb", ATTRS{idVendor}=="03e7", TAG+="uaccess"' |
  sudo tee /etc/udev/rules.d/60-opal-c1.rules
sudo udevadm control --reload
```

Unplug the camera and plug it back in. (If you use
[decomposer](https://github.com/fidecastro/decomposer), its setup installs
this rule already.)

## 2. Build opalctl

```
git clone https://github.com/fidecastro/opal-controller
cd opal-controller
deps/build.sh
cmake -S . -B build -G Ninja && cmake --build build
ctest --test-dir build
install -Dm755 build/opalctl ~/.local/bin/opalctl
```

`deps/build.sh` fetches and builds the one version of Luxonis's host library
this firmware can talk to; the README says why it has to be that one. It
needs the network: it clones two public repositories (Luxonis's
depthai-core and Opal's fork of depthai-shared).

Now check the link:

```
$ opalctl status
flash  port 4-1  5000 Mbps
```

`flash` is the stored firmware. **The speed must read 5000.** If it reads
480, or the camera shows as `bootloader`, or comes and goes, see "When it
does not work" below before going on.

## 3. Copy the camera's flash to a file

First close anything that is using the camera (a browser tab, a call,
decomposer), and check that `opalctl status` still says
`flash … 5000 Mbps`. Then:

```
uv run --with 'depthai<3' python tools/backup_flash.py ~/opal-c1-flash.bin
```

(`depthai<3` resolved to version 2.34.0.0 when this was written, and that
is what the script was run with.)

On the one run timed, the read took ten seconds. It ends by printing the
file's size (16,777,216 bytes on the camera measured) and its SHA-256. The
camera went back to its stored firmware by itself 13 seconds later; check
with `opalctl status`, and if it has not returned after a minute, unplug
it for a minute.

If the script says it found no camera, `opalctl status` will say why: the
camera is not on its stored firmware, or step 1's rule is not in effect
(unplug and replug after installing it). The script explains at its
top how it reads the flash without writing to it; it is short, and worth
reading before you run it.

While it runs, the library prints a warning that the camera's bootloader
(0.0.15) is old and that upgrading is advised. **Ignore it.** Upgrading means
writing to the camera's flash, which nothing here does or needs.

Keep the file. It is your only copy of the camera's firmware, and the way
back to it should anything ever happen to the camera's flash.

If uv finds no `depthai` build for your Python, give it an older one:
`uv run --python 3.12 --with 'depthai<3' python tools/backup_flash.py …`.

## 4. Take the three files out of it

```
opalctl extract ~/opal-c1-flash.bin
```

This works on the file alone; the camera is not involved. It checks every
part of the firmware package against the package's own checksums and then
writes, into `~/.local/share/opal-controller/`:

| File | What it is | Size on firmware 4.10 |
|---|---|---|
| `firmware.mvcmd` | the firmware image that is booted into RAM | 25,206,099 bytes |
| `camTuning.bin` | the sensor's tuning | 195,916 bytes |
| `detection.blob` | the detection network the shipped graph uses | 1,344,256 bytes |

It then says one of two things:

- *"This is the firmware package opal-controller was developed and measured
  with."* Your camera carries the same firmware as the one camera
  everything here was measured on.
- *"NOTE: this package differs…"* Your camera carries another firmware
  version. The files are intact and you can try them, but nothing here has
  been measured against them. Please open an issue with the section sizes
  `extract` printed (not the files), so that the difference can be recorded.

For firmware 4.10 the SHA-256 sums are:

```
3628b3074df89fba15fd6e6d9d41c0289ab1c991b02d3a2d67329d5bb7241ffc  firmware.mvcmd
f41c80032c262d69631be3a0f41264138a335e1948882b3c1bf5d9270a6e95d6  camTuning.bin
3d59700823e1c20862079fc9531d0ae589790c7c0a112488ec27bded24722c5b  detection.blob
```

`extract` refuses to replace files that are already there; `--force`
overrides that, and `--out DIR` writes somewhere else.

## 5. A first session

Close anything that is using the camera or its microphone. To see whether
something on your machine is holding the microphone:

```
for c in /proc/asound/card*; do
  grep -qs 03e7 $c/usbid && cat $c/pcm0c/sub0/status | head -1
done
```

`closed` is what you want. Anything else (`state: RUNNING`, for instance)
means a program has the microphone open; find and close it, or see the
microphone note below. Then:

```
D=~/.local/share/opal-controller
opalctl session --fw $D/firmware.mvcmd --tuning $D/camTuning.bin \
  --detection-blob $D/detection.blob --mic-nodes --seconds 20
```

The camera leaves the bus, passes through its bootloader, and comes back as
firmware in RAM about five seconds later. The controller waits six seconds
more, opens the video for twenty, and then lets the camera go back to its
stored firmware. A good run ends with a line like:

```
session 1/1: clean  boot 5.4s  first frame 0.3s  streamed 20s  video 606 ...
```

`clean` is the word to look for. The run is also written, event by event,
under `~/.local/state/opal-controller/runs/`. Afterwards `opalctl status`
should say `flash` again; if it says `ram-opal` (the firmware was left
running with nobody attached), `opalctl reset` sends it back.

## 6. Using it

- **With decomposer** (a Linux application for this camera, with a control
  panel and a virtual camera): once `opalctl` and the three files are in
  place it uses them without further setting; its `decomposer setup-hybrid`
  command does everything on this page for you, and its `docs/SETUP.md` has
  a section on it. decomposer then starts
  `opalctl serve` by itself, and its panel gains manual focus, white
  balance, tap-to-focus and effects while the microphone stays on. It also
  takes care of the microphone rule below.
- **By itself**: `opalctl serve` holds a session and takes commands on a
  Unix socket. The README's "Service mode" has a command line to copy, how
  to send a request by hand, and every request and reply.

## When it does not work

Most trouble with this camera is the USB link or timing, not the firmware.
In the order worth checking:

| What you see | What it means | What to do |
|---|---|---|
| `opalctl status` alternates between `bootloader` and `absent`, for minutes | No USB 3 link. The bootloader speaks USB 2; the firmware cannot come up | **Turn the USB-C plug over at the camera end.** Each orientation uses different wires and one side can fail alone. Then the other end, another cable, another port |
| `flash … 480 Mbps` | The stored firmware came up on a USB 2 link | Do not start a session. Run `opalctl reset` and check again (that brought back 5000 the one time it was tried); if it stays at 480, treat it as the row above |
| `device_lost … before video open`, about 3 s after the boot | A program on your machine is holding the camera's **microphone** open | See the microphone note below |
| `absent`, and no bootloader either | The camera needs its power removed | Unplug it for a full minute |
| `refused`, with `ram-stock` or `ram-opal` | Another program has the camera, or left firmware running in RAM | Close it, or `opalctl reset` if nothing should have it |
| `refused`, with `absent` | The camera is not on the bus | Check the cable; then the rows above |

**The microphone note.** The firmware in RAM drops off the bus if the host
is streaming its microphone during the seconds before the video is opened.
PipeWire's own brief look at a new microphone is survived; a program that
keeps microphones open is not (dictation tools that keep inputs ready,
recorders, a call already running). The measurements are in
[knowledge base 11](knowledge-base/11-controller-findings.md), item 15.

If you use decomposer, it handles this: it installs a rule that keeps the
camera's microphone off while the camera boots and switches it on once the
video is up. If you use the controller by itself, close such programs
before a boot. Where that is not possible, this WirePlumber rule (in
`~/.config/wireplumber/wireplumber.conf.d/53-opal-c1-microphone-after-video.conf`,
then `systemctl --user restart wireplumber`, with no session running)
makes the camera's sound card start switched off whenever the firmware is
in RAM:

```
monitor.alsa.rules = [
  {
    matches = [ { device.vendor.id = "0x03e7"  device.product.id = "0xf63b" } ]
    actions = { update-props = { api.acp.auto-profile = false } }
  }
]
device.profile.priority.rules = [
  {
    matches = [ { device.vendor.id = "0x03e7"  device.product.id = "0xf63b" } ]
    actions = { update-props = { priorities = [ "off" ] } }
  }
]
```

With the rule in place the microphone stays off until something switches
the card's profile on, five seconds or more after the video has started.
decomposer does that for you. By hand it is
`pw-cli set-param CARD Profile '{ index: N, save: false }'`, with the
card's id from `pw-cli ls Device` and the profile's index from
`pw-cli enum-params CARD EnumProfile`. Do not use a sound-settings panel
for it: that stores the choice, and a stored choice switches the card on
at the next boot, which is what the rule is there to prevent. The rule and
the switching were tested through decomposer only.

More failure modes, with their signatures, are in
[knowledge base 08](knowledge-base/08-failure-modes.md).

## What this does not do

- It does not update, patch or replace the firmware on the camera.
- It does not make the stored firmware any better: unplugged from the
  controller, the camera behaves as it always did.
- It has been measured on one camera. Reports from others are welcome.
