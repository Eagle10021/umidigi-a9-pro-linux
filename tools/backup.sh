#!/bin/bash
# Copies every partition of the phone except userdata (your apps and files) into backup/ and compares the checksums. Only reads.
# Then collects what Linux needs from it: firmware for Wi-Fi and Bluetooth, and this phone's own calibration.
. "$(dirname "$0")/a9.sh" || exit 1; set -eo pipefail; mkdir -p backup/firmware backup/calibration; bad=
for p in $(root "ls /dev/block/by-name" | grep -vx userdata); do
	want=$(root "sha256sum /dev/block/by-name/$p" | cut -c1-64)
	[ -s "backup/$p.img" ] && [ "$(sha256sum "backup/$p.img" | cut -c1-64)" = "$want" ] && { echo "$p already there"; continue; }
	adb -s "$SERIAL" exec-out "su -c 'cat /dev/block/by-name/$p'" > "backup/$p.img"
	[ "$(sha256sum "backup/$p.img" | cut -c1-64)" = "$want" ] && echo "$p" || { echo "$p DIFFERS (a partition in use can change; run this again)"; bad=1; }
done
for f in WIFI_RAM_CODE_6759 ROMv4_be_patch_1_0_hdr.bin ROMv4_be_patch_1_1_hdr.bin WMT_SOC.cfg wifi_fw.cfg BT_FW.cfg fm_cust.cfg mt6631_fm_v1_patch.bin mt6631_fm_v1_coeff.bin; do
	from=$(root "find /vendor -name $f -type f 2>/dev/null" | head -1); [ -n "$from" ] || { echo "firmware $f not found"; bad=1; continue; }
	adb -s "$SERIAL" exec-out "su -c 'cat $from'" > "backup/firmware/$f"
done
for f in WIFI BT_Addr; do adb -s "$SERIAL" exec-out "su -c 'cat /mnt/vendor/nvdata/APCFG/APRDEB/$f'" > backup/calibration/$f; [ -s backup/calibration/$f ] || bad=1; done
(cd backup; sha256sum ./*.img > sha256.txt)
[ -z "$bad" ] && echo "BACKUP COMPLETE. Copy the folder backup/ to a second place, and never share it: it holds your IMEI." || { echo "NOT COMPLETE, see above"; exit 1; }
