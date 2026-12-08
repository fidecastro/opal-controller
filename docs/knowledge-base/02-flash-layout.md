# 02 — Flash layout

16 MiB Spansion NOR flash (S25FL128S-class), JEDEC ID `01 20 18`, quad mode.
All observations below are from reading the device over its bootloader's
USB interface; nothing was written. `tools/backup_flash.py` makes the same
read, and `opalctl extract` parses the package described here.

## Map

| Offset | Size | Contents |
|--------|------|----------|
| `0x000000` | — | Bootloader "MA2x" images (two stages; primary + recovery/second-stage) |
| `0x0FC000` | — | Bootloader configuration block (USB IDs used in bootloader state, flags) |
| `0x100000` | — | **SBR package** — the firmware container (each section checksummed, not signed), see below |

## The SBR package ("BR")

At `0x100000` there is a 2-byte magic `BR`, followed by a table of
30-byte entries until a non-printable name field:

```
offset  size  field
+0      16    section name, NUL-padded ASCII
+16      4    size (u32 LE, bytes)
+20      4    offset relative to 0x100000 (u32 LE)
+24      4    checksum (u32 LE)
+28      2    type (u16 LE)
```

Checksum is **djb2**: `h = 5381; for b: h = h*33 + b (mod 2^32)`.

Sections present on the shipped image:

| Section | Bytes (dec) | Notes |
|---------|-------------|-------|
| `__firmware` | 9,964,516 | zlib stream (`78 xx`); decompresses to the ~25 MB `firmware.mvcmd` RAM image |
| `pipeline` | 1,519 | The default node graph, `nop`-encoded `PipelineSchema` (see [06](06-serialization.md)) |
| `assets` | 92 | Asset index: name → (offset, size, alignment) into `asset_storage` |
| `asset_storage` | 1,541,406 | Blob area backing the index |

All four checksums verify on the shipped image.

## Asset index contents

| Key | Bytes | Contents |
|-----|-------|----------|
| `/pipeline/camTuning` | 195,916 | ISP tuning for the IMX582-class sensor (binary tuning blob) |
| `/node/5/__blob` | 1,344,256 | Neural-network blob (person/scene detection model used by the shipped graph) |
| `/node/3/__script` | 1,182 | On-device Python source, see below |

## Video format selection

In firmware 4.10, the host selects a UVC frame index. The Script node
polls that index every 100 ms and sends an NV12 configuration to ImageManip
when the index changes. The output keeps the source aspect ratio.

| UVC frame index | USB 3 output | USB 2 output |
|-----------------|--------------|--------------|
| 1 | 3840 × 2160 | 1280 × 720 |
| 2 | 2560 × 1440 | — |
| 3 | 1920 × 1080 | — |
| 4 | 1280 × 720 | — |

A dash means the firmware specifies no resize for that index on USB 2.
When the index changes to a value with no size assigned, the node sends the
current configuration again. The controller uses the USB 3 column for its
RAM-booted sessions.

## The default graph (topology)

Decoded from the `pipeline` blob — 8 nodes, 9 connections:

```
ColorCamera(0)  preview ──> DetectionNetwork(5).in
ColorCamera(0)  preview ──> PDAF(4).inImg
ColorCamera(0)  raw     ──> PDAF(4).inPDAF
DetectionNetwork(5).out ──> PDAF(4).inFD
PDAF(4)  outCamCtrl ──> ColorCamera(0).inputControl     (focus loop)
ColorCamera(0)  isp    ──> ImageManip(2).inputImage
Script(3)  out        ──> ImageManip(2).inputConfig     (resize table)
ImageManip(2)  out    ──> UVC(1).in                     (USB video)
AudioMic(7)  out      ──> UAC(6).input                  (USB audio)
```

Camera configuration encoded in the graph: 4K (sensor mode index 2),
30 fps, 300×300 preview, video/still outputs disabled, AF off with a
manual lens position of 130 as the PDAF Kalman seed.

## Related pages

- [01 – Platform overview](01-overview.md)
- [06 – Serialization format](06-serialization.md)
- [09 – Node & struct reference](09-node-reference.md)
