#!/bin/bash
# While the phone runs Android: writes out/recovery.img to the recovery partition only and reads it back. --android puts the original
# back. --start restarts into Linux one time. Android's own boot partition is not touched.
. "$(dirname "$0")/a9.sh" || exit 1; set -e
image=out/recovery.img; [ "$1" = --android ] && image=backup/recovery.img
(cd backup; sha256sum -c --quiet sha256.txt) || { echo "no complete backup: run tools/backup.sh first"; exit 1; }
# The kernel protects the rest of the storage by these exact places (a9,writable in the hardware description)
for x in "boot 1161216 65536" "recovery 2112 65536" "userdata 9519104 115320768"; do
	set -- "$1" $x; n=$(root "readlink -f /dev/block/by-name/$2"); n=${n##*/}
	[ "$(root "cat /sys/class/block/$n/start /sys/class/block/$n/size" | tr '\n' ' ')" = "$3 $4 " ] || { echo "$2 is in another place than on the tested phone, see docs/hardware.md. Stopping."; exit 1; }
done
want=$(sha256sum $image | cut -c1-64); P=$(root "readlink -f /dev/block/by-name/recovery"); B=$(root "readlink -f /dev/block/by-name/boot")
[ -n "$P" ] && [ "$P" != "$B" ] && [ "$(root "blockdev --getsize64 $P")" = 33554432 ] && [ "$(stat -c %s $image)" = 33554432 ]
before=$(root "sha256sum $B"); adb -s "$SERIAL" push -q $image /data/local/tmp/r.img
[ "$(root "sha256sum /data/local/tmp/r.img" | cut -c1-64)" = "$want" ]
root "dd if=/data/local/tmp/r.img of=$P bs=1048576 conv=fsync 2>/dev/null; sync; echo 3 > /proc/sys/vm/drop_caches; rm /data/local/tmp/r.img"
[ "$(root "sha256sum $P" | cut -c1-64)" = "$want" ] || { echo "READ-BACK DIFFERS: do not start it, write it again"; exit 1; }
[ "$(root "sha256sum $B")" = "$before" ] && echo "written and verified; Android's boot partition is unchanged"
[ "$1" = --start ] || exit 0
# "adb reboot recovery" would store a lasting request and the phone would never leave recovery again by itself
[ "$(root "head -c 2048 /dev/block/by-name/para | tr -d \"\\\\000\" | wc -c")" = 0 ] || { echo "a lasting recovery request is stored; not starting"; exit 1; }
adb -s "$SERIAL" push -q out/once /data/local/tmp/once; echo "Restarting. At the \"dm-verity corruption\" text press Power ONCE within 5 seconds."
root "chmod 755 /data/local/tmp/once; /data/local/tmp/once" || true
