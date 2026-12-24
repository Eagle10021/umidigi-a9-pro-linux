"""Icons for the phone: one soft tile per app with a Material symbol (Google, Apache 2.0) on it."""
import pathlib, re
H = pathlib.Path(__file__).resolve().parent
PINK, PIGGY, CRIMSON, BLUE, INK, WINE, SKY = "#F5D1CF", "#FDDDE6", "#B8324A", "#2F6FB0", "#3A2230", "#6E1A2C", "#CFE4F7"
APPS = {  # file name: symbol, tile, symbol colour
    "foot": ("terminal", INK, PINK), "org.denialwm.Settings": ("settings", PINK, WINE), "firefox-esr": ("public", CRIMSON, PIGGY),
    "org.gnome.Calculator": ("calculate", SKY, "#1D4A78"), "org.gnome.clocks": ("schedule", INK, SKY), "org.gnome.Maps": ("map", BLUE, "#F3F8FD"),
    "org.gnome.TextEditor": ("edit_note", PIGGY, CRIMSON), "org.gnome.Weather": ("partly_cloudy_day", SKY, BLUE), "org.gnome.Loupe": ("image", CRIMSON, PINK),
    "org.gnome.Nautilus": ("folder", BLUE, SKY), "org.gnome.Papers": ("description", PINK, CRIMSON), "io.github.celluloid_player.Celluloid": ("smart_display", WINE, PIGGY),
    "io.bassi.Amberol": ("music_note", PIGGY, WINE), "local.a9.Thermometer": ("device_thermostat", CRIMSON, "#FFF3F5"), "local.a9.PhoneTest": ("fact_check", SKY, WINE),
    "local.a9.AodArt": ("palette", CRIMSON, "#FFF3F5"),
    "tailscale": ("vpn_key", INK, PIGGY),
}
# A squircle, 96 wide in a field of 108
SHAPE = "M54 6C90 6 102 18 102 54S90 102 54 102 6 90 6 54 18 6 54 6Z"
(H / "out").mkdir(exist_ok=True)
for name, (glyph, tile, ink) in APPS.items():
    path = re.search(r'<path d="([^"]+)"', (H / "glyphs" / f"{glyph}.svg").read_text())[1]
    (H / "out" / f"{name}.svg").write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="108" height="108" viewBox="0 0 108 108"><path fill="{tile}" d="{SHAPE}"/>'
        f'<g transform="translate(27 27) scale(.05625) translate(0 960)"><path fill="{ink}" d="{path}"/></g></svg>\n')
