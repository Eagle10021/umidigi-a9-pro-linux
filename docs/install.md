# Installing

Read all of it first. The order matters: every step before the last one can be undone.

**What has been tested.** The kernel and the start-up image from this repository have run on the real phone, and so has everything in `system/`. The card image made by `rootfs/build.sh` has only been started in an emulator so far, and `tools/backup.sh` was written after the fact: the phone here no longer has Android to back up. Watch both closely, and report what you see.

## What you need

- A UMIDIGI A9 Pro whose Android reports the board `g2029upt_v1_gi_ym_a9pro64_r`. Check with `adb shell getprop | grep a9pro64`.
- The bootloader unlocked, and Android rooted with Magisk so that `adb shell su -c id` answers `uid=0`.
- An SD card of 8 GB or more. It will be erased.
- A Linux computer with git, docker, adb, python3 (numpy, Pillow and fontTools), `mkbootimg`, `dtc` with `fdtoverlay` and `fdtget`, and about 25 GB of space.
- A USB cable that sits firmly. This phone's port is easily loosened.

**About the Android version.** The phone this was made on was sold with Android 10 and later got Android 11 through UMIDIGI's own file for another version of the A9 Pro (`UMIDIGI_A9_Pro_64G-R_V1.0_20211227`). Only that combination is tested. Flashing a file for another board can leave the screen dark, because the boards use different panels, so do not do it just to match the name.

## Never do these

- Never erase or write `md_udc`. Android keeps its keys there, whatever the name suggests.
- Never write `nvram`, `nvdata`, `nvcfg`, `protect1`, `protect2`, `persist` or `proinfo`. They hold this phone's IMEI and calibration and cannot be replaced. Never put another phone's copy on yours.
- Never write `logo`, `lk`, `lk2` or `preloader`.
- Never lock the bootloader again while any of this is installed.
- Do not use `adb reboot recovery`. It stores a lasting request, and the phone then starts recovery every time.

## 1. Back up the phone

    tools/backup.sh

This only reads. It copies every partition except your apps and files, compares checksums, and collects the firmware and calibration Linux needs. Copy `backup/` to a second place. **Do not upload it anywhere or attach it to a bug report**: it contains your IMEI and your network addresses.

Back up your own pictures and files separately.

## 2. Get the kernel

Either unpack the ready-made files from the releases page into `out/`, or build them (needs a while and about 12 GB):

    kernel/build.sh

## 3. Make the images for your phone

    FONT=/path/to/Outfit.ttf boot/pack.sh "A9 PRO"
    boot/make-images.py recovery

`A9 PRO` is what the start animation shows; pick your own. The bootloader only accepts an image followed by the phone's own signature block, which is why this step uses your backup and why there is no finished image to download.

## 4. Make the card

    rootfs/build.sh "A9 Pro" ~/.ssh/id_ed25519.pub DE

The name, your public SSH key, and your country for the Wi-Fi rules. Write `out/card.img` to the SD card with a tool that shows which disk it writes to, such as GNOME Disks or Raspberry Pi Imager. Writing to the wrong disk erases it.

The system has one user named `phone` without a password and with full rights. That is practical while testing and not safe for daily use: set a password with `sudo passwd phone` and remove `/etc/sudoers.d/phone` when you are done.

## 5. First start, with Android untouched

Put the card in, connect the cable, and run:

    tools/write-recovery.sh --start

At the "dm-verity corruption" text **press Power once within five seconds**, otherwise the phone turns off. The first start takes about a minute. Then, from the computer:

    ssh phone@172.16.42.1

Swipe up to unlock. In Denial's Settings, under "Material", set "Surfaces" to Blur: Glass is too slow for this graphics chip.

To return to Android, hold Power until the phone restarts. To enter Linux again, run the command again. `tools/write-recovery.sh --android` puts the original recovery back.

## 6. Moving in for good (erases Android)

Only do this after using it from the card for a while. On the computer, make the image for a normal start:

    boot/make-images.py boot
    scp out/boot.img rootfs/move-inside.sh phone@172.16.42.1:

On the phone, running from the card and with the battery above half:

    sudo bash move-inside.sh --erase-android-data
    sudo write-image boot boot.img CHECKSUM

`CHECKSUM` is the long number `make-images.py` printed. Both commands check their work. Only restart when the last line says **written and verified**. Afterwards take the card out and keep it: it is now your [rescue card](rescue.md).

Then, if you want GPS: [one more step](gps.md).

## Going back to Android

Everything needed is in `backup/`. With the card in, start recovery (Volume Up and Power while turning on), then write the original image back:

    sudo write-image boot original-boot.img CHECKSUM

Android then has to reset its data area, because Linux used it: start the original recovery and choose "Wipe data/factory reset". If the phone does not start at all, [mtkclient](https://github.com/bkerler/mtkclient) can write `boot` and `recovery` with the phone turned off and both volume buttons held.

## If something goes wrong

More of this is in [rescue and backups](rescue.md).

| What you see | What to do |
|---|---|
| The phone turns off at the corruption text | Power has to be pressed once within five seconds |
| Text instead of the interface, back in Android after 5 minutes | The card was not found. Check that its partition is named `a9root` |
| No answer at 172.16.42.1 | Another cable or USB port; the loose port is the usual reason |
| Picture stands still | Hold Power for about 12 seconds |
