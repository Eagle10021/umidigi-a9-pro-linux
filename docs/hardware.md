# The hardware, and what was learned

MediaTek MT6771 (Helio P60), which is close enough to the MT8183 that much of mainline Linux works with small changes.

| Part | Chip | Driver |
|---|---|---|
| Graphics | Mali-G72 | panfrost |
| Screen and touch | FocalTech FT8719, 1080 x 2340 | simpledrm on the bootloader's picture, edt-ft5x06 |
| Power, sound | MT6358, AW87339 amplifier | mt6358, `a9-sound` |
| Charger, flashlight | MT6370 | `a9-battery`, leds-mt6370-flash |
| Light and proximity | STK333x at 0x47 | stk3310, changed |
| Motion, compass | DA280 at 0x26, MMC5603 at 0x30 | da280, mmc5633 |
| Thermometer | FM78100 at 0x44 | `thermometer`, talks to it directly |
| Wi-Fi, Bluetooth, FM, GPS | MT6631 | MediaTek's drivers, moved to 7.3; `a9_gps`, with a part that [stays closed](gps.md) |
| Front camera | Sony IMX576 on i2c 4 at 0x10, 24 MP read out as 6 | `imx576`, written for this phone; receiver and memory writer from cosmo-linux618 |
| Small camera, back | GalaxyCore GC2375 on i2c 4 at 0x17, 2 MP | `gc2375` from linux-perpetua, with two more supplies |
| Fingerprint sensor | Sunwave 8273, on plain pins | `finger/reader.py`, talks to it directly |
| Main camera, back | Sony IMX616 on i2c 2 at 0x1a | `imx616`, has never given a picture here |
| Storage | UFS 2.1, 64 GB, Micron | ufs-mediatek, changed |

## Things that cost time

