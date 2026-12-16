"""Write the TriOS measured-boot manifest into the disk image (LBA 1000).

    python tools/manifest.py <trios.img> <stage2.bin> <kernel.bin> <__data_start hex>

The kernel (kernel/security/integrity.cpp) hashes its loaded code + read-only data and the boot
sectors at startup and compares them with these values. Layout must match struct Manifest.
"""
import hashlib
import struct
import sys

MANIFEST_LBA = 1000
KERNEL_BASE = 0x100000


def main(image, stage2, kernel, data_start):
    with open(stage2, "rb") as f:
        boot_sectors = 1 + (len(f.read()) + 511) // 512
    with open(kernel, "rb") as f:
        kbin = f.read()
    ro_len = int(data_start, 16) - KERNEL_BASE
    assert 0 < ro_len <= len(kbin), f"bad __data_start {data_start}"
    with open(image, "r+b") as f:
        boot = f.read(boot_sectors * 512)
        assert MANIFEST_LBA * 512 >= boot_sectors * 512 + len(kbin), "kernel overlaps the manifest sector"
        record = struct.pack("<4sIII32s32s", b"TRMF", 1, boot_sectors, ro_len,
                             hashlib.sha256(boot).digest(), hashlib.sha256(kbin[:ro_len]).digest())
        f.seek(MANIFEST_LBA * 512)
        f.write(record.ljust(512, b"\0"))
    print(f"manifest: boot {boot_sectors} sectors, kernel ro {ro_len} bytes")


if __name__ == "__main__":
    main(*sys.argv[1:5])
