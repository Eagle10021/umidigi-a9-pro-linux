#!/bin/bash
# Which system does boot/init start, in eleven situations? Small imitation systems on an imitation storage and card. Takes about a minute.
# usage: tools/emulator/test-start.sh     Needs docker, and out/ from kernel/build.sh and boot/pack.sh
set -e; cd "$(dirname "$0")/../.."; T=$PWD/out/start-test; rm -rf "$T"; mkdir -p "$T"; U="--user $(id -u):$(id -g)"
docker run --rm -v "$PWD:/w:ro" -v "$T:/t" $U a9-boot cp /opt/arm/usr/bin/busybox /t/busybox
image() {  # file, partition name, label, what it calls itself ("" = no start program)
    d=$(mktemp -d -p "$T"); mkdir -p "$d"/{sbin,bin,proc,sys,dev,run}; cp "$T/busybox" "$d"/bin/
    [ -n "$4" ] && printf '#!/bin/busybox sh\n/bin/busybox echo "RESULT: %s on $(/bin/busybox grep " / " /proc/mounts | /bin/busybox tail -1 | /bin/busybox cut -d" " -f1,4 | /bin/busybox cut -c1-12)" >/dev/ttyAMA0\n/bin/busybox sleep 1\n/bin/busybox poweroff -f\n' "$4" > "$d"/sbin/init && chmod 755 "$d"/sbin/init
    truncate -s 70M "$T/$1"; echo "start=2048, type=linux, name=$2" | sfdisk -q --label gpt "$T/$1"; mke2fs -q -t ext4 -L "$3" -E offset=1048576 -d "$d" "$T/$1" 64M 2>/dev/null
}
image in.img userdata a9internal INSIDE; image card.img a9root a9card CARD; image noinit.img userdata a9internal ""; image plain.img STORAGE photos ""
cp "$T/in.img" "$T/broken.img"; dd if=/dev/urandom of="$T/broken.img" bs=1 seek=$((1048576 + 1024 + 32)) count=60 conv=notrunc status=none          # the label stays, the rest of the superblock is damaged
r=$T/ram; for v in normal key recovery; do rm -rf "$r"; mkdir -p "$r"/{bin,dev,proc,sys}; cp "$T/busybox" out/pressed out/bootanim "$r"/bin/
    sed 's|^    \[ -e /sys/bus/platform/devices/11270000.ufs \] .. return$||; s|/sys/class/block/sd\*/uevent|/sys/class/block/vd*/uevent|' out/init > "$r"/init; [ "$(diff out/init "$r"/init | grep -c '^>')" = 2 ] || { echo "the test no longer fits init"; exit 1; }
    [ $v = key ] && sed -i 's|^/bin/pressed .*|touch /tmp/volume-down; keys=|' "$r"/init; [ $v = recovery ] && touch "$r"/prefer-card; chmod 755 "$r"/init "$r"/bin/*; (cd "$r"; find . | cpio -o -H newc -R 0:0 2>/dev/null | gzip -1) > "$T/$v.gz"; done
try() {  # name, expected, ramdisk, drives: file or file:ro
    n=$1; want=$2; ram=$3; shift 3; a=(); i=0; for d in "$@"; do i=$((i + 1)); cp "$T/${d%:ro}" "$T/$n-$i.img"; a+=(-drive "file=/t/$n-$i.img,format=raw,if=none,id=d$i$([ "$d" = "${d%:ro}" ] || echo ,readonly=on)" -device "virtio-blk-device,drive=d$i"); done
    timeout 90 docker run --rm $U -v "$PWD/out:/o:ro" -v "$T:/t" a9-boot timeout 85 qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a72 -smp 2 -m 1G -nic none -nographic -no-reboot -kernel /o/Image.gz -initrd /t/$ram.gz -append "console=ttyAMA0 panic=3" "${a[@]}" 2>&1 | tr -d '\r' > "$T/$n.log" || true
    got=$(grep -aoE "RESULT: .*" "$T/$n.log" | tail -1); case $got in "RESULT: $want on"*) ok="ok   ";; *) ok="WRONG";; esac; echo "$ok $n: ${got:-nothing started} | $(grep -aoE "a9test: .*(no system|not usable).*" "$T/$n.log" | sed 's/a9test: //' | sort -u | tr '\n' ',')"
}
try healthy INSIDE normal in.img & try healthy-with-card INSIDE normal in.img card.img & try storage-card INSIDE normal in.img plain.img & try nothing-inside CARD normal card.img & try damaged CARD normal broken.img card.img & wait
try no-start-program CARD normal noinit.img card.img & try read-only CARD normal in.img:ro card.img & try read-only-no-card INSIDE normal in.img:ro & try volume-down CARD key in.img card.img & try volume-down-no-card INSIDE key in.img & try recovery CARD recovery in.img card.img & wait
rm -rf "$T"/tmp.* "$T"/*-[12].img "$r"
