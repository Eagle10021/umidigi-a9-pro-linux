#!/bin/bash
# Gets the kernel and the Wi-Fi driver at the tested versions, applies the changes and builds everything into out/. Needs git, docker and about 12 GB.
set -e; cd "$(dirname "$0")/.."; W=$PWD; mkdir -p out/modules
KERNEL=a3529d72955eec82e497a3000c3a529bf252907b     # denialwm/linux-perpetua, Linux 7.3.10
COSMO=9061f5583d5167af12fe541eef8074bf90a8a61b      # atzandrew/cosmo-linux618
FM=6a343b86c6dcfb882c4b19d3335f4e39fac09a55         # the FM radio's driver, in realme's published kernel source
get() { git init -q "$1"; git -C "$1" fetch -q --depth 1 "$2" "$3"; git -C "$1" checkout -q FETCH_HEAD; }
if [ ! -e linux/.a9-ready ]; then
	[ ! -e linux ] || { echo "linux/ is there but not complete: remove it first"; exit 1; }
	get linux https://github.com/denialwm/linux-perpetua.git $KERNEL
	get out/cosmo https://github.com/atzandrew/cosmo-linux618.git $COSMO
	git -C linux apply "$W/kernel/linux.patch"
	cp -r out/cosmo/kernel/delta/drivers/misc/mediatek-connectivity linux/a9conn
	(cd linux/a9conn; patch -s -p1 < "$W/kernel/wifi/for-7.3.patch")
	git init -q out/fm; git -C out/fm sparse-checkout set --no-cone kernel_modules/connectivity/fmradio
	git -C out/fm fetch -q --depth 1 --filter=blob:none https://github.com/realme-kernel-opensource/realme_C3_C3i_6i_7i__Narzo_10_10A_20_30A__AndroidR-kernel-source.git $FM
	git -C out/fm config remote.origin.url https://github.com/realme-kernel-opensource/realme_C3_C3i_6i_7i__Narzo_10_10A_20_30A__AndroidR-kernel-source.git
	git -C out/fm config remote.origin.promisor true; git -C out/fm checkout -q FETCH_HEAD
	f=out/fm/kernel_modules/connectivity/fmradio; mkdir -p linux/a9conn/fm/chips; cp -r $f/core $f/inc $f/plat linux/a9conn/fm/; cp -r $f/chips/mt6631 linux/a9conn/fm/chips/
	(cd linux/a9conn; patch -s -p1 < "$W/kernel/wifi/fm-radio.patch")
	cp -r kernel/wifi/gps linux/a9conn/gps; echo 'obj-$(CONFIG_MTK_GPS) += gps/' >> linux/a9conn/Makefile
	cp -r kernel/modules linux/a9mod
	cp -r kernel/shapes linux/a9shape; cp linux/drivers/usb/gadget/function/{f_hid.c,u_hid.h,f_midi.c,u_midi.h} linux/a9shape/
	touch linux/.a9-ready
fi
docker image inspect a9-kernel >/dev/null 2>&1 || docker build -t a9-kernel -f tools/Dockerfile tools
mkdir -p out/build; [ -e out/build/.config ] || cp kernel/config out/build/.config
m() { docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$W:/w" -w /w/linux a9-kernel nice -n 10 make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- O=/w/out/build -j"${JOBS:-$(($(nproc) - 1))}" "$@"; }
m olddefconfig; m Image.gz modules mediatek/mt6771-umidigi-a9-pro-usb.dtb
m M=a9mod modules
m M=a9shape modules
m M=a9conn KBUILD_MODPOST_WARN=1 CONFIG_MTK_WCN_CONSYS=m CONFIG_MTK_WCN_GEN3=m CONFIG_MTK_WCN_BT_HCI=m CONFIG_MTK_FMRADIO=m CONFIG_MTK_GPS=m modules
cp out/build/arch/arm64/boot/Image.gz out/build/arch/arm64/boot/dts/mediatek/mt6771-umidigi-a9-pro-usb.dtb out/
find out/build linux/a9mod linux/a9shape linux/a9conn -name '*.ko' | while read -r f; do n=$(basename "$f"); grep -qx "${n%.ko}" kernel/modules.txt && cp "$f" out/modules/; done
docker run --rm --user "$(id -u):$(id -g)" -v "$W/out/modules:/m" a9-kernel sh -c 'aarch64-linux-gnu-strip --strip-debug /m/*.ko'
missing=$(while read -r n; do [ -e "out/modules/$n.ko" ] || echo "$n"; done < kernel/modules.txt)
[ -z "$missing" ] || { echo "not built: $missing"; exit 1; }
echo "kernel, hardware description and $(wc -l < kernel/modules.txt) drivers are in out/"
