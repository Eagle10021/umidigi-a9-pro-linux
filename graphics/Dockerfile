FROM debian:trixie
RUN echo 'deb http://deb.debian.org/debian trixie-backports main' > /etc/apt/sources.list.d/b.list && dpkg --add-architecture arm64 && apt-get update -qq && apt-get install -qqy --no-install-recommends \
 meson ninja-build pkgconf flex bison python3-mako python3-yaml python3-packaging glslang-tools gcc g++ gcc-aarch64-linux-gnu g++-aarch64-linux-gnu patch xz-utils curl ca-certificates \
 llvm-19-dev libclang-19-dev libclang-cpp19-dev libclc-19 libclc-19-dev libllvmspirvlib-19-dev spirv-tools clang-19 libdrm-dev zlib1g-dev libzstd-dev libexpat1-dev libelf-dev libpng-dev \
 && apt-get install -qqy --no-install-recommends linux-libc-dev:arm64 libc6-dev:arm64 libdrm-dev:arm64 zlib1g-dev:arm64 libzstd-dev:arm64 libexpat1-dev:arm64 libwayland-dev:arm64 libwayland-egl-backend-dev:arm64 \
 libx11-dev:arm64 libx11-xcb-dev:arm64 libxext-dev:arm64 libxxf86vm-dev:arm64 libxcb-glx0-dev:arm64 libxcb-dri3-dev:arm64 libxcb-present-dev:arm64 libxcb-randr0-dev:arm64 libxcb-shm0-dev:arm64 libxcb-sync-dev:arm64 libxcb-xfixes0-dev:arm64 libxrandr-dev:arm64 libxshmfence-dev:arm64 libxcb-keysyms1-dev:arm64 libglvnd-core-dev libglvnd-dev:arm64 libudev-dev:arm64 libdisplay-info-dev:arm64 \
 && apt-get install -qqy --no-install-recommends wayland-protocols libwayland-bin
