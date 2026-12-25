"""Draws the README's large picture and puts frames around the screenshots: hero.py OUTFIT.ttf
Needs what shapes.py needs, Pillow, and a Chromium browser (BROWSER=name)."""
import os, pathlib, subprocess, sys, tempfile
from PIL import Image, ImageDraw
import shapes
from shapes import *
shapes.FONT = sys.argv[1]; HERE = pathlib.Path(__file__).resolve().parent; SHOTS = HERE.parent.parent / "screenshots"; W, H = 1280, 720


def framed(name, wide):
    """A screenshot with round corners and a thin edge, on nothing."""
    k = 3; tall = wide * 2340 // 1080; e = max(3, wide // 60); r = wide // 9; full = (wide + 2 * e, tall + 2 * e)
    shot = Image.open(SHOTS / "raw" / f"{name}.png").convert("RGB").resize((wide, tall), Image.LANCZOS)
    def plate(size, radius): m = Image.new("L", (size[0] * k, size[1] * k)); ImageDraw.Draw(m).rounded_rectangle((0, 0, size[0] * k - 1, size[1] * k - 1), radius * k, fill=255); return m.resize(size, Image.LANCZOS)
    out = Image.new("RGBA", full, "#5a5a5e"); inner = Image.new("RGB", (full[0] - 2, full[1] - 2), "#060607"); out.paste(inner, (1, 1), plate(inner.size, r + e - 1)); out.paste(shot, (e, e), plate(shot.size, r)); out.putalpha(plate(full, r + e)); return out


def hero():
    cx, cy, r = 905, 350, 292; inner, outer = triangle(cx, cy, r * .86), triangle(cx, cy + 6, r * 1.08); g = lambda n, x, y, w: f'<image href="{n}.png" x="{x}" y="{y}" width="{w}"/>'
    cells = "".join(f'<rect x="{72 + i * 13}" y="640" width="8" height="5" opacity="{1 if i < 9 else .22}"/>' for i in range(22))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">
<defs><clipPath id="plate"><path d="M0 0H{W - 60}L{W} 60V{H}H60L0 {H - 60}Z"/></clipPath><clipPath id="map"><polygon points="{points(inner)}"/></clipPath>
<linearGradient id="fade"><stop offset=".25" stop-color="#fff" stop-opacity="0"/><stop offset=".8" stop-color="#fff"/></linearGradient><mask id="right"><path fill="url(#fade)" d="M0 0H{W}V{H}H0Z"/></mask>
<filter id="dark" x="-30%" y="-10%" width="160%" height="125%"><feDropShadow dx="0" dy="14" stdDeviation="16" flood-color="#000" flood-opacity=".55"/></filter></defs>
<g clip-path="url(#plate)"><path fill="{GROUND}" d="M0 0H{W}V{H}H0Z"/>
<path mask="url(#right)" fill="none" stroke="{INK}" stroke-opacity=".17" stroke-width="1.2" d="{lines(0, 0, W, H, 10, lambda x, y: 4.2 * land(x * 1.1 + 300, y * 1.1 + 200, 3))}"/><path fill="{YELLOW}" d="M0 0H10V{H - 50}L0 {H - 60}Z"/></g>
<g clip-path="url(#map)"><path fill="{INK}" d="M0 0H{W}V{H}H0Z"/><path fill="none" stroke="{GROUND}" stroke-width="2" d="{lines(cx - r, 60, cx + r, H, 6, lambda x, y: 5.2 * land((x - cx) * 1.5 + 540, (y - cy) * 1.5 + 1110, 8.6))}"/></g>
<path fill="none" stroke="{INK}" stroke-width="2" d="{outline(outer)}"/>
<g filter="url(#dark)">{g("lock", 604, 142, 202)}</g><g filter="url(#dark)">{g("unseen", 1004, 142, 202)}</g><g filter="url(#dark)">{g("home", 787, 62, 246)}</g>
<path fill="{INK}" d="{text("Linux on the", 800, 66, 70, 232)}{text("UMIDIGI", 800, 66, 70, 304)}{text("A9 Pro", 800, 66, 70, 376)}"/>
<path fill="{GREY}" d="{text("Mainline Linux 7.3, Debian 13 and", 500, 22, 72, 432)}{text("a real phone interface, on a budget", 500, 22, 72, 462)}{text("phone from 2020.", 500, 22, 72, 492)}"/><g fill="{YELLOW}">{cells}</g></svg>'''


with tempfile.TemporaryDirectory(dir=pathlib.Path.home()) as t:
    T = pathlib.Path(t)
    for n in ("lock", "unseen", "home"): framed(n, 600).save(T / f"{n}.png")
    (T / "hero.svg").write_text(hero()); (T / "p.html").write_text(f'<body style="margin:0"><img src="hero.svg" hidden>{hero()}</body>')
    subprocess.run([os.environ.get("BROWSER", "chromium"), "--headless=new", f"--user-data-dir={T}/b", f"--window-size={W},{H}", "--force-device-scale-factor=2", "--default-background-color=00000000", "--virtual-time-budget=4000", f"--screenshot={T}/hero.png", (T / "p.html").as_uri()], stderr=subprocess.DEVNULL, check=True)
    Image.open(T / "hero.png").save(HERE / "hero.webp", quality=88, method=6)
for f in sorted((SHOTS / "raw").glob("*.png")): framed(f.stem, 480).save(SHOTS / f"{f.stem}.webp", quality=86, method=6)
