#!/bin/bash
# Builds Debian 13 with Denial for the phone: a card image (out/card.img, 6 GB) with one partition named a9root.
# usage: rootfs/build.sh "PHONE NAME" SSH_KEY.pub [COUNTRY] [USER]      First run kernel/build.sh (or unpack the ready-made files into out/) and tools/backup.sh
set -e; cd "$(dirname "$0")/.."; name=${1:?name of the phone} key=${2:?public SSH key} country=${3:-} user=${4:-phone}
[ -d out/modules ] && [ -s backup/firmware/WIFI_RAM_CODE_6759 ] && [ -s backup/calibration/WIFI ] || { echo "out/modules or backup/firmware is missing"; exit 1; }
[[ $user =~ ^[a-z][a-z0-9]*$ ]]; grep -qE '^(ssh-|ecdsa-)' "$key"; cp "$key" out/key.pub
docker image inspect a9-rootfs >/dev/null 2>&1 || docker build -t a9-rootfs -f tools/Dockerfile.rootfs tools
docker run --rm --privileged -v "$PWD:/w" -e NAME="$name" -e COUNTRY="$country" -e NEWUSER="$user" a9-rootfs /w/rootfs/inside.sh
