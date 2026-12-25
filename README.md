<img src="docs/look/header.svg" width="100%" alt="Linux on the UMIDIGI A9 Pro">

<img src="screenshots/start.webp" align="right" width="270" alt="The phone starting: a triangle of map lines appears, then opens onto the home screen">

An ordinary Linux computer that happens to be a phone. It runs mainline Linux 7.3 and Debian 13, with [Denial](https://github.com/denialwm/denial) as its interface. There is no Android underneath and no container: press the power button, and Linux starts from the phone's own storage.

You can try it from an SD card first and keep Android as it is.

**On the right** is the real phone starting, filmed with another one. The animation begins about a second into the kernel, and its triangle becomes a window onto your home screen.

**[Install](docs/install.md)** &nbsp;/&nbsp; **[Hardware](docs/hardware.md)** &nbsp;/&nbsp; **[Findings](docs/findings.md)** &nbsp;/&nbsp; **[Changelog](CHANGELOG.md)** &nbsp;/&nbsp; **[Denial](docs/denial.md)** &nbsp;/&nbsp; **[Your phone's name](docs/name.md)**

> [!WARNING]
> **This has run on exactly one phone.** The A9 Pro was sold with different boards, screens and memory sizes. Yours has to say `g2029upt_v1_gi_ym_a9pro64_r`; the tools stop if it does not.
>
> You need an unlocked bootloader, a rooted Android, and a full backup first. A wrong write can leave a phone that no longer starts, and nobody but you is responsible for that.

<br clear="right">

## A look around

<p align="center">
<img src="screenshots/lock.webp" width="24%" alt="Lock screen">
<img src="screenshots/home.webp" width="24%" alt="Home screen">
<img src="screenshots/apps.webp" width="24%" alt="App drawer">
<img src="screenshots/quick-settings.webp" width="24%" alt="Quick settings">
</p>
<p align="center">
<img src="screenshots/store.webp" width="24%" alt="Store">
<img src="screenshots/keyboard.webp" width="24%" alt="Keyboard">
<img src="screenshots/clock-editor.webp" width="24%" alt="Arranging the lock screen clock">
<img src="screenshots/settings-usb.webp" width="24%" alt="USB page in Settings">
</p>

- **A store that fits.** It shows apps from Flathub that say they work on a phone. Search finds the rest.
- **A lock screen of your own.** Move the clock, change its size, font and colour, and add pictures to the always-on display.
- **A keyboard for a phone,** with symbols, a clipboard, word suggestions, and keys for the terminal.
- **The sensor on the back as a touch pad.** Swipe for the next song, tap twice to pause, or choose something else.
- **A say in what the cable does:** share files, share the internet, or only charge.

## What works

| Part | State |
|:--|:--|
| **Screen and graphics** | Drawn by the Mali-G72 at the panel's own 55.55 Hz |
| **Processor** | All 8 cores, with speed control and a heat guard |
| **Wi-Fi and Bluetooth** | 2.4 and 5 GHz. On the tested phone 2.4 GHz is steadier |
| **Sound** | Speaker, earpiece, wired headphones, main microphone and vibration. The second microphone is faint, the microphone of a headset is untested |
| **FM radio** | An app with a tuning wheel and station names. Wired headphones are the antenna; the sound can also go to the speaker |
| **Sensors** | Light, motion, compass, and the thermometer on the back. The gyroscope is calculated, as it was in Android |
| **Buttons and light** | The side button, and the power button pressed twice, do what you choose. Flashlight with brightness |
| **Cameras** | The front one, with photos of 2156 x 2880, and a small one on the back with 1200 x 1600. Timer, and brightness by a tap. The app is part of this repository |
| **Fingerprint sensor** | Unlocks the phone, with several fingers, and takes taps, holds and swipes. Convenient, but [less strict than Android's](docs/hardware.md#the-fingerprint-sensor). The Ridges app shows live what the sensor sees |
| **Battery** | Level, charging, and a limit at 60 or 80 %. Fast charging is built but untested |
| **Always-on display** | With your pictures, and a double tap to wake |
| **USB** | Files, internet sharing, and root over the cable |

**Not finished**

- **Deep sleep** works, but has only been tested for up to 16 minutes at a time, so it is off until you switch it on in Settings. Without it the phone draws about 270 mA with the screen dark, which empties the battery in well under a day.
- **GPS** does not work yet.
- **The other three cameras** on the back do not work. The main and ultrawide ones are broken on the tested phone, and the second small one does not answer.
- **Videos** cannot be recorded, only photos.
- **Calls, SMS and mobile data** do not work, and nobody is working on them.

The [hardware notes](docs/hardware.md) list every chip, its driver, the known problems, and what cost the most time to find out.

## Findings and limits

How far this hardware goes, and how that was measured, is in the [findings](docs/findings.md): what holds the graphics chip at 698 MHz, how fast the screen, memory and processor run, and what uses the battery.

## Getting started

1. **Read [the instructions](docs/install.md) to the end** before touching the phone.
2. **Try it from an SD card.** That changes only the recovery partition, and Android keeps working.
3. **Move it to the phone's own storage** later, if you like it. That erases Android.

The ready-made kernel is on the [releases page](../../releases). Everything else is built on your computer, because it needs firmware and calibration from your own phone.

## What is where

| Folder | What is in it |
|:--|:--|
| [`kernel/`](kernel) | Changes to Linux, the description of the hardware, and drivers for sound, battery, idle and sleep |
| [`boot/`](boot) | The first program that runs, the start animation, and the tools that make the images |
| [`system/`](system) | The phone's own services and settings: USB, side button, fingerprint sensor, thermometer, store |
| [`denial/`](denial) | Changes to Denial, its Settings and its app store, as patches |
| [`apps/`](apps) | The always-on display pictures, and the icons |
| [`rootfs/`](rootfs) | Builds the Debian system and moves it onto the phone |
| [`tools/`](tools) | Backup, writing the recovery, and reaching the phone |

## Credits and licence

This stands on other people's work, above all [Denial](https://github.com/denialwm/denial) and [cosmo-linux618](https://github.com/atzandrew/cosmo-linux618). The [full list](docs/credits.md) names everyone.

Kernel parts and the files here are GPL-2.0, unless a file says otherwise. The patches in `denial/` are GPL-3.0-or-later, like the programs they change.

Made with the help of an LLM and tested by hand on the real phone. No picture here comes from an LLM: the header and icons are drawn by the scripts in this repository, and the wallpaper is Claude Monet's *Spring Flowers* (1864). The phone in the film is called Estella, a name I gave it.

Not connected with UMIDIGI, MediaTek, Denial, Hypergryph, Gryphline or any other company or project named here.
