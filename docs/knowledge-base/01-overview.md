# 01 — Platform overview

The Opal C1 is a USB webcam built on Luxonis's depthai platform: an Intel
Movidius Myriad X vision processor (the SoC of the Luxonis OAK cameras)
running Luxonis's depthai firmware stack, extended with Opal-specific
nodes for USB video, USB audio and autofocus.

## Compute blocks

| Block | Role |
|-------|------|
| LeonOS (Leon RTOS, "CSS") | Main application CPU: camera control, ISP, USB gadget, XLink RPC server |
| LeonMSS (second Leon) | Image-processing offload: MIPI receiver, PDAF focus engine, preprocessing |
| (DMA/SIPP fabric) | Hardware image pipes between blocks, ISP accelerators |

Both Leons run at 700 MHz in the shipped configuration (measured from the
pipeline's global properties block: `leonCssFrequencyHz = 700000000`,
`leonMssFrequencyHz = 700000000`).

## Sensor

- Sony IMX582-class sensor (module marked `A12N02A`; enumerated by the
  on-device driver through its IMX378-compatible path).
- Phase-detection autofocus (PDAF) data is read from the sensor and
  processed on LeonMSS by a dedicated `PDAF` node with a Kalman filter.
- The calibration blob for this exact module ships in flash
  (`/pipeline/camTuning`, 195,916 bytes; see [02](02-flash-layout.md)).

## What "the firmware" consists of

1. A **bootloader** (two stages) in the first flash sectors.
2. A **checksummed firmware package** ("SBR") whose `__firmware` section is a
   zlib-compressed MVCMD image — a full depthai-style runtime containing:
   - the complete on-device node library (camera, ISP, ImageManip, UVC
     gadget, UAC audio, script host with a full CPython interpreter,
     neural-network execution, PDAF),
   an **IPC pipeline builder** that instantiates node graphs,
   - the XLink host-protocol dispatcher,
   - the USB composite gadget stack (MCCI UDC framework: UVC video,
     UAC audio, vendor control interface).
3. A default **node graph** (the "flash pipeline") and its **assets**
   (camera tuning, a neural blob, an on-device Python script), stored as
   first-class sections of the same package.

The shipped product runs item 2+3 autonomously from flash. The same
runtime can alternatively be **booted into RAM by the host** — that is the
mechanism the hybrid mode in [07](07-hybrid-mode.md) builds on.

## Related pages

- [02 – Flash layout](02-flash-layout.md)
- [03 – Boot chain & USB personalities](03-boot-and-usb.md)
