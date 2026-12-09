# 12 – What counts, and the record so far

## What counts

The Opal C1 has a reputation for being unreliable on its stock software:
owners report constant disconnects, the app crashing during calls, and the
computer not recognising the camera
([Product Hunt reviews](https://www.producthunt.com/posts/opal-c1/reviews),
[Opal's own troubleshooting pages](https://support.opalcamera.com/troubleshooting/8yMHf2r5pRgeudCv7Tieh8)).
The owner of the camera this project was built on saw the same with the
stock firmware and the latest Composer (Opal's macOS application) on a 2019 MacBook Pro, including
states that only unplugging the camera would clear.

A bench count of failed stream restarts (page 11, item 13) is therefore not
the measure of whether this controller is better than stock. These are, as
set by the owner on 2026-11-18:

1. **Full power cycles.** How often the camera reaches a state that only
   unplugging it clears. The target is zero.
2. **Failures in real use.** Whether the camera or the microphone fails
   during an actual video call.
3. **Features.** Whether the controller exposes what the stock software
   cannot offer in the same mode.

## The record

Add a line whenever one of these happens, and a line for each real call.
Experiments that deliberately provoke the camera are recorded as such.

### 1. Full power cycles

| Date | What happened | In normal use? |
|---|---|---|
| 2026-12-08 | Camera attached and powered but not seen by the laptop on one port, through replugs. It followed an experiment that booted the firmware into RAM at 480 Mbit/s. The camera was alive; the laptop's USB controller was stuck and a driver rebind cured it (page 08, item 9). | No: provoked, and a host fault |
| 2026-11-20 | Bootloader loop from the moment the camera was plugged in, for hours and on three ports. Not a firmware or controller fault: the USB 3 link was missing in that orientation of the plug, and turning the plug over cured it (page 08, item 7). Unplugging did not help. | Yes, but a cable fault |
| 2026-11-18 | Camera absent from the bus until unplugged. It followed an experiment that booted the firmware into RAM, killed the host on purpose and then opened the video stream (with the 1.5 s watchdog). | No: provoked |

In normal use under the controller, through decomposer: none caused by
the firmware or the controller so far.
Every other loss of the camera on record, including the failed restarts of
page 11, cleared by itself in about 40 s (longest: under 2 minutes).

De-authorizing the camera's USB root hubs for 30 s (`authorized` in sysfs)
was tried on 2026-11-20 and did nothing for the loop above. It is untested
on a camera that is merely absent.

A lesson for reading this record, and reports of this camera elsewhere: a
plug that carries USB 3 in one orientation only produces exactly the
"dead until replugged" behaviour the camera is known for, since a replug
has an even chance of landing the other way round. How much of the
camera's reputation that explains is not known.

From 2026-12-07 to 2026-12-08 the controller could not hold a session at
all: every boot was lost three seconds in and decomposer ran on the stored
firmware. Nothing had to be unplugged for it. The cause was on the host, a
dictation tool installed on 2026-12-05 that kept the camera's microphone
open through the boot (page 11, item 15).

### 2. Real use

| Date | Use | Camera | Microphone |
|---|---|---|---|
| 2026-11-18 | Zoom call in Chrome, through decomposer with the controller | No failure; autofocus reported as working well with a person in frame | No failure |
| 2026-11-18 | Two one-hour soaks, viewers opening and closing the virtual camera (40, then 120) | 0 failures, one session throughout | Recording verified before and after |

Bench sessions on 2026-12-08 found a risk that none of the use above
met: a session in which the video is opened and closed several times
without the service's `drain` ends at one of the starts
([page 13](13-starting-and-stopping.md)). decomposer keeps the camera's
stream open through a call and says `drain` when it does close one. A
program that opens the camera directly cannot.

One problem on the day of the call was not the camera: Chrome did not list
the virtual cameras until the PipeWire session manager was restarted
(decomposer's `doctor` now checks for this).

### 3. Features the stock software does not give in call mode

With the camera's own firmware as stored, call mode offers no manual
focus, white balance, focus or exposure regions, effects or scenes, and
reports nothing about lens, exposure or gain. Under the controller all of
these work with the microphone on, with automatic and manual settings, and
autofocus is done by the host (sharper than the stored firmware on the
static test scene: 3.97 to 4.11 against 3.31 to 3.81).

## Reading the record

Criterion 3 is met. Criteria 1 and 2 are counts over time, and one day is
not enough to claim them: the record has to stay clean over weeks of real
calls. What can be said today is that nothing in normal use has needed a
power cycle or failed during a call.