- **Graphics above 698 MHz** switches the chip to a 26 MHz clock and leaves it there, while Linux still reports 800. The two highest steps are removed in the hardware description. The [findings](findings.md#graphics-speed) show where the limit is.
- **Processor cores that are switched off do not come back** until a restart. Do not use them to save power; it saves nothing measurable.
- **The bootloader** needs both the hardware description and its overlay as tables, the phone's own signature block after the image, and no `ramoops` entry under reserved memory.
- **The overlay in `dtbo`** is merged by the bootloader in a normal start, and it gives up if a part the overlay names is missing. `boot/make-images.py` adds empty placeholders for them.
- **USB** only came up with `mediatek,u3p-dis-msk = <1>`.
- **Wi-Fi at 5 GHz** needs the phone's calibration written to the driver before it is switched on.
- **The kernel's own heat control** did not limit anything at first: `speed-guard` does, and holds about 70 °C under full load.
- **GTK 4 programs were slow** because of shadows. `gtk.css` switches them off: 21 ms a picture instead of 53.
- **GTK 4.18 programs crash** on Denial 0.7's newer graphics protocol. `apps/gtk-dmabuf-fix.c` lowers the version they are offered.
- **Debian 13's Mesa (25.0) crashed** while drawing now and then. Mesa 26.1.6 has not, so far. The patched build in `graphics/` goes to `/opt/mesa-a9`; `/etc/denial/session.conf` uses it if the file `/etc/denial/new-mesa` exists.

## The fingerprint sensor

Android read it inside the phone's secure part. Here an ordinary service with root rights does it, `finger/reader.py`, and offers the usual Linux interface (`net.reactivated.Fprint`), so Settings and the lock screen can use it.

- **The processor's own SPI port** on these pins answers nothing to Linux: every register reads 0. `apps/wires.c` moves the four pins itself. A picture of 64 x 64 dots takes about 75 ms, most of it reading.
- **The pictures arrive scrambled.** Each group of four dots is combined with `89 64 b1 e2`; dots two to four also with every earlier dot of the lane before, starting afresh every 128 bytes. `clear()` in `finger/picture.py` undoes it.
- **Comparing:** the sensor sees about 3 x 3 mm, too little for the usual comparison of line endings. `apps/match.c` turns and shifts the ridges of one picture over the other and measures how well they agree.
- **How strict it is:** 0.80 or more unlocks. About 2000 comparisons that must not match reached 0.79 at most, but most of them were mirrored copies, and all came from one person's fingers. That is a small test: treat it as a convenience, not as strong protection.
- **Where fingers are kept:** as pictures in `/var/lib/finger`, readable only for root and not encrypted. Someone who can read the phone's storage can read them.
- **Who may add fingers:** only root and the Settings app, which asks for the PIN.

## The FM radio

- **The receiver** is part of the MT6631. Its driver, `fmradio_drv`, only answers if the shared wireless driver was built with `CONFIG_MTK_FMRADIO`.
- **The antenna** is the cable of wired headphones. Without one, the strongest station measured -99 dBm; with one, -73.
- **The sound** never leaves the chip as a radio signal: the receiver sends 32 kHz to the sound block, which converts it to 48 kHz. `a9-sound.c` makes it a sound input of its own (`hw:A9Pro,3`), separate from the microphones. It is input 34 and 35 of the sound block, taken by the second recording path.
- **Stations' text (RDS)** starts when it is switched on once after the receiver. Switching it off and on again while tuned stops it until the next tune.
- **Channels** lie at odd tenths in North America, 87.5 and every 0.2 MHz, and every 0.1 MHz elsewhere. The app goes by `/etc/wifi-country`.
- **A fast scan** of 103 channels takes 4 seconds with the driver's quick tune, instead of 23.

## The cameras

Android keeps what it knows about them in the partition `teksunhw` and in its kernel. A Sony IMX616 with 32 MP, one with 16 MP and two small ones are on the back. The front camera and the first small one have drivers here.

| Camera | Reset | Power down | Analogue supply | Digital supply | Clock |
|---|---|---|---|---|---|
| Front | 102 | 98 | 156 | 157 | 100 |
| Main | 101 | 97 | 160, 26, 17 | | |
| Ultrawide | 109 | | 166 | 169 | 108 |
| Small, first | 13 | 14 | 17 | 158 | 100 |
| Small, second | 112 | 110 | 166 | 159 | 111 |

The numbers are GPIOs. GPIO 178 (low: front) and GPIO 175 (low: ultrawide) choose which camera is on the shared data lines. Each small camera shares its analogue supply with a large one, so switching it on puts that voltage on both.

**The first small camera** is a GC2375 and hangs on the same i2c bus, clock and data lines as the front one. `camera-setup front` or `camera-setup small` chooses between them, and the receiver sets GPIO 178. Its register table comes from Android's kernel and is loaded from `/lib/firmware/a9/gc2375.bin`.

**The main camera** has a driver, `imx616`, with the values Android writes to it. It is broken on the tested phone, which has been opened, so the driver has never shown a picture. If yours is whole, this is the place to start; `camera-setup` does not know it yet.

**The second small camera** never answered on the tested phone. Every address on its bus was tried with every order of supplies, reset and power down that Android's record allows, with and without the digital supply. The phone has been opened and two other cameras are broken, so it may work on yours. `teksunhw` names gc2385, ov02b and bf2253 for that place.

The chip's own picture processor is not used. `apps/camera.c` gets the raw picture and does colour, brightness and noise on the graphics chip. A sensor has power only while the app is in front.

## Switching off

- **The power chip starts the phone again** when a cable is in. Android uses that for its charging screen. The bootloader then writes 8 into `/proc/device-tree/chosen/atag,boot`. `off-charge` goes by that number and by a mark left at the last shutdown, and otherwise lets the phone start as usual.
- **The backlight stayed on** after a shutdown, because nothing told the power chip to cut its supply. `a9-poweroff` does.
- **Keeping the lamp dark** while charging works only through `bl_power`. Blanking the framebuffer lights it again.

## Write protection

The kernel refuses to write anywhere on the internal storage except `boot`, `recovery` and `userdata`. Those places are listed as block numbers in the hardware description (`a9,writable` in `mt6771-umidigi-a9-pro.dts`), taken from the tested 64 GB phone. **A phone with another partition layout needs other numbers**, otherwise the wrong area is writable. Compare them with your own before starting Linux for the first time:

    adb shell su -c 'for p in boot recovery userdata; do n=$(basename $(readlink -f /dev/block/by-name/$p)); echo $p $(cat /sys/class/block/$n/start) $(cat /sys/class/block/$n/size); done'

`tools/write-recovery.sh` does this comparison too and stops if they differ.

## Known problems

- **Deep sleep** (`a9-sleep`) draws about 150 mA instead of 270. The storage used to fail when a write was still under way as sleep began: its interrupt never arrived, and Linux reset the storage after 30 seconds. Now everything under way finishes first and new requests wait. That passed 31 minutes of sleeps with constant writing on the cable, and sleeps of up to 16 minutes on battery. A whole night is untested, so it is off until you switch it on in Settings.
- Fast charging up to 2 A is built, limited by temperature, and has never been used with a real wall charger.
- A restart now and then takes about 50 seconds, because the bootloader records a crash when the storage is not left awake.
- One start out of about fifteen froze after ten seconds. The likely cause is powering down idle cores while Wi-Fi and USB were still being set up; `deep-idle` now waits 45 seconds. That has not been proven.
- One display frame stays black when Denial takes over from the start animation.
- Wi-Fi at 5 GHz lost packets in 29 of 101 checks, at 2.4 GHz in none of 78, with the same access point. The driver ignores NetworkManager's `band` setting; pinning the 2.4 GHz radio works: `nmcli connection modify NAME 802-11-wireless.bssid ADDRESS`.
- Rescue start has been tried in an emulator in eleven situations. On the phone only the ordinary start has.
- The thermometer reads a hand a few degrees too low.
- Only one of the two microphones is loud enough.
- The USB menu asks what a cable should do. Charging another phone needs a kernel change that is not in here yet.
