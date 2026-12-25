# Building Denial's changes

Denial from its own Debian repository works on this phone without any change. The patches add the phone keyboard and its look, the lock screen clock editor, apps above the home bar, the screenshot corner, the USB window, the charging animation, the flashlight as a slider, the notification history, the way the start animation opens onto the home screen, a blur that costs less, and pages in Settings. The Store is an app of its own.

| Patch | For | At |
|---|---|---|
| `denial/shell.patch` | [denialwm/denial](https://github.com/denialwm/denial), `plugins/` | `fe069f98b7a1ae5009f053953c37316323d2b535` (0.7.9) |
| `denial/compositor.patch` | the same, `compositor/` | the same |
| `denial/settings.patch` | [denialwm/denial-apps](https://github.com/denialwm/denial-apps) | `c01788ace85ebc402e77202a0e42d03e9fd6f6f8` |
| `denial/store.patch` | the same, `apps/packages/` | the same |

**Shell.** It has to be compiled by ARM programs, on the phone itself or on a computer with qemu-user-static. Install Denial's packages `denial`, `denial-flutter-engine` and `denial-plugin-manager` of the same version there, apply the patch, and for each changed plugin run `denial-plugins remove NAME; denial-plugins add plugins/NAME`, then `denial-plugins apply`. On the phone this needs more memory than it has; on a computer it takes about ten minutes.

The start animation's lettering says `A9 PRO` in the patch. For another name, copy `out/start_cover_letters.dart` from `boot/pack.sh` to `plugins/denial_desktop/lib/src/features/mobile/` before building.

**Compositor.** `cargo build --locked --release --target aarch64-unknown-linux-gnu --bin deniald --bin denialctl` in `compositor/`, with the features of the Debian package. Needed for text fields in X11 programs, and for keeping the start animation on the screen while the shell loads; without it there is half a second of black. It also tells `side-button` when the power button is pressed twice.

**Settings.** `cargo build --locked --release --target aarch64-unknown-linux-gnu -p settings` in `apps/settings/`. Put the result at `/usr/lib/denial-apps/settings.own`, keep the original as `settings.real`, and `denial/settings-wrapper` as `settings`. The wrapper also turns on the graphics driver Settings needs.

**Store.** Denial's Packages app, pointed at Flathub. `cargo build --release --target aarch64-unknown-linux-gnu` in `apps/packages/`. Put the result at `/usr/lib/denial-apps/store.bin`, `denial/store-wrapper` next to it as `store`, and `denial/org.denialwm.Packages.desktop` in `/usr/share/applications/`. Its service, `store-service`, is part of `system/`. Add Flathub once with `flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo`, and `flatpak config --user --set languages en` saves about 800 MB of translations.

**Second screen.** The compositor patch also frees what the shell leaves in graphics memory, and the service `second-screen` sends a second desktop over the network. Its counterpart is the author's own tablet app, which is not published; `protocol.py` describes what is sent.

Denial goes back to its original shell after three quick crashes, so a broken build does not lock you out.
