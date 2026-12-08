# 04 — Runtime architecture

What is inside `firmware.mvcmd`, and how the runtime builds and serves a
node graph.

## Layers

```
┌─────────────────────────────────────────────────────────┐
│ USB gadget stack (MCCI UDC framework)                   │
│   UVC video (bulk mode) · UAC audio · vendor control    │
├─────────────────────────────────────────────────────────┤
│ XLink transport + RPC dispatcher (`__rpc_main`)         │
├─────────────────────────────────────────────────────────┤
│ IPC pipeline builder (`lpb` — "Leon Pipeline Builder")  │
│   instantiates node graphs from a PipelineSchema        │
├─────────────────────────────────────────────────────────┤
│ Node library (lpb:: / Plg* modules)                     │
│   Camera, ImageManip, Script(CPython), UVC, UAC,        │
│   AudioMic, DetectionNetwork, PDAF, VideoEncoder, ...   │
├─────────────────────────────────────────────────────────┤
│ Kernel: RTOS, SIPP image pipes, ISP, MIPI, GPIO         │
└─────────────────────────────────────────────────────────┘
```

## The pipeline builder

The runtime does not hard-code its graph. It receives a
`PipelineSchema` (nodes, connections, per-node serialized properties,
global parameters) over the RPC channel and instantiates it:

- `PipelineBuilder | cameraTuningBlobUri: asset:camTuning` — the builder
  resolves `asset:` references against the asset storage.
- Cross-CPU connections are transparently bridged
  (`pipelineOutputToRmtBridge`; bridge setup is asserted to leave both
  endpoints on matching processors).
- Node construction is *asynchronous*: the RPC returns once the build is
  kicked off on the target CPU. Host-side code must allow settling time
  before the next phase — see [07](07-hybrid-mode.md), rule 2.

## The node library

Node modules are prefixed `Plg` (plugin) internally; user-visible names
match the depthai node names. Present in the shipped image:

`Camera/ColorCamera/MonoCamera, ImageManip, Script, UVC, UAC, AudioMic,
AudioInConfig, VideoEncoder, DetectionNetwork/NeuralNetwork,
PDAF, SystemLogger, FeatureTracker, StereoDepth, ObjectTracker,
EdgeDetector, AprilTag, SPIIn/Out, IMU, and more.`

Notes on the interesting ones:

- **Script** embeds a full CPython interpreter (bytecode compiler
  strings, `import` machinery, `time`, `io`). The shipped graph uses it
  as a resolution state machine; see [02](02-flash-layout.md).
- **UVC** carries GPIO tables in its properties (init / stream-on /
  stream-off). The shipped values drive sensor power GPIOs 34, 37, 58 —
  the camera-expander rails. A graph that omits these still works, but
  the shipped sequence is the power-safe one.
- **PDAF** is the autofocus engine: lens positions are filtered by a
  Kalman filter whose parameters live in the node properties (seed 128,
  measurement/estimation variance 1.0, process noise 0.05, confidence
  gate 4.0, refocus bounds 110..206). It consumes preview + raw PDAF
  windows + an optional detection input, and emits CameraControl messages
  that drive the lens.
- **UVC video is bulk-mode**, not isochronous. Endpoints: control pair on
  the vendor interface (this is also the XLink data path), video streaming
  bulk IN, and an isochronous audio IN for UAC.

## The dual role of the vendor interface

The vendor interface's bulk pair (0x01 OUT / 0x81 IN) carries the XLink
protocol. In **flash mode** the firmware does not service it — the
device is a pure UVC/UAC peripheral. In **RAM-booted** mode the
dispatcher is live, and — critically — **both coexist**: the UVC/UAC
gadgets keep streaming while the data channels serve the host. That
coexistence is the foundation of hybrid mode ([07](07-hybrid-mode.md)).

## Resource management

On build, the runtime reports its memory plan
(`Calculating resources`, CMX slice enumeration, preproc encoder pools).
Node graphs that overcommit fail during build — visible as a device-side
fatal — which is one source of the flaky builds described in
[08](08-failure-modes.md).

## Related pages

- [05 – Host protocol](05-host-protocol.md)
- [07 – Hybrid mode](07-hybrid-mode.md)
- [09 – Node & struct reference](09-node-reference.md)
