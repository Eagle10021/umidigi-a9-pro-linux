set -e
cd /w; export HOME=/tmp
[ -x tools/bin/panfrost_compile ] || { meson setup b-tools mesa-26.1.6 --reconfigure --prefix=/w/tools --buildtype=release -Dgallium-drivers=panfrost -Dvulkan-drivers= -Dplatforms= -Dglx=disabled -Degl=disabled -Dgbm=disabled -Dopengl=true -Dgles1=disabled -Dgles2=enabled -Dllvm=enabled -Dmesa-clc=enabled -Dinstall-mesa-clc=true -Dprecomp-compiler=enabled -Dinstall-precomp-compiler=true -Dvideo-codecs= ; ninja -C b-tools -j14 install; }
export PATH=/w/tools/bin:$PATH
meson setup b-arm mesa-26.1.6 --reconfigure --cross-file cross.txt --prefix=/usr --libdir=lib/aarch64-linux-gnu --buildtype=release -Dgallium-drivers=panfrost,softpipe -Dvulkan-drivers= -Dplatforms=x11,wayland -Dglx=dri -Degl=enabled -Dgbm=enabled -Dglvnd=enabled -Dgles1=disabled -Dgles2=enabled -Dllvm=disabled -Dmesa-clc=system -Dprecomp-compiler=system -Dvideo-codecs= -Dgallium-va=disabled -Dlmsensors=disabled
ninja -C b-arm -j14; DESTDIR=/w/out ninja -C b-arm install
