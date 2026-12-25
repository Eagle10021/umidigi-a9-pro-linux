#!/bin/bash
# Runs in the container of rootfs/build.sh
set -e; cd /w; install -d /etc/apt/keyrings; cp rootfs/denial.asc /etc/apt/keyrings/denial.asc
trap 'chown -R "$(stat -c %u:%g /w/rootfs)" /w/out/card.img /w/out/rootfs.tar 2>/dev/null || true' EXIT
mmdebstrap --arch=arm64 --variant=important --format=tar --aptopt='Acquire::Retries "3"' --include="$(grep -v '^#' rootfs/packages.txt | tr '\n' ' ' | sed 's/ *$//; s/  */,/g')" \
  --setup-hook='install -Dm644 /etc/apt/keyrings/denial.asc "$1/etc/apt/keyrings/denial.asc"' \
  --customize-hook='mkdir "$1/setup"; cp -r /w/system /w/apps /w/out/modules /w/backup/firmware /w/backup/calibration /w/out/key.pub /w/rootfs/customize.sh "$1/setup/"; NAME="$NAME" COUNTRY="$COUNTRY" NEWUSER="$NEWUSER" chroot "$1" bash /setup/customize.sh; rm -r "$1/setup"' \
  trixie out/rootfs.tar \
  'deb http://deb.debian.org/debian trixie main contrib non-free-firmware' \
  'deb http://deb.debian.org/debian-security trixie-security main contrib non-free-firmware' \
  'deb [arch=arm64 signed-by=/etc/apt/keyrings/denial.asc] https://packages.denialwm.org/apt trixie main'
r=$(mktemp -d); tar -xpf out/rootfs.tar -C "$r" --numeric-owner; rm -f out/root.ext4 out/card.img
truncate -s 6G out/root.ext4; mkfs.ext4 -q -L a9root -d "$r" out/root.ext4; e2fsck -fn out/root.ext4 | tail -1
truncate -s $((6 * 1024 + 2))M out/card.img; printf 'label: gpt\nstart=2048, size=%d, name=a9root, type=L\n' $((6 * 1024 * 2048)) | sfdisk -q out/card.img
dd if=out/root.ext4 of=out/card.img bs=1M seek=1 conv=notrunc,sparse status=none; rm out/root.ext4 out/rootfs.tar
echo "CARD IMAGE DONE: out/card.img"
