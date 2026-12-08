# 09 — Node & struct reference

Property-block layouts for every node needed to rebuild the shipped
graph from a host. Member counts/orders are decoded from the device's
own serialized blobs (see [06](06-serialization.md) for the grammar) and
validated by successful on-device builds.

Types: `u8/u16/u32/i32/f32/bool/str`, `vec<T>`, `map<K,V>`.

## ColorCameraProperties — 24 members

```
initialControl        RawCameraControl (below, 29 members)
boardSocket           i32    (0 = RGB)
cameraName            str    (empty)
imageOrientation      i32
colorOrder            i32    (0 = BGR, 1 = RGB)
interleaved           bool
fp16                  bool
previewHeight         u32
previewWidth          u32
videoWidth            i32    (-1 = disabled)
videoHeight           i32
stillWidth            i32
stillHeight           i32
resolution            i32    enum: 0=1080p 1=1200p 2=4K 3=5MP 4=12MP 5=13MP 6=720p 7=800p
fps                   f32
sensorCropX           f32
sensorCropY           f32
previewKeepAspectRatio bool
rawStreamMetadataOnly bool
rawPdafWindows8x6     bool
pdOffX, pdOffY, pdWinW, pdWinH  u16 ×4
ispScale              struct(horizNum,horizDen,vertNum,vertDen i32×4)
```

Shipped-graph values: resolution **2 (4K)**, fps **30**, preview
**300×300**, video/still −1, colorOrder 0, boardSocket 0, all else 0.

### RawCameraControl (the `initialControl` member) — 29 members

```
u32  cmdMask
enum autoFocusMode
u8   lensPosition
u8   lensPosAutoInfinity, lensPosAutoMacro
u8   lensPosLimitMin, lensPosLimitMax
struct expManual  (u32 exposureTimeUs, u32 sensitivityIso, u32 frameDurationUs)
struct aeRegion   (i32 x,y,w,h; u32 priority)
struct afRegion   (same shape)
enum awbMode, sceneMode, antiBandingMode
bool aeLockMode, awbLockMode
enum captureIntent, controlMode, effectMode, frameSyncMode
i8  expCompensation
i8  brightness, contrast, saturation
u8  sharpness, lumaDenoise, chromaDenoise
u16 wbColorTemp
u8  lowPowerNumFramesBurst, lowPowerNumFramesDiscard
```

Shipped: all zero except `lensPosition` seed **130**.

> Distinguishing mark for the firmware generation: this struct has
> **29** members and **no** strobe fields. 27 = earlier, 31 (with
> `strobeConfig`,`strobeTimings`) = later than this firmware.

## PDAFProperties — 10 members

```
u32  numFramesToSkip        shipped: 3
u8   refocusBoundsMin              110
u8   refocusBoundsMax              206
u8   refocusResetValue             136
f32  pdafFilterThreshold           4.0
u8   defaultFocusValue             130
f32  kalmanInitValue               128.0
f32  kalmanMeasurementError        1.0
f32  kalmanEstimationError         1.0
f32  kalmanProcessNoise            0.05
```

iOS: `inImg`,`inPDAF` (frames), `inFD` (detections), out `outCamCtrl`
(CameraControl), `out`.

## UVCProperties — 3 members (all `map<int,int>`)

| Member | Shipped |
|--------|---------|
| `gpioInit` | `{34:0, 37:0, 58:0}` |
| `gpioStreamOn` | `{34:1, 37:1, 58:1}` |
| `gpioStreamOff` | `{34:0, 37:0, 58:0}` |

These are the camera expander power/enable rails; stream-on raises them.

## DetectionNetworkProperties (this generation) — 13 members, FLAT

Unlike upstream releases of the era (nested parser struct), this
firmware flattens detection properties:

```
u32  (field-1; value 1 in the shipped graph)
u32  blobSize                1344256
str  blobUri                 "asset:__blob"
u32  numFrames               2
u32  numThreads              1
u32  numNCEPerThread         1
f32  (0.5)
u32  (0)
u8   (0)
vec<str>  classes            empty
map       anchors/masks     empty
f32  (0.0)
u8   (8)
```

The semantic names of the unnamed fields above are not needed to
reproduce the blob — the shipped values are.

## XLinkOut / XLinkIn / IO table

`XLinkOutProperties = { f32 maxFpsLimit = −1; str streamName; bool
metadataOnly }` — note the leading float; hosts of the era that omit it
produce blobs the firmware mis-sizes.

IO declarations in the shipped graph (type: 0=MSender 1=SSender
2=MReceiver 3=SReceiver):

| Node.io | type | blocking | queue |
|---------|------|----------|-------|
| ColorCamera.preview/raw/isp/still/inputConfig | 3/0 | 0 | 8 |
| ColorCamera.inputControl | 3 | **1** | 8 |
| UVC.in | 3 | **1** | 8 |
| ImageManip.out / inputImage | 0 / 3 | 0 | 8 |
| ImageManip.inputConfig | 3 | **1** | 8 |
| Script.io.out | 0 | 0 | 8 |
| PDAF.* | see above | inImg bl=1 | 8 |
| AudioMic.out/outBack | 0 | 0 | 8 |
| AudioMic.inputConfig, UAC.input/inputConfig | 3 | 0 | 4 |

## GlobalProperties — 9 members

```
f32 leonCssFrequencyHz   700000000
f32 leonMssFrequencyHz   700000000
str pipelineName         (empty)
str pipelineVersion      (empty)
u32 cameraTuningBlobSize 195916
str cameraTuningBlobUri  "asset:camTuning
blob" calibData          (optional, empty)
i32 xlinkChunkSize       −1
i32 imageManipAdjustCmxSize 0
```

## Asset layout (as shipped)

| Key | Bytes |
|-----|-------|
| `/pipeline/camTuning` | 195,916 |
| `/node/5/__blob` | 1,344,256 |
| `/node/3/__script` | 1,182 (see [video format selection](02-flash-layout.md#video-format-selection)) |

## Related pages

- [06 – Serialization format](06-serialization.md)
- [07 – Hybrid mode](07-hybrid-mode.md)
