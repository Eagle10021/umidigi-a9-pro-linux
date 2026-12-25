#!/bin/sh
# As root on the phone, or in its new system: compiles the small programs in this folder and installs them.
set -e; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT; cp "$(dirname "$0")"/*.c "$(dirname "$0")"/*.xml "$t/"; cd "$t"
P=/usr/share/wayland-protocols
make_protocol() { wayland-scanner client-header "$2" "$1.h"; wayland-scanner private-code "$2" "$1.c"; }
make_protocol ambient denial-ambient-v1.xml
make_protocol layer wlr-layer-shell-unstable-v1.xml
make_protocol xdg $P/stable/xdg-shell/xdg-shell.xml
make_protocol apps wlr-foreign-toplevel-management-unstable-v1.xml
make_protocol wlr-screencopy wlr-screencopy-unstable-v1.xml
make_protocol linux-dmabuf $P/stable/linux-dmabuf/linux-dmabuf-v1.xml
gcc -O2 -Wall -o aod-art aod-art.c ambient.c layer.c xdg.c -lwayland-client
gcc -O2 -Wall -o living living.c layer.c apps.c xdg.c $(pkg-config --cflags --libs wayland-client wayland-egl egl glesv2 gdk-pixbuf-2.0 gio-unix-2.0) -lm
gcc -O2 -Wall -shared -fPIC -o gtk-dmabuf-fix.so gtk-dmabuf-fix.c -ldl
gcc -O2 -Wall -Wno-stringop-overread -o camera-app camera.c $(pkg-config --cflags --libs gtk4 epoxy) -lm
gcc -O2 -o mirror-send mirror-send.c linux-dmabuf.c wlr-screencopy.c -I. $(pkg-config --cflags libdrm) -lwayland-client -lgbm -lEGL -lGLESv2 -lx264 -lpthread
# The fingerprint sensor: its wires, comparing fingers, and drawing for the Ridges app
L=/usr/local/lib/a9/finger
gcc -O2 -Wall -shared -fPIC -o wires.so wires.c
gcc -O3 -mcpu=cortex-a73 -ffast-math -Wall -shared -fPIC -o match.so match.c -lm
gcc -O3 -mcpu=cortex-a73 -ffast-math -Wall -shared -fPIC -o draw.so draw.c -lm
install -Dm755 -t $L wires.so match.so draw.so
# Heat Painter's eye, the landscape of Unseen, and what keeps the Store's shared parts from being removed
gcc -O3 -mcpu=cortex-a73 -ffast-math -Wall -o heat-eye heat-eye.c -lm
gcc -O3 -mcpu=cortex-a73 -ffast-math -fopenmp -Wall -shared -fPIC -o libland.so land.c -lm
gcc -O2 -Wall -shared -fPIC -o keep-runtimes.so keep-runtimes.c -ldl
install -Dm755 heat-eye /usr/local/lib/a9/heat/heat-eye
install -Dm755 libland.so /usr/local/lib/a9/unseen/libland.so
install -Dm644 keep-runtimes.so /usr/local/lib/a9/keep-runtimes.so
install -Dm755 mirror-send /usr/local/lib/a9/mirror-send
install -Dm755 camera-app /usr/local/lib/a9/camera/camera-app
install -Dm755 aod-art /usr/local/bin/aod-art
install -Dm755 living /usr/local/bin/living-wallpaper
install -Dm644 gtk-dmabuf-fix.so /usr/local/lib/a9/gtk-dmabuf-fix.so
