# 13 – Starting and stopping the video: what was tested

This camera is touchy at two moments: when a video stream starts, and when
one stops. On 2026-12-08 about 140 sessions under this controller, and
some forty trials on the camera by itself, were run on one camera to find
out exactly how. This page is the short account, for someone deciding
whether to trust the camera under this controller or writing a program
that opens it. The measurements, table by table, are on
[page 11](11-controller-findings.md), items 15 to 18.

## The four things that go wrong

| | Firmware | What happens | When | What prevents it |
|---|---|---|---|---|
| 1 | in RAM | The camera drops off USB three seconds after it boots | A program on the computer is recording from the camera's microphone before the video opens | Keep the microphone closed until the video is open |
| 2 | stored | The camera resets two seconds into its first video stream | The microphone has been recording since the camera started | Close the microphone for that first start |
| 3 | in RAM | The stream after a 4K stream never starts | Every time a 4K stream is closed | Say `drain` before closing |
| 4 | in RAM | A stream some starts later never starts | After a few streams have been closed; which one is not predictable | Say `drain` before closing |

"In RAM" is how this controller runs the camera; "stored" is the camera
by itself, as Opal ships it. None of the four needs the camera unplugged.
It returns to its stored firmware by itself, or as soon as the session is
ended, in under a minute.

## How sure

| | Without the remedy | With it |
|---|---|---|
| 1 | lost in 4 trials of 4 with the microphone recording as the video opened | clean in 9 of 9 with it closed by then, or opened afterwards |
| 2 | reset 7 times in 7 | clean 12 times in 12, and 13 later starts of 13 with the microphone recording |
| 3 | hung 6 times in 6 | 12 4K streams closed with `drain`: every following start clean |
| 4 | lost in 4 sessions of 4 with streams of varying length, at the 3rd, 5th, 12th and 18th start | the sequences that lost the 5th and the 18th ran 24 streams each, clean |

For 3 and 4 together: 88 streams closed with `drain`, and the 83 starts
that followed were all clean.

## What is understood, and what is not

**1 and 2** are the same weakness seen twice: this firmware cannot have
its microphone running while its video starts for the first time. Why is
not known. Once the video has started once, the microphone can run
through any number of later starts.

**3** is understood as far as the outside of the firmware allows. When a
4K stream is closed, part of a 4K picture is still waiting to be sent. At
the next start the camera sends that first and stops there. `drain` makes
the camera stop feeding its sender half a second before the close, so that
nothing is waiting.

**4** is not understood. The camera gets through a few closes and then
one start fails. Which start it is depends on how long each earlier stream
ran, and for a given sequence it is the same every time: five streams of
exactly 100 frames lost the fifth start 21 times in 21, while eight
streams of exactly 103 frames lost none. No rule connecting the lengths to
the failing start was found, and a simple one was searched for. It is not
how the program closes the stream, how long it waits before the next, or
anything the computer sends. Because `drain` cures it, it is very likely
the same kind of leftover as in 3, in a smaller and slower form.

**The camera by itself has neither 3 nor 4.** On its stored firmware the
same 4K sequences and the same sequences of varying length ran clean (24
streams each for the two that had lost the 5th and the 18th start). Both
belong to running the firmware from RAM, which is what gives the controls.
Why is not known.

## What this means for you

- **Through decomposer**: all four are handled. It keeps the microphone
  off until the video is open on either firmware, and says `drain` and
  `resume` at every close and open.
- **A program of your own talking to `opalctl serve`**: send `drain`, wait
  half a second, close the video; open the next stream, then send
  `resume W H`. At every size, not only 4K.
- **A browser or any program opening the camera directly** under
  `opalctl serve`: it cannot say `drain`. Expect the session to end at
  some stream start, and start a new one. If you open the camera once and
  leave it open for the whole call, there is no close to go wrong.
- **Testing**: a test that opens and closes the video in a loop without
  `drain` will find finding 4 and nothing else.

## What was not tested

- Streams longer than about ten seconds in the sequences of finding 4.
  Real calls run for thousands of pictures; whether the length of a long
  stream matters in the same way is not known.
- A second camera. Everything here is one camera, firmware 4.10.
- Whether a controller could protect a program that cannot say `drain`.
  One attempt, a `resume` sent after each close, does not work.

## How the tests were run

Each session boots the firmware under `opalctl serve`, then opens and
closes the video with a small V4L2 reader that takes a set number of
frames, with four to eight seconds between streams, and counts what
arrives. A failed start is one that does not deliver the frames asked for.
The simplest reproduction of finding 4, with `opalctl serve` running and
nothing else using the camera:

```
for i in 1 2 3 4 5; do
  v4l2-ctl -d /dev/videoN --set-fmt-video=width=1920,height=1080,pixelformat=NV12 \
           --stream-mmap --stream-count=100 --stream-to=/dev/null
  sleep 5
done
```

The fifth run gets 8 frames and the camera leaves the bus.
