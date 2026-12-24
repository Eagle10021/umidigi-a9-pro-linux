FROM debian:trixie-slim
RUN dpkg --add-architecture arm64 && apt-get update && apt-get install -y --no-install-recommends qemu-system-arm cpio gzip file && cd /opt && apt-get download busybox-static:arm64 && dpkg -x busybox-static*.deb /opt/arm && rm -rf /var/lib/apt/lists/* /opt/*.deb
