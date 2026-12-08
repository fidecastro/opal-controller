# 10 — Toolchain & references

Exact versions and provenance for everything the study relied on, so the
results are reproducible.

## Host software matrix

| Component | Version | Role |
|-----------|---------|------|
| depthai-core | **2.15.1** (tag `b6e5f3b` era) | host library base — RPC shape matches the firmware era |
| depthai-shared (host side) | **commit `d4200a6`** of `Opal-Camera/depthai-shared` | the schema/struct set the firmware speaks — see [05](05-host-protocol.md) |
| CMake | 3.31.x (the bundled-Hunter flow misbehaves on 4.x) | build |
| Python bindings (optional) | depthai 2.15.1 wheel, cp310 | quick probes; `dai.Device(version, info, pathToCmd=…)` |

Known-good host behaviour by version (stock shared headers):

| Host | Connect | buildPipeline | Notes |
|------|---------|---------------|-------|
| 2.13–2.19 | ✅ | `map::at` from device | struct skew; fix via shared swap |
| 2.21.2 | ✅ | RPC function-not-found | protocol drift |
| 2.33+ | ✅ | — device lost post-enumeration | |

## Public repositories referenced

- `luxonis/depthai-core` — host library, tag 2.15.1
- `Opal-Camera/depthai-shared` — the vendor's shared-structs fork;
  commit `d4200a6` is the firmware-matching point
- `luxonis/XLink` — transport semantics (stream naming, boot protocol)

## On-device identifiers (quick reference)

| Probe | Value |
|-------|-------|
| USB flash mode | `03e7:f63d`, bcdDevice `0x0410` (= fw 4.1x) |
| USB RAM-booted Opal fw | `03e7:f63b`, bcdDevice `0x0410`, product `Opal C1` |
| Bootloader | `03e7:f63c` |
| Mode-switch EP0 verb | `00 F5 wValue=0x0DA1` |
| RPC stream | `__rpc_main`; asset stream `__stream_asset_storage` |
| XLink chunk | 1024 verified working (`setXLinkChunkSize`) |

## Methodology notes (transferable)

- **Device-authored bytes outrank documentation.** The flash graph, the
  device console echoes, and the string tables of the shipped libraries
  pin down structures exactly; use them as the decoder's ground truth.
- **Absence is evidence.** A property key missing from the firmware
  binary dates the tree more reliably than changelogs.
- **Envelope-count errors are version skew.** `Invalid Member Count`
  always means host/device struct drift; count members, diff, done.
- **Async boundaries need settle time.** Every cross-CPU operation
  (build, start) is dispatched, not completed; ack ≠ done.

## Reproducibility

`deps/build.sh` in this repository fetches the pinned sources, applies the
patches and builds the host library, so that the work reproduces from a
clean checkout; [GETTING-THE-FIRMWARE.md](../GETTING-THE-FIRMWARE.md) covers
the part that needs a camera.
