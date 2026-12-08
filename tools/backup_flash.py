#!/usr/bin/env python3
"""Copy an Opal C1's flash to a file. Read-only: nothing is written to the camera.

    uv run --with 'depthai<3' python tools/backup_flash.py [OUTPUT_FILE]

The file it writes is what `opalctl extract` reads. See
docs/GETTING-THE-FIRMWARE.md before running it.

How it works. The bootloader stored on the camera is too old to read the
flash it lives on. Luxonis's host library carries a newer bootloader, which
this script loads into the camera's RAM through the old one and asks for the
flash contents. That newer bootloader is gone at the next power cycle; the
one on the flash is untouched. The approach was first published by the
opal-c1-revive project (github.com/mathieuletyrant/opal-c1-revive).

The script uses only calls that read: no flash, config or bootloader write
appears in it, and the library is told not to allow a bootloader flash.
"""

import hashlib
import sys
import time
from pathlib import Path

try:
    import depthai as dai
except ImportError:
    sys.exit("the depthai library (version 2) is needed: run this with\n"
             "  uv run --with 'depthai<3' python tools/backup_flash.py")

# The oldest bootloader that can read flash back to the host.
READS_FLASH_FROM = (0, 0, 19)


def find_camera(seconds: float = 20.0):
    """The one Myriad X device on the bus, in whatever state it is in."""
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        found = [d for d in dai.Device.getAllAvailableDevices()
                 if d.platform == dai.XLinkPlatform.X_LINK_MYRIAD_X]
        if len(found) > 1:
            sys.exit("more than one Myriad X device is connected; unplug the others")
        if found:
            return found[0]
        time.sleep(0.5)
    sys.exit("no camera found. Is it plugged in, and may this user open it? "
             "(see the udev rule in docs/GETTING-THE-FIRMWARE.md)")


def version_of(bootloader) -> tuple:
    return tuple(int(part) for part in str(bootloader.getVersion()).split(".")[:3])


def main() -> None:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("opal-c1-flash.bin")
    if out.exists():
        sys.exit(f"{out} already exists; move it away or name another file")

    info = find_camera()
    with dai.DeviceBootloader(info, allowFlashingBootloader=False) as bootloader:
        stored = version_of(bootloader)
        print("bootloader on the camera:", ".".join(map(str, stored)))
        if stored < READS_FLASH_FROM:
            print("too old to read flash; loading a newer one into RAM (nothing is written)")
            newer = dai.DeviceBootloader.getEmbeddedBootloaderBinary(dai.DeviceBootloader.Type.USB)
            bootloader.bootMemory(newer)
    time.sleep(2)

    info = find_camera()
    with dai.DeviceBootloader(info, allowFlashingBootloader=False) as bootloader:
        print("bootloader now running:", bootloader.getVersion())
        memory = bootloader.getMemoryInfo(dai.DeviceBootloader.Memory.FLASH)
        if not memory.available or memory.size <= 0:
            sys.exit("the bootloader reports no flash to read")
        print(f"flash: {memory.size} bytes ({memory.info})")

        def progress(fraction: float) -> None:
            print(f"\rreading {fraction * 100:3.0f}%", end="", flush=True)

        ok, error, data = bootloader.readCustom(
            dai.DeviceBootloader.Memory.FLASH, 0, memory.size, progress)
        print()
        if not ok:
            sys.exit(f"the read failed: {error}")

    blob = bytes(data)
    if len(blob) != memory.size:
        sys.exit(f"read {len(blob)} bytes, expected {memory.size}; nothing written")
    out.write_bytes(blob)
    print(f"wrote {out}  {len(blob)} bytes")
    print("sha256", hashlib.sha256(blob).hexdigest())
    print("The camera returns to its own firmware by itself in about 15 seconds.")
    print("If `opalctl status` does not show it within a minute, unplug it and plug it back in.")
    print("Ignore the library's advice above to upgrade the bootloader: that would write to the flash.")
    print("Keep this file safe and private: it is the only copy of your camera's firmware.")


if __name__ == "__main__":
    main()
