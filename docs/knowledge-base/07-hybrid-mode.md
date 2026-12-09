# 07 — Hybrid mode

> **Read with page 11.** This page records the first working hybrid session
> (November 2026) and the idea behind it, which stands. Several of its
> operating details were overtaken once the controller was built and run
> for some weeks: the graph now matches the shipped one exactly
> and includes the detection network and the audio nodes
> ([11](11-controller-findings.md), items 3, 4 and 13); `MIPI timeout` is
> not a sign of a failed boot (item 2); and the timing rules in force are
> the ones in items 1, 14 and 15. The implementation is this repository.

The capstone capability: **the shipped firmware, running from RAM, with
its full on-device image pipeline AND a live host control/data channel —
simultaneously, with no flash writes.**

The shipped product imposes a choice: flash mode gives the beautiful
on-device pipeline but no control channel; a stock RAM-boot gives a
control channel but the generic pipeline. Hybrid mode collapses the
dichotomy, because the RAM-booted *Opal* runtime accepts host-defined
graphs — so the host simply rebuilds the shipped graph, plus whatever
control nodes it wants.

## The proven configuration

Host graph (a superset of the flash graph):

```
ColorCamera(RGB, 4K30, preview 300×300)
  ├─ isp ──────> ImageManip(maxOut 4K NV12) <── Script(resize state machine)
  │                 │                        <── XLinkIn "scaler" → host: drain, resume
  │                 └─ out ──> UVC(gpios 34/37/58)      → USB video
  ├─ preview ──> PDAF(flash-tuned Kalman) ──> inputControl (focus loop!)
  ├─ preview ──> XLinkOut "prev"                        → host data
  └─ inputControl <── XLinkIn "ctrl"                    → host commands
cameraTuningBlob = the device's own tuning blob, supplied as an asset
```

Every number (PDAF Kalman constants, GPIO tables, camera modes) comes
from the device's own flash graph — see [09](09-node-reference.md).

## The five operating rules

Each rule below was established by A/B experiment; violating any of them
produces the named symptom.

### 1. The UVC stream-on starts the camera

> But not at once: the video must not be opened within 6 s of the boot
> ([11](11-controller-findings.md), item 1).

The on-device camera pipeline does not begin producing until *some
consumer activates it* — in practice, the host opening the UVC video
device. A session with no V4L2 consumer receives zero frames forever;
the first `ffmpeg`/`v4l2` grab is followed immediately by frames on
every path. **Always open the video device**, even for a moment, before
expecting data elsewhere.

### 2. `buildPipeline` is asynchronous

The RPC returns when the build is *dispatched* to the image CPU, not
finished. Calling `startPipeline` immediately deadlocks the RPC channel
(the device sits in `startPipeline` waiting for a build that is still
running). Allow **≥ 1.5 s** — 4 s is the comfortable value used by the
reference implementation — between build and start.

### 3. `startPipeline` must still be called

The device auto-starts during `buildPipeline` (`isPipelineRunning`
becomes true; a naive host concludes it is done). The data-path
bring-up, however, happens in the `startPipeline` phase. Call it; treat
"already running" style errors as success and let the retry absorb the
race (rule 2's delay makes the call clean in practice).

### 4. Camera startup logs are noisy, not fatal

> `MIPI timeout` belongs in the list of noise too
> ([11](11-controller-findings.md), item 2): its absence is not the marker
> of a good boot. Frames arriving is.

`Starting camera 0` twice, `Skipping command START for already activated
camera`, and per-consumer power sequencing are all normal. The marker
that matters is `MIPI Start /dev/mipi4` followed by *absence of*
`MIPI timeout`.

### 5. The focus loop is host-programmable end to end

`XLinkIn → ColorCamera.inputControl` accepts standard
`CameraControl` messages. Manual-focus values propagate to the PDAF
pipeline and the lens physically moves — verified by sharpness analysis
of concurrent UVC captures across a programmed sweep (focus 160 → 80:
sharpness 2.34 → 2.02 during transition → 2.38 settled).

## Verified results (single session, no resets)

| Metric | Value |
|--------|-------|
| Preview frames delivered to host queue | 2,757 |
| UVC frames captured concurrently (1080p NV12) | 2,817 |
| Programmatic focus changes while streaming | 2 (sweep), acked on-device |
| Host→device control round-trips | continuous, no errors |
| Session stability | > 3 min, RPC live throughout |
| Flash writes | zero |

## Known residual (as first seen; both since explained)

Both points below were resolved later: the first is not a failure at all
([11](11-controller-findings.md), item 2), and the second was a fault in
the host-side node classes, now fixed (item 3).

- ~50 % of boots hit a `MIPI timeout` during camera bring-up; the device
  then cycles and the next attempt is clean. Retry boot; see
  [08](08-failure-modes.md).
- Adding AudioMic/UAC nodes to the *host graph* occasionally triggers a
  device-side resource race during build (device reboots, its partially
  built graph keeps running). The mic itself works — the UAC gadget
  streams 48 kHz stereo once any successful build completed. Prefer
  the audio-less host graph + device-side audio, or retry.

## Reference implementation

`opalctl`, in this repository: `adapters/src/depthai_camera.cpp` builds the
graph, and `opalctl graph` prints it.

## Related pages

- [04 – Runtime architecture](04-runtime-architecture.md)
- [05 – Host protocol](05-host-protocol.md)
- [08 – Failure modes](08-failure-modes.md)
