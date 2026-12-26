# From the computer

Two web pages for a Linux computer that stays on, such as a small server. Both use only standard Python, and both are reachable only for your own devices, over HTTPS through [Tailscale](https://tailscale.com). The phone needs Tailscale too, and HTTPS certificates have to be switched on in Tailscale's settings.

Both run on the server they were made for. The installers here were written for this repository afterwards: the pages they set up have been started and opened, but the installers have not been run on a fresh server yet.

## Depot

<img src="../screenshots/depot.webp" width="100%" alt="Depot: the storage's remaining life, the copies with their buttons, and the phone's condition">

Depot makes a complete copy of the phone in the night of the 1st, while the phone is on and has enough battery. Every copy holds all files and the raw areas of the storage, and is checked. Areas that did not change take no space twice.

- **Open a copy** to download its files, make an SD card image that starts the phone, keep it for good, or delete it.
- **Storage life left** is what the storage chip says about itself, in steps of ten percent. After three days of measuring, Depot also estimates how long that lasts.
- **Other Linux devices** can be added as well. The card image is only for the A9 Pro.

Setting it up, on the server (Python 3.14 or newer, zstd, Tailscale; Docker only for card images):

    server/depot/install.sh

Then open the page, choose **Add device**, and run the command it shows on the phone. That installs a small program that can read the whole device as root, and a key that may start nothing but this program.

Copies go to `~/depot-copies`. For more drives, add them to `stores` in `~/depot/config.json` and run the installer again. A drive that may be unplugged also gets a `mount`:

    {"id": "second", "name": "Second drive", "path": "/mnt/second/depot", "mount": "/mnt/second", "keep": 6}

> [!IMPORTANT]
> A copy holds everything on the phone, passwords and calibration included. Never publish one, and never write one phone's raw areas to another.

How to bring files or the whole system back is in [`how-to.md`](../server/depot/how-to.md).

## Phone Studio

<img src="../screenshots/studio-icons.webp" width="100%" alt="Phone Studio, icons: the phone's apps with a pack of icons, next to shapes and colours">

<img src="../screenshots/studio-clock.webp" width="100%" alt="Phone Studio, clock: the lock screen's clock with fonts, thickness and width">

The Studio shows the phone with its own apps and its own wallpaper.

- **Icons:** choose a shape, colours and a pattern for all of them, or tap one app to change only that. Packs are kept, and can be downloaded as a theme for other Linux computers.
- **Clock:** font, colour, thickness and place of the lock screen's clock.
- **Keyboard:** a picture behind the keys.
- **Pictures:** cut and darken a wallpaper.

**Undo last send** brings back what icons, clock or keyboard looked like before.

Setting it up, first on the server, with the phone's Tailscale address:

    server/studio/install.sh 100.x.y.z

Then on the phone, with the server's address. It asks for the key the first step made:

    server/studio/phone/install.sh 100.x.y.z

The phone only listens on its Tailscale address, only to this server, and only with the key. It accepts plain drawings, pictures and the settings of the clock and keyboard, nothing else.
