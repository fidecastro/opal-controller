# 03 — Boot chain & USB personalities

The camera presents **four distinct USB faces** during its life. Knowing
them is the key to operating the device from a host.

## The four states

| USB ID | bcdDevice | Name | Meaning |
|--------|-----------|------|---------|
| `03e7:f63c` | 0x0100 | Luxonis Bootloader | Bootloader waiting for instructions (RAM-boot, flash ops) |
| `03e7:f63d` | 0x0410 | Opal C1 | **Flash mode** — the shipped product: autonomous UVC+UAC camera. Host sees standard UVC/UAC; no data channels |
| `03e7:f63b` | 0x0100 | (generic depthai) | A depthai runtime **RAM-booted by the host** — full data channels. When the Opal firmware image itself is RAM-booted, bcdDevice reads `0x0410` and the product string is `Opal C1` |
| `03e7:2485` | — | ROM boot | Momentary ROM state during early bring-up |

The bcdDevice field of the flash-mode device **encodes the firmware
version** (`4.10` ⇒ read as 4.1x) — a reliable version probe without any
driver.

## Boot chain

1. Power-on → mask ROM → `MA2x` first-stage loader from flash.
2. Second stage → SBR validation → `__firmware` decompress → jump.
3. The runtime enumerates `f63d`, powers the sensor, starts the flash
   graph, and the UVC/UAC gadgets go live. Total time ≈ 4–6 s.

If no valid boot occurs, a **watchdog** re-enters the bootloader; a host
then has a window to RAM-boot a different image (any depthai-era host
tool performs this automatically: the "usb boot" path streams a `mvcmd`
over bulk endpoints while the bootloader state is up).

## Deliberate mode switch: flash → bootloader

A vendor control transfer on EP0 makes the running firmware hand control
back to the bootloader (the same path host tools use to re-flash; used
here only to enter RAM-boot):

```
bmRequestType = 0x00
bRequest      = 0xF5
wValue        = 0x0DA1
wIndex        = 0
```

The transfer returning `ENODEV` is the *success* case — the device is
obeying by disconnecting. Within a second `f63c` appears; a RAM boot can
then be streamed. This is fully reversible and touches no flash.

## RAM-booting the Opal firmware

The flash `__firmware` payload, once zlib-decompressed, is a standard
MVCMD image. Any depthai host of the right era boots it:

```
device = dai.Device(version, info, pathToCmd="firmware.mvcmd")
```

The device then enumerates as `f63b` **bcdDevice 0x0410, product
"Opal C1"** — the shipped firmware's entire feature set (its ISP tuning,
its UVC/UAC gadgets, its PDAF engine) now running from RAM with the host
data channels additionally available. See [07](07-hybrid-mode.md).

## Watchdog behaviour

The runtime services a hardware watchdog (`ENABLE WATCHDOG` in the boot
log; keep-alive countdown). If the firmware dies or the boot fails, the
device cycles: bootloader appears ~20 s, disappears, repeats. See
[08 – Failure modes](08-failure-modes.md) for the recovery playbook.

## Related pages

- [02 – Flash layout](02-flash-layout.md)
- [07 – Hybrid mode](07-hybrid-mode.md)
- [08 – Failure modes & recovery](08-failure-modes.md)
