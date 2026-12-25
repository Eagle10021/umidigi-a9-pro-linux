#!/bin/bash
# Builds the start animation and the small start-up systems. NAME is what the phone shows while starting: pack.sh NAME [LINE BELOW]
# FONT is the font file of Outfit (https://github.com/Outfitio/Outfit-Fonts, OFL). Needs docker, python3 with numpy, Pillow and fontTools.
set -e; cd "$(dirname "$0")/.."; mkdir -p out
name=${1:?give the name to show, such as "A9 PRO"}
case $name in *[!A-Za-z0-9\ -]*) echo "letters, numbers, spaces and dashes only"; exit 1;; esac
python3 boot/animation/masks.py "${FONT:?FONT=/path/to/Outfit.ttf}" boot/animation/letters.h "$@"
# The same lettering for the shell, which carries the animation on (docs/denial.md). Needs fontTools.
python3 boot/animation/outlines.py "$FONT" out/start_cover_letters.dart "$@"
docker image inspect a9-boot >/dev/null 2>&1 || docker build -t a9-boot -f tools/Dockerfile.boot tools
docker image inspect a9-kernel >/dev/null 2>&1 || docker build -t a9-kernel -f tools/Dockerfile tools
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/w" a9-kernel aarch64-linux-gnu-gcc -O3 -ffast-math -static -s -pthread -Wall -o /w/out/bootanim /w/boot/bootanim.c -lm
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/w" a9-kernel aarch64-linux-gnu-gcc -O2 -static -s -o /w/out/once /w/boot/once.c
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/w" a9-kernel aarch64-linux-gnu-gcc -O2 -static -s -o /w/out/pressed /w/boot/pressed.c
sed "s/@NAME@/$name/" boot/init > out/init
docker run --rm -v "$PWD:/w" a9-boot sh -ec 'r=$(mktemp -d); mkdir -p $r/bin $r/dev $r/proc $r/sys
cp /opt/arm/usr/bin/busybox /w/out/bootanim /w/out/pressed $r/bin/; cp /w/out/init $r/init; chmod 755 $r/bin/* $r/init
mknod -m 600 $r/dev/console c 5 1; mknod -m 666 $r/dev/null c 1 3
pack() { (cd $r && find . | cpio -o -H newc -R 0:0 2>/dev/null | gzip -9n) > /w/out/$1; ls -l /w/out/$1; }
pack initramfs-boot.cpio.gz                         # for the boot partition: the own storage first
touch $r/prefer-card; pack initramfs-recovery.cpio.gz   # for the recovery partition: the card first'
