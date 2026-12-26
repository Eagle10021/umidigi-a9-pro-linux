FROM debian:stable-slim
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends zstd tar e2fsprogs fdisk acl attr >/dev/null && rm -rf /var/lib/apt/lists
