#!/usr/bin/env python3
"""Makes boot.img and recovery.img for the phone out of the kernel, the start-up systems and the phone's own backup.

usage: make-images.py boot|recovery [KERNEL DTB]     (default: what kernel/build.sh and boot/pack.sh left in out/)

The bootloader only starts an image that is followed by the phone's own signature block, so backup/ must hold boot.img,
recovery.img and dtbo.img of this very phone (tools/backup.sh). The block's checksum is replaced by the one of the new contents.
The signature itself cannot match then, which an unlocked phone accepts. Needs mkbootimg, dtc and fdtoverlay.
"""
import hashlib, pathlib, re, struct, subprocess, sys
W = pathlib.Path(__file__).resolve().parent.parent
OUT, OWN = W / "out", W / "backup"
SIZE, TABLE = 32 << 20, bytes.fromhex("d7b7ab1e")
run = lambda *a: subprocess.run([str(x) for x in a], check=True, capture_output=True).stdout
num = lambda b, at, n=8: int.from_bytes(b[at:at + n], "big")


def table(dtb):
    """A device-tree table with one entry, as this bootloader expects it instead of a plain description."""
    return struct.pack(">8I", int(TABLE.hex(), 16), 64 + len(dtb), 32, 32, 1, 32, 2048, 0) + struct.pack(">8I", len(dtb), 64, 0, 0, 0, 0, 0, 0) + dtb


def for_boot(base):
    """In a normal start the bootloader merges the phone's own overlay (dtbo partition, left as it is) into the description and
    gives up if a part the overlay names is missing. Every such part gets an empty placeholder below /android, which Linux does
    not look at. Only the pin settings and the sensor processor stay in place, because the bootloader reads them there."""
    data = (OWN / "dtbo.img").read_bytes()
    overlay = OUT / "own-overlay.dtb"
    overlay.write_bytes(data[64:64 + num(data, 32, 4)])
    names = run("fdtget", "-p", overlay, "/__fixups__").decode().split()
    text = run("dtc", "-q", "-I", "dtb", "-O", "dts", base).decode()
    top = max(int(x, 16) for x in re.findall(r"phandle = <(0x[0-9a-f]+)>", text)) + 1
    real = {"gpio": "/gpio@10005000", "scp": "/scp@10500000"}
    nodes = {n: real.get(n, "/android/" + n.replace("_", "-")) for n in names}
    handle = {n: top + i for i, n in enumerate(names)}
    text += "\n/ {\n\tandroid {\n" + "".join(f"\t\t{nodes[n].rsplit('/')[-1]} {{ phandle = <{handle[n]:#x}>; }};\n" for n in names if n not in real) + "\t};\n"
    extra = {"scp": ' compatible = "mediatek,scp";'}
    text += "".join(f"\t{nodes[n][1:]} {{ phandle = <{handle[n]:#x}>;{extra.get(n, '')} }};\n" for n in real if n in names)
    text += "\t__symbols__ {\n" + "".join(f'\t\t{n} = "{nodes[n]}";\n' for n in names) + "\t};\n};\n"
    (OUT / "boot.dts").write_text(text)
    run("dtc", "-q", "-I", "dts", "-O", "dtb", "-o", OUT / "boot.dtb", OUT / "boot.dts")
    run("fdtoverlay", "-i", OUT / "boot.dtb", "-o", OUT / "boot-merged.dtb", overlay)       # what the bootloader will do
    return (OUT / "boot.dtb").read_bytes()


def signed(image, phone, part):
    foot = bytearray(phone[-64:])
    offset, size = num(foot, 20), num(foot, 28)
    assert len(phone) == SIZE and foot[:4] == b"AVBf" and phone[offset:offset + 4] == b"AVB0", f"backup/{part}.img has no signature block"
    block = bytearray(phone[offset:offset + size])
    at = 256 + num(block, 12) + num(block, 96)
    while num(block, at) != 2:                        # look for the checksum entry
        at += 16 + num(block, at + 8)
        assert at < size
    name, salt, digest = (num(block, at + n, 4) for n in (56, 60, 64))
    start = at + 132
    place = start + name + salt
    assert block[start:start + name] == part.encode() and digest == 32
    block[at + 16:at + 24] = len(image).to_bytes(8, "big")
    block[place:place + 32] = hashlib.sha256(bytes(block[start + name:place]) + image).digest()
    new = max(offset, (len(image) + 4095) // 4096 * 4096) if part == "recovery" else (len(image) + 4095) // 4096 * 4096
    foot[12:20], foot[20:28] = len(image).to_bytes(8, "big"), new.to_bytes(8, "big")
    assert new + size <= SIZE - 64, "too big for the partition"
    return image + bytes(new - len(image)) + bytes(block) + bytes(SIZE - 64 - new - size) + bytes(foot)


part = sys.argv[1] if len(sys.argv) > 1 else ""
if part not in ("boot", "recovery"):
    raise SystemExit(__doc__)
kernel, base = map(pathlib.Path, sys.argv[2:4]) if len(sys.argv) > 3 else (OUT / "Image.gz", OUT / "mt6771-umidigi-a9-pro-usb.dtb")
more = []
if part == "boot":
    dtb = for_boot(base)
else:
    dtb = base.read_bytes()
    run("dtc", "-q", "-I", "dts", "-O", "dtb", "-o", OUT / "overlay.dtb", W / "boot/recovery-overlay.dts")
    (OUT / "recovery_dtbo.img").write_bytes(table((OUT / "overlay.dtb").read_bytes()))
    more = ["--recovery_dtbo", OUT / "recovery_dtbo.img"]
(OUT / "dtb.img").write_bytes(table(dtb))
run("mkbootimg", "--header_version", "2", "--kernel", kernel, "--ramdisk", OUT / f"initramfs-{part}.cpio.gz", "--dtb", OUT / "dtb.img", *more,
    "--base", "0x40078000", "--kernel_offset", "0x8000", "--ramdisk_offset", "0x14f88000", "--second_offset", "0xbff88000",
    "--tags_offset", "0x13f88000", "--dtb_offset", "0x13f88000", "--pagesize", "2048", "--os_version", "11.0.0", "--os_patch_level", "2021-03",
    "--cmdline", "bootopt=64S3,32N2,64N2 buildvariant=user", "-o", OUT / f"{part}-plain.img")
full = signed((OUT / f"{part}-plain.img").read_bytes(), (OWN / f"{part}.img").read_bytes(), part)
(OUT / f"{part}.img").write_bytes(full)
print(f"out/{part}.img", hashlib.sha256(full).hexdigest())
