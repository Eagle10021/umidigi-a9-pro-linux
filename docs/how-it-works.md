# How it works

<img src="look/start.svg" width="100%" alt="The bootloader starts Linux; the first program chooses the phone's own system or the one on a rescue card; Debian and Denial follow">

## From the button to the home screen

1. **The bootloader** is the phone's own and stays as it was. It checks the signature block after the image, waits at the "dm-verity" text for a press of Power, and starts Linux.
2. **Linux** draws on the picture the bootloader left behind. The drivers for storage, screen and USB are built in, all others come later.
3. **The first program,** [`boot/init`](../boot/init), is a short script. It sets up USB, so the phone can be reached even if nothing else works, starts the animation, and [chooses the system](rescue.md#the-rescue-card).
4. **Debian** starts its services. If the phone was switched off and a charger started it, only a small triangle with the battery's level appears here.
5. **Denial** takes over the animation in the middle: its compositor keeps the last picture until the interface is ready, then the triangle opens onto the home screen.

That takes about 30 seconds from the button. On the first evening it was 50.

## What runs afterwards

| Service | What it does |
|:--|:--|
| `start-touch`, `start-sensors`, `start-wireless` | Load the drivers that need this phone's own calibration or a certain order |
| `deep-idle`, `unused-power-off` | Let idle cores and unused parts of the chip lose power |
| `speed-guard` | Holds the chip at about 70 °C under full load |
| `tap-to-wake` | Keeps touch awake on the dark screen, and lights it when a cable goes in |
| `side-button`, `finger` | Buttons, and the sensor on the back |
| `phone-power` | Charging speed and limit |
| `phone-usb`, `phone-files` | The cable's menu, and the folders a computer sees |
| `a9-gps` | [Position](gps.md), only while an app asks |
| `off-charge`, `a9-poweroff` | Charging while switched off, and switching off for real |
| `deep-sleep` | Off until you switch it on |

They are ordinary systemd services in [`system/etc/systemd/system`](../system/etc/systemd/system). `journalctl -u NAME` shows what one of them did.

## Why the parts are like this

- **Little is always awake.** Services wait for the kernel to tell them something instead of asking again and again. A program that woke up 160 times a second was found this way and now rests with the screen.
- **What is dangerous is made impossible.** The kernel only lets three places on the phone's storage be written. The list is in the hardware description, so no program can go around it.
- **What is closed is kept small.** Two things come from Android: firmware for the wireless chip, and the position program, which lives without rights or a network.
- **Changes to other projects are patches.** They say at which commit they apply. `kernel/build.sh` fetches the original and applies them.
