# Changelog

The big steps first, then what changed in each version.

## Milestones

| When | What |
|:--|:--|
| 25 December 2026, 08:28 | A rescue card can start the phone when its own system cannot |
| 25 December 2026, morning | Switching off really switches off, and charging shows a triangle |
| 25 December 2026, night | GPS finds satellites |
| 24 December 2026, 23:10 | FM radio plays, and shows the names of songs |
| 24 December 2026, 22:58 | A finger unlocks the phone |
| 24 December 2026, 21:42 | First picture from a camera on the back, a small one with 2 MP |
| 24 December 2026, evening | A tablet becomes the phone's second screen, over Wi-Fi |
| 24 December 2026, 20:13 | Graphics at 698 MHz, the most the chip accepts. Android ran it at 640 |
| 24 December 2026, evening | First photo with the front camera |
| 24 December 2026, 17:11 | Deep sleep passes its battery test, up to 16 minutes at a time |
| 24 December 2026, about 13:00 | The fingerprint sensor answers, as a touch pad |
| 24 December 2026, 11:25 | This repository, and the first download |
| 24 December 2026, about 01:00 | The chip goes into deep sleep and wakes up again, for the first time |
| 23 December 2026, 21:35 | A dark phone needs 269 mA instead of 398 |
| 23 December 2026, 17:56 | Linux starts from the phone's own storage. Android is gone |
| 23 December 2026, 16:27 | Sound, vibration, Wi-Fi and Bluetooth |
| 23 December 2026, 15:26 | Sensors, brightness and the side button |
| 23 December 2026, 15:00 | Smooth: pictures go straight from the graphics chip to the panel, at its own 55.55 Hz |
| 23 December 2026, 14:37 | Touch |
| 23 December 2026, 14:12 | Debian and Denial run from an SD card |
| 23 December 2026 | Linux starts on the phone and shows a picture |

**Still ahead:** a test with a real dock, and wireless TVs.

## Not released yet

These are in the repository, but not in a download.

### Added

- **GPS,** with MediaTek's position program in a cage of its own. It has to be taken from your own backup: [one more step](docs/gps.md).
- **Rescue start:** the phone checks its own system before every start and uses an SD card with the system if it is missing, damaged or read-only, or if volume down is held. [More](docs/rescue.md)
- **Emulator:** the phone's image starts in a window on your computer, and a second script tries eleven ways to start, in half a minute.
- **Charging animation:** the triangle fills up to the battery's level, also from the dark screen and while the phone is switched off.
- **New apps:** [Unseen](docs/apps.md), Hot and Cold, Sky, Heat Painter, USB Shapes, and a history of past notifications.
- **Radio:** a view of the whole band at once.
- **Updates in one place:** the Store also updates Debian's packages and Vesktop.
- **Quick Share** with Android phones nearby, through Packet. It rests while the screen is dark.
- **Living wallpaper:** near things in the picture shift more than far ones when the phone is tilted. It rests under apps, and at a battery level of your choice.
- **Flashlight as a slider,** with fixed steps, SOS and Morse code when held.
- **The keyboard's look:** plates like the icons, and a picture behind the keys.
- **Vesktop** with pages made for a phone.
- **Depot,** a web page for a computer that keeps monthly copies of the phone and shows how worn its storage is, and **Phone Studio,** which makes icons, clocks, keyboards and wallpapers for it. [Both](docs/server.md)
- **Documents:** [a guide to using the phone](docs/using.md), one page for each larger subject, and pictures drawn in the style of the start.

- **FM radio:** MediaTek's driver moved to this kernel, a sound input of its own, and the Radio app: a wheel to tune, a scan that collects the stations' names, kept stations, and a choice of output. The music buttons switch stations.
- **Unlocking with a finger:** add several in Settings, 16 touches each, after setting a PIN. The first unlock after a start still needs the PIN.
- **Ridges**, an app that shows live what the fingerprint sensor sees, with a microscope mode for things that conduct, such as coins. The microscope mode is not tested on real objects yet.
- **Front camera:** a driver, and an app with a timer and brightness by a tap.
- **Small camera on the back:** a button in the Camera app switches to it. Photos of 1200 x 1600, live view at 30 pictures a second.
- **Second screen:** the desktop on a tablet or another device over the network, with touch.
- **Docks:** the kernel can now use a USB-C dock with keyboard, mouse, network and sound. Not tested with a real one yet.
- **Statistics on the screen:** clocks, load, temperature and memory, from a tile in the quick settings.
- **Store** that shows the apps from Flathub that fit a phone.
- **Fingerprint sensor as a touch pad:** swipes, taps and holds do what you choose in Settings.
- **Power button pressed twice** does what you choose, as the side button already did.
- **New start:** the triangle of the animation opens onto the home screen, with no loading screen in between.
- **New icons,** drawn by a script in this repository.
- **Compressed swap,** so more apps stay open.
- **[Findings](docs/findings.md),** a page about how far this hardware goes.

### Fixed

- Ridges showed the finger upside down.
- After one failed reconnection in a place with weak Wi-Fi, the phone stayed offline until Wi-Fi was switched off and on.
- The backlight stayed on after switching off.
- `rootfs/build.sh` reported a failure after a card image that was fine.

### Changed

- The glass effect costs far less: the blur is worked out at a smaller size, and edges are smoothed inside the graphics chip, in 2 ms a picture instead of 13.
- Apps keep the text field above the keyboard, and swiping the home bar works in both directions.
- Firefox tells Google that it is a mobile browser, which otherwise asked for an update.

- Several screens no longer fill the memory. The shell's leftovers are freed, and a patch for the graphics driver stops it from holding on to very large buffers.
- The graphics chip runs at up to 698 MHz, up from 640.
- Gestures bring an app that is already open to the front instead of starting it again.
- Deep sleep is safer to try: it has now passed a test on battery. It is still off until you switch it on.
- The README is new, with a sharper film of the phone starting.

## 0.1.0, 24 December 2026

The first download: a kernel for trying Linux from an SD card or from the phone's own storage. It needs the board `g2029upt_v1_gi_ym_a9pro64_r`.

- Linux 7.3 with drivers for the screen, touch, sound, sensors, radio, battery and flashlight.
- Debian 13 and Denial, with a keyboard, lock screen and quick settings made for a phone.
- A menu for the cable: share files, share the internet, or only charge.
- Fast charging and a charge limit, with switches in Settings.
- Tools to back up Android, write the recovery and build the system.
