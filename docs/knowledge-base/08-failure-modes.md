# 08 — Failure modes & recovery

Every failure mode observed during the study, its signature, root cause
where known, and the safe recovery. **No procedure here writes flash.**

## 1. Boot flake: `MIPI timeout`

> Later measurement ([11](11-controller-findings.md), item 2): the
> `MIPI timeout` line also appears in sessions that stream cleanly from
> start to end. It is not a reliable sign of a failed boot; judge a boot by
> whether frames arrive.

- **Signature**: boot log reaches `MIPI Start /dev/mipi4 lanes 4` then
  `MIPI timeout` ~200 ms later; camera never produces; device may cycle.
- **Frequency**: roughly every other boot; unaffected by host behaviour.
- **Cause**: sensor/MIPI bring-up race in the camera power sequencing
  (the `expander_cam_gpios` init reports `SC = 27` even on good boots —
  the expander path is marginal).
- **Recovery** (as first written; the host watchdog is now off, see
  [11](11-controller-findings.md), item 13, and `opalctl` judges a session
  by its frames): watchdog cycles the device; the next boot is clean. Just
  retry. For long-running systems, wrap the session start in
  verify-and-retry (check for `MIPI timeout` in the log OR simply check
  for frames within N seconds and re-boot).

## 2. Watchdog boot loop (the "boot graveyard")

- **Signature**: `f63c` bootloader appears, disappears ~13–20 s later,
  reappears — for hours. No `f63d`. Happens after interrupted sessions
  or unlucky power events; the flash boot itself retries forever.
- **Recovery, in order of preference**:
  1. **Full power decay**: unplug, wait 30–60 s (USB-PD contract and
     rails fully discharge), replug. Reliably restores normal boot.
  2. RAM-boot any known-good image from the bootloader state
     (`bootMemory` path) — the device then behaves; a subsequent
     controlled reset returns it to flash boot.
  3. EP0 verb `00 F5 0DA1` (see [03](03-boot-and-usb.md)) recovers a
     device stranded in a RAM state without a host session.
- **Do not** panic-replug quickly; short power cycles prolong the loop.

## 3. Device-side `map::at` / `Invalid Member Count` during graph build

- **Signature**: host `startPipeline` dies; device relays a remote
  exception. Empty graphs fail too.
- **Cause**: host property-struct layouts do not match the firmware's
  compiled-in structures (version skew; see [05](05-host-protocol.md)).
- **Fix**: build the host against the matching shared headers
  (`d4200a6`) — or decode and match the device blobs per
  [06](06-serialization.md).

## 4. `startPipeline` RPC deadlock

- **Signature**: host hangs in the RPC; device log stops after
  `LRT - build pipeline call`.
- **Cause**: `buildPipeline` is asynchronous; an immediate
  `startPipeline` waits on a build still in flight.
- **Fix**: delay ≥ 1.5 s between build and start
  ([07](07-hybrid-mode.md), rule 2).

## 5. Node-324 build reboot (audio-graph builds)

> Fixed. The cause was host-side node classes that sent empty port tables
> ([11](11-controller-findings.md), item 3). With the classes in
> `deps/overlay/` the audio graph builds every time.

- **Signature**: with `AudioMic`/`UAC` in the host graph, the device
  sometimes power-cycles during build (`Fatal … 'Node' '324'`), host
  sees `X_LINK_ERROR` on the RPC stream.
- **Behaviour**: the partially built graph keeps running on the device —
  video and audio outputs stay live; only the host session dies.
- **Fix**: boot-retry. Audio-less graphs never exhibit it.

## 6. Zero frames despite a healthy graph

- **Signature**: queues registered, camera logs clean, no data.
- **Cause**: the camera pipeline waits for a consumer
  ([07](07-hybrid-mode.md), rule 1).
- **Fix**: open the UVC device once (`ffmpeg -f v4l2 -i … -frames:v 1`),
  but not within 6 s of the boot ([11](11-controller-findings.md), item 1).

## 7. No USB 3 link: the bootloader loop that power cycling does not cure

- **Signature**: `f63c` bootloader at 480 Mbit/s for about 12 s, absent
  for about 9 s, repeating for hours. Never `f63d`. Unplugging for
  minutes changes nothing; so does moving to another port.
- **Cause**: the SuperSpeed pairs are not connected. The bootloader
  speaks USB 2 and works; the stored firmware did not come up on USB 2
  in this state, so it never enumerated and the watchdog returned the
  camera to its bootloader. One orientation of a USB-C plug can lose
  SuperSpeed by itself, because each orientation uses different pairs.
  (An earlier version of this page said the stored firmware is USB 3
  only. That is too strong: see item 8.)
- **How it was established** (2026-11-20, the camera's own cable, three
  laptop ports): with the camera looping, stock DepthAI booted into RAM at
  USB 2 speed worked (sensor found, chip at 35 C, link held); the same
  boot at USB 3 speed never appeared on the bus; Opal's firmware booted
  into RAM did not appear either, with or without `--usb2`.
- **Fix**: turn the USB-C plug over at the camera end. That alone ended
  the loop: the camera enumerated at 5 Gbit/s at once. Otherwise the other
  end, another cable that carries USB 3 data, a direct port.
