<img src="docs/look/hero.webp" width="100%" alt="Linux on the UMIDIGI A9 Pro: the lock screen, the home screen and the app Unseen on three phones">

<p align="center">
<b><a href="docs/install.md">Install</a></b> &nbsp;&nbsp; <b><a href="docs/using.md">Using it</a></b> &nbsp;&nbsp; <b><a href="docs/apps.md">Apps</a></b> &nbsp;&nbsp; <b><a href="docs/rescue.md">Rescue</a></b> &nbsp;&nbsp; <b><a href="docs/how-it-works.md">How it works</a></b> &nbsp;&nbsp; <b><a href="docs/findings.md">Findings</a></b> &nbsp;&nbsp; <b><a href="CHANGELOG.md">Changelog</a></b>
</p>

<img src="screenshots/start.webp" align="right" width="250" alt="The phone starting: a triangle of map lines appears, then opens onto the home screen">

An ordinary Linux computer that happens to be a phone. It runs mainline Linux 7.3 and Debian 13, with [Denial](https://github.com/denialwm/denial) as its interface.

There is no Android underneath and no container. Press the power button, and Linux starts from the phone's own storage, in about 30 seconds.

You can try it from an SD card first and keep Android as it is.

**On the right** is the real phone starting, filmed with another one. The triangle of the animation becomes a window onto your home screen.

> [!WARNING]
> **This has run on exactly one phone.** The A9 Pro was sold with different boards, screens and memory sizes. Yours has to say `g2029upt_v1_gi_ym_a9pro64_r`; the tools stop if it does not.
>
> You need an unlocked bootloader, a rooted Android, and a full backup first. A wrong write can leave a phone that no longer starts, and nobody but you is responsible for that.

<br clear="right">

## Every day

<table>
<tr>
<td width="25%"><img src="screenshots/lock.webp" alt="Lock screen"></td>
<td width="25%"><img src="screenshots/apps.webp" alt="All apps"></td>
<td width="25%"><img src="screenshots/quick-settings.webp" alt="Quick settings"></td>
<td width="25%"><img src="screenshots/keyboard.webp" alt="Keyboard"></td>
</tr>
<tr valign="top">
<td><b>Lock screen</b><br>Move the clock, change its font, size and colour. Unlock with a swipe, a PIN or a finger.</td>
<td><b>Apps</b><br>Debian's own and those from Flathub, with icons drawn by a script in this repository.</td>
<td><b>Quick settings</b><br>Brightness, sound and flashlight are sliders. Hold the flashlight for SOS and Morse code.</td>
<td><b>Keyboard</b><br>Word suggestions, clipboard, symbols, terminal keys, and any picture behind it.</td>
</tr>
<tr>
<td><img src="screenshots/charging.webp" alt="Charging animation"></td>
<td><img src="screenshots/history.webp" alt="Notification history"></td>
<td><img src="screenshots/store.webp" alt="Store"></td>
<td><img src="screenshots/always-on.webp" alt="Always-on display"></td>
</tr>
<tr valign="top">
<td><b>Charging</b><br>Plug in, and the triangle fills up. Also while the phone is switched off.</td>
<td><b>History</b><br>Notifications you already swiped away, with search.</td>
<td><b>Store</b><br>Shows what fits a phone, and updates apps and the system in one place.</td>
<td><b>Always-on display</b><br>With your own pictures. A double tap wakes the phone.</td>
</tr>
</table>

## Made for this phone

The A9 Pro has a thermometer on its back, an FM receiver and a fingerprint sensor that can be read like a camera. These apps use them. [More about each](docs/apps.md)

<table>
<tr>
<td width="25%"><img src="screenshots/unseen.webp" alt="Unseen"></td>
<td width="25%"><img src="screenshots/hotter.webp" alt="Hot and Cold"></td>
<td width="25%"><img src="screenshots/sky.webp" alt="Sky"></td>
<td width="25%"><img src="screenshots/radio.webp" alt="Radio"></td>
</tr>
<tr valign="top">
<td><b>Unseen</b><br>Magnetism, Wi-Fi, light and Bluetooth around you, drawn as a landscape.</td>
<td><b>Hot and Cold</b><br>Finds lost headphones or watches: the triangle fills as you come closer.</td>
<td><b>Sky</b><br>The satellites above you, and which of them the phone hears.</td>
<td><b>Radio</b><br>FM with a wheel to tune, station names, and the headphone cable as antenna.</td>
</tr>
</table>

**Also there:** Ridges shows live what the fingerprint sensor sees. Heat Painter paints how warm a surface is. USB Shapes turns the phone into a keyboard with trackpad, a USB stick or MIDI pads for a computer.

<sub>The names, stations, satellites and messages in these pictures are examples.</sub>

## From the computer

Two web pages for a small server at home, or any Linux computer that stays on. Only your own devices reach them, through Tailscale. [Setting them up](docs/server.md)

<table>
<tr>
<td width="50%"><img src="screenshots/depot.webp" alt="Depot: the storage's remaining life, the copies with their buttons, and the phone's condition"></td>
<td width="50%"><img src="screenshots/studio-icons.webp" alt="Phone Studio: the phone's apps with a pack of icons, next to shapes and colours"></td>
</tr>
<tr valign="top">
<td><b>Depot</b><br>A complete copy of the phone every month, on one or more drives. It also shows how worn the phone's storage is.</td>
<td><b>Phone Studio</b><br>Make icon packs, the lock screen's clock, the keyboard's picture and wallpapers, and send them to the phone.</td>
</tr>
</table>

## What works

| | |
|:--|:--|
| **Works** | Screen and graphics at the panel's own 55.55 Hz, touch, all 8 cores, Wi-Fi, Bluetooth, sound, vibration, FM radio, GPS, light and motion sensors, compass, thermometer, flashlight, fingerprint sensor, every button |
| **Works in part** | Two of five cameras: the front one and a small one on the back, photos only. One of two microphones is loud enough. Docks and fast charging are built, but have not met a real dock or charger |
| **Off until you switch it on** | Deep sleep. Tested for 16 minutes at a time, not for a whole night. Without it the dark phone draws about 270 mA, which empties the battery in well under a day |
| **Does not work** | Calls, SMS and mobile data, and nobody is working on them. The other three cameras |

Every chip, its driver and the known problems are in the [hardware notes](docs/hardware.md). How far this hardware goes, and how that was measured, is in the [findings](docs/findings.md).

## Hard to break

The phone looks after its own way back:

- **A rescue card.** An SD card with the system starts the phone if its own is missing, damaged or can no longer be written. Hold volume down while starting to choose the card yourself. An ordinary card is simply storage.
- **Two starting places.** The recovery partition holds a second copy that starts from the card.
- **Three places, no more.** Linux itself refuses to write anywhere on the phone's storage but `boot`, `recovery` and `userdata`. The place with the phone's IMEI is out of reach.
- **An emulator** starts the same image on your computer, so you can watch a change before the phone sees it.

[Rescue and backups](docs/rescue.md)

## Getting started

1. **Read [the instructions](docs/install.md) to the end** before touching the phone.
2. **Try it from an SD card.** That changes only the recovery partition, and Android keeps working.
3. **Move it to the phone's own storage** later, if you like it. That erases Android.

There is a ready-made kernel on the [releases page](../../releases). Everything else is built on your computer, because it needs firmware and calibration from your own phone.

<details>
<summary><b>What is where</b></summary>
<br>

| Folder | What is in it |
|:--|:--|
| [`docs/`](docs) | All documents, and the scripts that draw their pictures |
| [`kernel/`](kernel) | Changes to Linux, the description of the hardware, and drivers for sound, battery, GPS, idle and sleep |
| [`boot/`](boot) | The first program that runs, the start animation, and the tools that make the images |
| [`system/`](system) | The phone's own services, apps and settings |
| [`denial/`](denial) | Changes to Denial, its Settings and its app store, as patches |
| [`apps/`](apps) | The parts of the apps that have to be compiled, and the icons |
| [`graphics/`](graphics) | A newer graphics driver with one fix |
| [`server/`](server) | Depot and Phone Studio, the two web pages for a computer |
| [`rootfs/`](rootfs) | Builds the Debian system and moves it onto the phone |
| [`tools/`](tools) | Backup, writing the recovery, reaching the phone, and the emulator |

</details>

## Credits and licence

This stands on other people's work, above all [Denial](https://github.com/denialwm/denial) and [cosmo-linux618](https://github.com/atzandrew/cosmo-linux618). The [full list](docs/credits.md) names everyone.

Kernel parts and the files here are GPL-2.0, unless a file says otherwise. The patches in `denial/` are GPL-3.0-or-later, like the programs they change.

Made with the help of an LLM and tested by hand on the real phone. No picture here comes from an LLM: the drawings and icons are made by the scripts in this repository, and the wallpaper is Claude Monet's *Spring Flowers* (1864). The phone in the film is called Estella, a name I gave it. The look of the triangle, the icons and the apps is inspired by the interface of *Arknights: Endfield*.

Not connected with UMIDIGI, MediaTek, Denial, Hypergryph, Gryphline or any other company or project named here.
