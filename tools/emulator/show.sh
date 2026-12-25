#!/bin/bash
# Starts a card image on the computer: the phone's screen on the left, its start-up text on the right. The image is not changed; close the window to end it.
# usage: tools/emulator/show.sh [IMAGE] [RAMDISK]     Needs docker, dtc and PyQt6, and out/ from kernel/build.sh and boot/pack.sh.
# There is no graphics chip here, so it stays at the start animation, and the drivers for the phone's own chips complain.
set -e; W=$(cd "$(dirname "$0")/../.." && pwd); I=$(realpath "${1:-$W/out/card.img}"); R=$(realpath "${2:-$W/out/initramfs-boot.cpio.gz}"); T=/dev/shm/a9-emulator; L=$W/out/emulator; docker image inspect a9-boot >/dev/null 2>&1 || docker build -t a9-boot -f "$W/tools/Dockerfile.boot" "$W/tools"; mkdir -p "$T" "$L"; rm -f "$T"/* "$L"/{log,over.img}
u="--user $(id -u):$(id -g)"; q="qemu-system-aarch64 -M virt,gic-version=3,memory-backend=ram -cpu cortex-a72 -smp 8 -m 3G -object memory-backend-file,id=ram,size=3G,mem-path=/ram/ram,share=on -nic none -nographic -no-reboot"
docker run --rm $u -v "$T:/ram" -v "$L:/t" a9-boot sh -c "${q/gic-version=3/gic-version=3,dumpdtb=/t/virt.dtb} >/dev/null 2>&1"
dtc -q -I dtb -O dts "$L/virt.dtb" | python3 -c '
import re, sys                  # a plain screen in memory, as the bootloader leaves it on the phone
s = sys.stdin.read(); at = "0x00 0x50000000 0x00 0xa00000"
s = re.sub(r"(chosen \{.*?)(\n\t\};)", lambda m: m[1] + "\n#address-cells = <2>; #size-cells = <2>; ranges; framebuffer@50000000 { compatible = \"simple-framebuffer\"; reg = <" + at + ">; width = <1080>; height = <2340>; stride = <4320>; format = \"a8r8g8b8\"; };" + m[2], s, count=1, flags=re.S)
i = s.rindex("};"); print(s[:i] + "reserved-memory { #address-cells = <2>; #size-cells = <2>; ranges; screen@50000000 { reg = <" + at + ">; no-map; }; };\n" + s[i:])' | dtc -q -I dts -O dtb -o "$L/screen.dtb"
cp --reflink=auto --sparse=always "$I" "$L/over.img"; [ "$(stat -c%s "$L/over.img")" -gt 2000000000 ] && truncate -s 24G "$L/over.img" || true       # as on a larger card
trap 'docker kill a9-emulator >/dev/null 2>&1; rm -rf "$T" "$L/over.img"' EXIT
docker run --rm --name a9-emulator $u -v "$T:/ram" -v "$W/out:/o:ro" -v "$R:/ramdisk:ro" -v "$L:/t" a9-boot $q -dtb /t/screen.dtb -kernel /o/Image.gz -initrd /ramdisk -append "console=tty0 console=ttyAMA0 systemd.show_status=1" -drive file=/t/over.img,format=raw,if=none,id=c -device virtio-blk-device,drive=c > "$L/log" 2>&1 &
python3 "$W/tools/emulator/window.py" "$T/ram" "$L/log"