- **What did not help**: de-authorizing the USB root hubs for 30 s
  (`authorized` in sysfs), and a RAM boot of Opal's firmware from the
  bootloader window.
- This looks the same as item 2 from the host. Check the plug before
  waiting out a power decay.

## 8. Stored firmware at 480 Mbit/s

- **Signature**: `f63d` enumerates, but at 480 Mbit/s, on a port and cable
  that have carried 5000.
- **Seen** (2026-12-08, the camera's own cable): after crashes of the RAM
  firmware, and once after an ordinary session with nothing touched (one
  return through the bootloader in about a dozen). The host's USB 3 port
  reported no receiver at all, or a receiver whose link never trained.
- **Cause**: not established. The cable is marginal: on the same day the
  same plug gave 5000, 480 and the loop of item 7 at different moments.
- **Do not boot from it.** A RAM boot started at 480 Mbit/s died and left
  the camera silent on that port (item 9).
- **Fix**: `opalctl reset` sends the camera through its bootloader again;
  that brought it back at 5000 the one time it was tried. Otherwise treat
  it as item 7.

## 9. Camera powered and attached, but the host sees no USB device

- **Signature**: after a crash, the USB-C port reports a partner and
  supplies 5 V, but nothing enumerates and the kernel log is silent.
  Replugging, turning the plug over and waiting do not help. The camera
  enumerates at once on another port.
- **Cause**: the host's USB controller, not the camera. Seen on a Qualcomm
  X1 laptop (`dwc3-qcom`): the camera was alive on its stored firmware
  throughout.
- **Fix**: unbind and bind the controller's driver, or reboot the host.
  A device on that port that is known to work tells the two cases apart.

## 10. The host streams the microphone before the video is open

- **Signature**: `device_lost`, "before video open", about 3.3 to 3.5 s
  after the boot, every time; the firmware's console shows only its normal
  start. The same signature as booting a camera that has only just arrived
  ([11](11-controller-findings.md), item 14).
- **Cause**: a program on the host keeps the camera's USB microphone
  streaming from the moment it enumerates. Measurements and the fix are in
  [11](11-controller-findings.md), item 15.


## 11. Camera lost on a stream start after a 4K stream

- **Signature**: the session has streamed 3840x2160 once; the next stream
  start, at any size, delivers two frames and the camera leaves the bus
  about a second after stream-on. `device_lost`. 6 times in 6.
- **Cause**: 4K frame data still in the firmware's video sender when the
  host closes the stream; at the next start the sender stops on it, and
  the rest of the pipeline waits ([11](11-controller-findings.md), item
  16). A hang, not a crash; the firmware resets about 5 s later. Why 4K
  and not the smaller sizes is not established.
- **Fix**: none in the firmware. Empty the sender before the close: the
  service's `drain` half a second before the stream is closed, and
  `resume W H` once the next one is open (88 closes, 12 of them 4K, and
  the 83 starts that followed were clean). decomposer does both by itself
  from the release after 1.3.0. Without them, end the session after a 4K
  stream and start a new one (about half a minute). A session that was
  lost this way returns to the stored firmware by itself.

## 12. A stream start fails after several streams closed without `drain`

- **Signature**: a session in which the video has been opened and closed
  a few times (three to eighteen in the sessions measured) by a program
  that does not say `drain`. Then one start goes wrong, in one of two
  ways: the camera leaves the bus 2 to 6 s after the open with at most 8
  frames delivered (`device_lost`), or the stream delivers 9 frames and
  stops while the camera stays on the bus and the service keeps answering.
  In the second case further opens give no frames either.
- **Cause**: not established. It depends on the lengths of the streams
  closed so far and is repeatable, but no rule was found; not the way the
  stream is ended, the pause between streams, the build or anything the
  host sends ([11](11-controller-findings.md), item 18).
- **Fix**: none in the firmware. `drain` before every close and `resume`
  after every open, as for item 11: the two sequences that had failed ran
  24 streams each without a fault. Without them, start a new session when
  it happens; a camera that stalled without leaving the bus needs the
  session ended (`quit`, or `opalctl reset`).

## Recovery decision tree

```
no device at all          → replug, 30–60 s decay
f63c loop > 2 min         → turn the USB-C plug over (item 7); then power decay
f63d present, 5000 Mbit/s → normal; hybrid via RAM boot
f63d present, 480 Mbit/s  → do not boot; opalctl reset, then item 7 (item 8)
partner seen, no device   → another port; rebind the host controller (item 9)
lost 3 s after every boot → something holds the microphone open (item 10)
lost at a later start     → streams were closed without drain (items 11, 12)
no frames, camera present → the same; end the session and start another
f63b/0100 stranded        → EP0 00 F5 0DA1, or just RAM-boot again
session died, graph up    → device still streaming; re-connect host
build fatal (device)      → check struct versions; retry boot
```

## Related pages

- [03 – Boot chain & USB personalities](03-boot-and-usb.md)
- [05 – Host protocol](05-host-protocol.md)
- [07 – Hybrid mode](07-hybrid-mode.md)
