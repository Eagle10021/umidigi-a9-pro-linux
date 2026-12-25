# GPS

The receiver sits in the wireless chip, and only MediaTek's own position program, `mnld`, knows how to talk to it. That program is not free, so it is not in this repository. You take it from the backup of your own phone instead. That takes a minute.

On the computer, with `backup/super.img` from [`tools/backup.sh`](install.md#1-back-up-the-phone):

    tools/gps-files.py
    scp out/gps.tar phone@172.16.42.1:

It needs `lpunpack`, `debugfs`, `readelf`, and `clang` with `lld`. On the phone:

    sudo mkdir -p /usr/local/lib/a9/gps
    sudo tar -C /usr/local/lib/a9/gps -xf gps.tar
    sudo systemctl restart a9-gps

Then open Sky near a window. Do not pass `gps.tar` on.

## How it runs

- **The driver** `a9_gps` offers `/dev/stpgps`: bytes in both directions, and the few questions `mnld` asks.
- **The program** runs in a folder of its own, without rights, without a network, and without a view of the phone's files. Its 32 libraries come from the same backup. The settings it would ask Android for are answered by `apps/gps-answers.c`.
- **The service** `gps-service` speaks to it as Android's framework would, switches the antenna's amplifier (GPIO 155), and passes on the usual NMEA lines at `/run/a9-gps/nmea`. GeoClue reads them there, so Maps, Weather and Firefox can use the position.
- **It rests.** The receiver is on only while somebody asks, and goes off 15 seconds afterwards.

## What to expect

Roofs and floors block satellites; indoors, away from a window, nothing may arrive at all. The first position can take a minute or two, because nothing is downloaded to speed it up.
