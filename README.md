# Linux on the UMIDIGI A9 Pro

Mainline Linux 7.3 and Debian 13 on a 2020 budget phone, with [Denial](https://github.com/denialwm/denial) as its phone interface. No Android underneath, no container: the phone starts straight into Linux from its own storage, or from an SD card with Android left as it was.

<p align="center">
<img src="screenshots/start.webp" width="200" alt="The start animation, filmed on the phone">
<img src="screenshots/lock.webp" width="200" alt="Lock screen">
<img src="screenshots/home.webp" width="200" alt="Home screen">
<img src="screenshots/quick-settings.webp" width="200" alt="Quick settings">
</p>

> [!WARNING]
> **This has run on exactly one phone.** The A9 Pro was sold with different boards, screens and memory sizes. Yours has to say `g2029upt_v1_gi_ym_a9pro64_r`; the tools stop if it does not. You need an unlocked bootloader, a rooted Android, and a full backup first. A wrong write can leave a phone that no longer starts. Nobody but you is responsible for that.

## What works

| Part | State |
|---|---|
| Screen, touch, graphics | Yes, drawn by the Mali-G72 (Panfrost) at the panel's own 55.55 Hz |
| Processor | All 8 cores with speed control and a heat guard |
| Wi-Fi 2.4 and 5 GHz, Bluetooth | Yes, with the phone's own firmware |
| Speaker, earpiece, main microphone, vibration | Yes. Second microphone faint, headset untested |
| Light, motion, compass, thermometer on the back | Yes. The gyroscope is calculated, as in Android: there is no such chip |
| Buttons, flashlight with brightness | Yes. The side button can be assigned |
| Battery level, charging, 60 or 80 % limit | Yes. Fast charging is built but untested |
| Always-on display, double tap to wake | Yes |
| USB: files, internet sharing, root over the cable | Yes, with a menu for what the cable does |
| Deep sleep | **Leave it off for now.** A storage failure is fixed, but the fix has only been tested on the cable |
| Cameras, fingerprint reader, FM radio, GPS | Not yet |
| Calls, SMS, mobile data | No |

Without deep sleep the phone draws about 270 mA with the screen off, which empties the battery in well under a day. More in [docs/hardware.md](docs/hardware.md).

## What is in here

- **The port:** kernel changes, the hardware description, drivers for sound, battery, idle and sleep, and the Wi-Fi and Bluetooth driver moved to Linux 7.3
- **The phone's own services:** USB menu, side button, double tap, thermometer, flashlight, charge limit
- **Changes to Denial** as patches: a keyboard with symbols, clipboard and word suggestions, lock screen clocks you can arrange, battery and USB pages in Settings
- **Always-on display pictures** and a test app that checks every part of the phone
- **A start animation** that shows any name you like

<p align="center">
<img src="screenshots/apps.webp" width="200" alt="App drawer">
<img src="screenshots/clock-editor.webp" width="200" alt="Arranging the lock screen clock">
<img src="screenshots/settings-usb.webp" width="200" alt="USB page in Settings">
<img src="screenshots/always-on.webp" width="200" alt="Always-on display, photographed">
</p>

## Getting started

1. Read [docs/install.md](docs/install.md) to the end before touching the phone.
2. Try it from an **SD card** first. That changes only the recovery partition, and Android keeps working.
3. Move it to the phone's own storage later, if you like it. That erases Android.

The ready-made kernel is on the [releases page](../../releases); everything else is built on your computer, because it needs firmware and calibration from your own phone.

## Naming your phone

The phone in the development of this is called Estella. That is just the name its owner gave it, and nothing here depends on it. [docs/name.md](docs/name.md) shows the places where you choose yours.

## Credits and licence

This stands on other people's work, above all [Denial](https://github.com/denialwm/denial) and [cosmo-linux618](https://github.com/atzandrew/cosmo-linux618). The full list is in [docs/credits.md](docs/credits.md).

Kernel parts and the files in this repository are GPL-2.0, unless a file says otherwise; the patches in `denial/` are GPL-3.0-or-later, like the programs they change.

Made with an LLM, tested by hand on the real phone. No picture or graphic in here is generated: the wallpaper is Claude Monet's *Spring Flowers* (1864).

Not connected with UMIDIGI, MediaTek, Denial or any other company or project named here.
