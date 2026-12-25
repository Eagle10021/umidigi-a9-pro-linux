# Using it

<img src="../screenshots/clock-editor.webp" align="right" width="230" alt="Arranging the lock screen clock">

## Buttons and gestures

| Do this | And this happens |
|:--|:--|
| Swipe up from the bottom | Home. From the home screen: all apps |
| Swipe up and hold | The open apps |
| Swipe down from the top | Quick settings and notifications |
| Double tap on the dark screen | Shows the always-on display, or wakes the phone |
| Power and volume down | A screenshot, with buttons to edit or delete it |
| Power, twice | The camera |
| Side button | Once: flashlight. Twice: thermometer. Hold: the open apps |
| Sensor on the back | Left and right: change the song. Double tap: play and pause |

The power button pressed twice, the side button and the sensor can do something else: Settings, "Buttons and gestures". They can also run a command of yours; the file is `~/.config/side-button.conf`.

**Lock screen clock:** open "Lock screen clock" to move it, and to change its style, font, size and colour. The always-on display uses the same one, and "AOD Art" adds pictures to it.

**Living wallpaper:** the picture on the home screen gets depth when you tilt the phone. Settings, "Wallpaper and style", has the switch, and the battery level at which it rests.

<br clear="right">

## Unlocking

Without a PIN a swipe is enough. For a finger, set a PIN first, then add fingers in Settings, 16 touches each. The first unlock after a start always asks for the PIN. How strict the sensor is, and how little that has been tested, is in the [hardware notes](hardware.md#the-fingerprint-sensor).

## Charging

<img src="../screenshots/charging-off.webp" align="right" width="150" alt="Charging while switched off">

- **Plugging in** shows the triangle filling up to the battery's level, also from the dark screen. `touch ~/.config/denial/no-charging-animation` stops it from lighting the screen.
- **Charge limit:** Settings, "Battery", at 60 or 80 %. It is easier on the battery.
- **Fast charging,** up to 2 A, is in the same place. It is limited by temperature and has not been tried with a real wall charger.
- **Switched off:** this phone's power chip starts the phone when a cable is in. Instead of the whole system, only a small triangle with the level appears for eight seconds. A short press shows it again, holding the button for a second starts the phone, and pulling the cable switches it off. `sudo touch /etc/a9-no-off-charge` turns this off.

<br clear="right">

## The cable

When something is plugged in, a menu asks what the cable should do: share files, share the internet, or only charge. The computer finds the phone at `172.16.42.1`.

**USB Shapes** goes further and makes the phone a keyboard, a USB stick or a set of MIDI pads.

## Apps and updates

The Store shows apps from Flathub that say they work on a phone. "Updates" also covers Debian's packages. Denial itself stays at the version the changes here were made for; `apt-mark unhold` is the way to move it by hand.

**Quick Share** with Android phones nearby: install [Packet](https://flathub.org/apps/io.github.nozwock.Packet) from the Store. The phone then stays findable while its screen is lit, and rests two minutes after it goes dark.

**Vesktop** comes as a package from [its makers](https://github.com/Vencord/Vesktop/releases) (arm64, `.deb`). Started with `vesktop-phone`, it shows one page at a time as on a phone, and the Store keeps it up to date.

## Location

Off by default for apps, except through the phone's own receiver, which needs [one more step](gps.md). Looking up a position by the names of nearby Wi-Fi networks is off, because it sends them to an outside service. `/etc/geoclue/conf.d/95-a9.conf` switches it on.

## Battery life

The dark phone draws about 270 mA. Deep sleep (Settings, "Battery") lowers that to about 150, but Wi-Fi and Bluetooth are off meanwhile, so messages come late. Read its [known problems](hardware.md#known-problems) first.
