# Rescue and backups

## If the phone does not start

| Try this, in this order | When it helps |
|:--|:--|
| Hold Power for about 12 seconds | The picture stands still |
| Put the rescue card in, start, and **hold volume down as soon as the triangle appears** | The system starts, but something in it is broken |
| Put the rescue card in and just start | The phone's own system is missing, damaged, or can no longer be written. The card is then chosen by itself |
| Rescue card in, start recovery: volume up and Power while turning on | The start-up image itself is broken |
| [mtkclient](https://github.com/bkerler/mtkclient) and your backup | Neither starts any more |

## The rescue card

<img src="look/start.svg" width="100%" alt="How the phone chooses the system it starts">

It is the card you installed from. Any card image from `rootfs/build.sh` will do: what counts is that its partition is named `a9root`. Keep it somewhere, and put it in only when you need it.

**Other cards are left alone.** With an ordinary card in the slot, the phone starts its own system, and the card appears in Files.

The phone's first program, [`boot/init`](../boot/init), looks at the phone's own system before every start:

1. Is there one, and can it be opened?
2. Does it have a program to start with?
3. Does the storage still take writes? It writes a few letters, empties the memory, and reads them back.

If one of these fails and a rescue card is in, the card starts. Without a card the phone starts its own system anyway, as far as it gets: a worn storage that can only be read is still good for saving your files.

Once running from the card, the phone's own system can be opened and repaired:

    sudo mount /dev/disk/by-partlabel/userdata /mnt

## A copy of your files

The system can be built again, your files cannot. From the computer:

    rsync -a --delete phone@172.16.42.1: phone-files/

Over the cable that is about 14 MB a second. [Depot](server.md) makes such copies by itself every month. Keep `backup/` from the [first step](install.md#1-back-up-the-phone) as well, in two places. It holds the phone's calibration and the original start-up images, which nobody can replace.

## Looking before leaping

The same image starts on your computer:

    tools/emulator/show.sh out/card.img

A window shows the phone's screen and its start-up text. It needs docker, `dtc` and PyQt6. There is no graphics chip in the emulator, so it stays at the triangle, and the drivers for the phone's own chips complain. If the text ends with `login:`, the system came up.

After changing `boot/init`, run this too. It tries eleven situations, such as a damaged system, a read-only storage or a card with photos, and says which system was started:

    tools/emulator/test-start.sh
