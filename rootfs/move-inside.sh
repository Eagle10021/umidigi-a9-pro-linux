#!/bin/bash
# On the phone, running from the SD card: ERASES Android's data area (apps, pictures, everything in userdata) and copies this system there.
set -eo pipefail; export PATH=/usr/sbin:/usr/bin:/sbin:/bin
[ "$1" = --erase-android-data ] || { echo "This erases every app and file of Android. To go on: $0 --erase-android-data"; exit 1; }
D=$(readlink -f /dev/disk/by-partlabel/userdata); N=${D##*/}
[ "$(findmnt -no SOURCE /)" = /dev/mmcblk1p1 ] || { echo "not running from the card"; exit 1; }
grep -qx PARTNAME=userdata /sys/class/block/$N/uevent && [ "$(cat /sys/class/block/$N/start)" = 9519104 ] && [ "$(cat /sys/class/block/$N/size)" = 115320768 ] || { echo "not the expected partition"; exit 1; }
! grep -q "^$D " /proc/mounts; [ "$(blkid -s LABEL -o value $D)" != a9internal ] || { echo "already moved"; exit 1; }
blockdev --setrw $D
mkfs.ext4 -q -F -K -m 1 -L a9copying $D
mkdir -p /run/from /run/to; mount --bind / /run/from; mount -o noatime $D /run/to
tar -C /run/from --one-file-system --xattrs --acls --numeric-owner -cf - . | tar -C /run/to --xattrs --acls --numeric-owner -xpf -
sed -i 's/^PARTLABEL=a9root /LABEL=a9internal /' /run/to/etc/fstab; grep a9internal /run/to/etc/fstab
sync; echo 3 > /proc/sys/vm/drop_caches
(cd /run/from; find usr etc home opt -xdev -type f -print0 | sort -z | xargs -0 sha256sum) > /run/a.sums & 
(cd /run/to; find usr etc home opt -xdev -type f -print0 | sort -z | xargs -0 sha256sum) > /run/b.sums; wait
echo "files $(wc -l < /run/b.sums), differing:"; diff /run/a.sums /run/b.sums | grep '^[<>]' | cut -c1,68- | sort -u | tee /run/differ || true
umount /run/to /run/from; e2fsck -fn $D | tail -2
[ "$(wc -l < /run/a.sums)" -gt 1000 ] && [ ! -s /run/differ ] || { echo "THE COPY DIFFERS: run this again"; exit 1; }
e2label $D a9internal; sync                       # the start-up image looks for this name
echo "COPIED. Now write the boot image, see docs/install.md"
