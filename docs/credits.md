# Credits

**The port**
- [Denial](https://github.com/denialwm/denial) by Doctor Logix: the interface, its Settings app, and the [linux-perpetua](https://github.com/denialwm/linux-perpetua) kernel this is based on. GPL-3.0-or-later and GPL-2.0.
- [cosmo-linux618](https://github.com/atzandrew/cosmo-linux618) by atzandrew: Linux for the Cosmo Communicator, which has the same chip. The Wi-Fi and Bluetooth driver and the camera receiver come from there, and much of what is known about sleep. GPL-2.0.
- [realme's published kernel source](https://github.com/realme-kernel-opensource): MediaTek's FM radio driver comes from there. GPL-2.0.
- [Gemian](https://github.com/gemian): the Cosmo's earlier kernel and its driver sources.
- [postmarketOS](https://postmarketos.org) and its Gigaset GS4 port, a phone with the same chip.
- MediaTek, for the original Wi-Fi and Bluetooth driver, and everyone who brought the MT8183 to mainline Linux.
- [Panfrost and Mesa](https://docs.mesa3d.org/drivers/panfrost.html), for graphics.
- The Linux kernel, [Debian](https://www.debian.org), [BusyBox](https://busybox.net), [uMTP-Responder](https://github.com/viveris/uMTP-Responder), [PipeWire](https://pipewire.org), [GTK](https://gtk.org) and [libadwaita](https://gnome.pages.gitlab.gnome.org/libadwaita/).
- [mtkclient](https://github.com/bkerler/mtkclient), which makes a phone like this recoverable.

- [Packet](https://github.com/nozwock/packet), [Vesktop](https://github.com/Vencord/Vesktop) and [GeoClue](https://gitlab.freedesktop.org/geoclue/geoclue), which some of the services here look after.

**Protocols**, each with its own licence in the file: wlr-layer-shell and wlr-screencopy by the [wlroots](https://gitlab.freedesktop.org/wlroots/wlr-protocols) authors, denial-ambient by Denial.

**Look**
- Wallpaper in the screenshots: Claude Monet, *Spring Flowers*, 1864. [The Cleveland Museum of Art](https://clevelandart.org/art/1953.155), Gift of the Hanna Fund, 1953.155. CC0.
- The start animation is drawn from scratch in C and inspired by the interface of *Arknights: Endfield* by Hypergryph / Gryphline. It contains none of the game's files, and there is no connection with them.
- The pictures of the documents are drawn by the scripts in `docs/look` with the shapes of that animation. The screenshots in them are real.
- Icons: [Material Symbols](https://github.com/google/material-design-icons) by Google, Apache-2.0. Lettering: [Outfit](https://github.com/Outfitio/Outfit-Fonts), OFL-1.1.
- Phone Studio: symbols from Material Symbols and [Simple Icons](https://github.com/simple-icons/simple-icons) (CC0), downloaded when it is set up. The logos belong to their owners. Its fonts are under OFL-1.1, with their authors in [`server/fonts/OFL.txt`](../server/fonts/OFL.txt).
- The keyboard's arrangement follows Google's Gboard, without any of its code or files.

**Made by** Eagle10021, who owns the phone, took it apart, chose what it should do, and tested it by hand. The code and texts were written with the help of an LLM.
