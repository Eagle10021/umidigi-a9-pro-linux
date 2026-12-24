FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc-aarch64-linux-gnu gcc libc6-dev libc6-dev-arm64-cross make bc bison flex libssl-dev libelf-dev python3 cpio kmod rsync device-tree-compiler xz-utils zstd lz4 gzip perl git ca-certificates file && rm -rf /var/lib/apt/lists/*
