# The graphics driver

Mesa 26.1.6 with a small change to Panfrost, its driver for the Mali chip.

Panfrost keeps freed buffers for reuse. All large sizes share one list, so a picture of 10 MB could be placed in a buffer of 131 MB left over from a full-screen layer, and then hold all of it. With a second screen that filled the phone's memory. The patch reuses a large buffer only if it is at most twice the wanted size, and gives back buffers over 48 MB at once.

## Building

1. Unpack `mesa-26.1.6` from [archive.mesa3d.org](https://archive.mesa3d.org/) in this folder and apply the patch: `patch -d mesa-26.1.6 -p1 < panfrost-buffer-reuse.patch`
2. `docker build -t a9-mesa .`
3. `docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/w" a9-mesa bash /w/build.sh`

The result is in `out/usr/lib/aarch64-linux-gnu`. Copy that folder's contents to `/opt/mesa-a9/lib` on the phone, create the empty file `/etc/denial/new-mesa`, and restart.
