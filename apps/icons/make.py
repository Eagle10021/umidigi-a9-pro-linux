"""Icons for the phone in the style of its start animation: a charcoal plate with cut corners, a yellow edge and a white symbol.
Symbols: Google's Material Symbols Sharp (Apache 2.0). No text, clip paths or filters, so every program draws them alike."""
import math, pathlib, re
H = pathlib.Path(__file__).resolve().parent; O = H.parents[1] / "system/home/USER/.local/share/icons/hicolor/scalable/apps"
YELLOW, PLATE, WHITE, GREY = "#FFF300", "#17171A", "#ECEBE6", "#8C8C88"
APPS = {  # file name: symbol
    "foot": "terminal", "org.denialwm.Settings": "settings", "firefox-esr": "public", "org.gnome.Nautilus": "folder", "org.gnome.Loupe": "image",
    "io.bassi.Amberol": "music_note", "encore": "album", "vesktop": "forum", "org.gnome.Maps": "map", "org.gnome.Weather": "partly_cloudy_day",
    "org.gnome.clocks": "schedule", "org.gnome.Calculator": "calculate", "org.gnome.Software": "shopping_bag", "io.github.celluloid_player.Celluloid": "smart_display",
    "local.a9.Thermometer": "device_thermostat", "local.a9.AodArt": "palette", "local.a9.PhoneTest": "fact_check", "org.gnome.TextEditor": "edit_note",
    "org.gnome.Papers": "description", "htop": "monitoring", "tailscale": "vpn_key", "org.denialwm.Packages": "storefront", "mpv": "play_circle", "local.a9.Camera": "photo_camera", "local.a9.Ridges": "fingerprint", "local.a9.Radio": "radio",
}
SEGMENTS = {"0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc", "5": "afgcd", "6": "afgedc", "7": "abc", "8": "abcdefg", "9": "abcdfg"}
PLACE = {"a": (0, 0, 5, 1.3), "g": (0, 3.85, 5, 1.3), "d": (0, 7.7, 5, 1.3), "f": (0, 0, 1.3, 4.5), "b": (3.7, 0, 1.3, 4.5), "e": (0, 4.5, 1.3, 4.5), "c": (3.7, 4.5, 1.3, 4.5)}


def digits(number, x, y):
    return "".join(f"M{x + 7 * i + a:g} {y + b:g}h{w}v{h}h-{w}z" for i, d in enumerate(f"{number:02d}") for a, b, w, h in (PLACE[s] for s in SEGMENTS[d]))


def inside(x, y): return 12 <= x <= 102 and 6 <= y <= 102 and x - y <= 80 and y - x <= 80


def rings(k):
    """Contour lines, cut at the edge of the plate by leaving out what lies beyond it; the centre differs for each app."""
    out = []
    for r in range(14, 120, 10):
        on = False
        for a in range(0, 363, 3):
            x, y = 86 - k + r * math.cos(math.radians(a)), 22 + k + r * math.sin(math.radians(a))
            if inside(x, y): out.append(f"{'L' if on else 'M'}{x:.1f} {y:.1f}"); on = True
            else: on = False
    return "".join(out)


for n, (name, symbol) in enumerate(APPS.items(), 1):
    path = re.search(r'<path d="([^"]+)"', (H / "glyphs" / f"{symbol}.svg").read_text())[1]
    (O / f"{name}.svg").write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="108" height="108" viewBox="0 0 108 108">'
        f'<path fill="{PLATE}" d="M6 6H86L102 22V102H22L6 86Z"/><path fill="none" stroke="{WHITE}" stroke-opacity=".12" stroke-width="1" d="{rings(n * 7 % 40)}"/>'
        f'<path fill="{YELLOW}" d="M6 6H12V92L6 86ZM78 92H95V95.500H78Z"/><path fill="{GREY}" d="{digits(n, 24, 87)}"/>'
        f'<path fill="none" stroke="{WHITE}" stroke-opacity=".28" d="M12 6H86L102 22V102H22L12 92"/>'
        f'<g transform="translate(26 20) scale(.0625) translate(0 960)"><path fill="{WHITE}" d="{path}"/></g></svg>\n')
print(len(APPS), "icons")
