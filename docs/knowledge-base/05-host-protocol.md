# 05 — Host protocol & versioning

How a host talks to the runtime, and — the single most important
operational fact — **which host library version matches this firmware**.

## Transport

All host↔device communication rides XLink over the vendor-interface bulk
pair. On top of it:

- **nanorpc** request/response for control (`__rpc_main` stream),
  messages packed with a MessagePack-profile of nlohmann::json.
- **Named streams** for data (`__log`, per-output streams such as
  `preview`), frame/message payloads length-prefixed.

Control RPCs observed on the wire (all verified live):
`getMxId, getUsbSpeed, getConnectedCameras, getChipTemperature,
isPipelineRunning, getXLinkChunkSize, setXLinkChunkSize, setLogLevel,
setPipelineSchema, setAssets, memAlloc, readFromXLink, setAssetStorage,
printAssets, buildPipeline, startPipeline`.

## The graph schema

`setPipelineSchema` carries the whole graph as JSON→msgpack: `nodes`
(map id → name, io table, **properties blob**), `connections`, and
`globalProperties`. The per-node `properties` field is **not** JSON — it
is a `nop`-encoded binary struct, format in [06](06-serialization.md).

Global properties present in this firmware's schema (verified against
the device's own serialized graph):

```
leonCssFrequencyHz, leonMssFrequencyHz, pipelineName, pipelineVersion,
cameraTuningBlobSize, cameraTuningBlobUri, calibData, xlinkChunkSize,
imageManipAdjustCmxSize
```

## Version matching — the one fact that matters

The firmware's schema structs follow **depthai-shared at commit
`d4200a6`** ("Revert "Revert "Merge 'origin/develop' into
custom_uvc_uac_scripting""", Opal-Camera fork of depthai-shared,
2023-01/02 era) — *not* any tagged release, and *not* v2.21.0.

How this was pinned down (each step independently verifiable):

1. `sippBufferSize`/`sippDmaBufferSize` — absent from the firmware
   binary ⇒ predates v2.21.0 (fields added 2023-03-20, first released
   v2.21.0).
2. `imageManipAdjustCmxSize` — present ⇒ the tree is between its
   addition (2022-09) and its revert (2023-02-01).
3. v2.20.2-built hosts fail schema upload (`map::at` from the device) ⇒
   the firmware has the field that release lacks.
4. The **device's own pipeline blob** is the referee: its Camera node's
   properties block encodes a 29-member `RawCameraControl`, matching
   `d4200a6` exactly (later revisions have 31 members, earlier 27).

### Consequences for host builds

| Host | Result |
|------|--------|
| depthai-core 2.15.1 **+ depthai-shared @ `d4200a6`** | ✅ full function — connect, schema, build, run, data, control |
| 2.13 … 2.19 with stock (luxonis) shared | connect OK; `startPipeline` ⇒ device-side `map::at` |
| 2.21.2 | fails earlier (RPC function-not-found) |
| 2.33+ | device not found post-enumeration |

The schema-era mismatch is invisible until the graph build: the device
parses the properties blobs positionally, so a host compiled against a
near-miss struct set produces structurally valid but wrongly-shaped
blobs. The failure signature is a remote `std::map::at` /
`Invalid Member Count` — see [06](06-serialization.md) for the decoder
that resolves these.

## Build & asset transfer

`buildPipeline` is preceded by `setAssets` + `memAlloc` +
`readFromXLink` + `setAssetStorage` (asset storage streamed out-of-band
on `__stream_asset_storage`). A graph that references `asset:` names
must have them in this storage — including `cameraTuning` when running
without the flash assets (the RAM-booted runtime does not load the flash
asset area; the host supplies the tuning blob).

## Related pages

- [04 – Runtime architecture](04-runtime-architecture.md)
- [06 – Serialization format](06-serialization.md)
- [07 – Hybrid mode](07-hybrid-mode.md)
