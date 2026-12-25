"""Draws the README's header with the shapes of the start animation (boot/bootanim.c): header.py OUTFIT.ttf OUT.svg
Needs numpy, contourpy and fontTools."""
import math, sys
import contourpy, numpy as np
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

W, H, INK, GROUND, YELLOW, GREY = 1280, 440, "#ecebe6", "#181818", "#fff300", "#8c8c88"


def land(px, py, t):
    x, y = px / 240, py / 240
    a, b = x + .55 * np.sin(1.3 * y + .35 * t) + .25 * np.sin(2.9 * x - .5 * t + 1), y + .5 * np.sin(1.1 * x - .28 * t + 2)
    return .55 * np.sin(1.25 * a + .4 * np.sin(b)) + .45 * np.sin(1.7 * b - .22 * t) + .28 * np.sin(2.3 * a + 1.9 * b + .3 * t) + .12 * np.sin(5.1 * a - 3.3 * b)


def lines(x0, y0, x1, y1, step, height):
    xs, ys = np.arange(x0, x1 + step, step), np.arange(y0, y1 + step, step)
    z = height(*np.meshgrid(xs, ys)); c = contourpy.contour_generator(xs, ys, z)
    return "".join("M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in line) for n in range(math.ceil(z.min()), math.floor(z.max()) + 1) for line in c.lines(n))


def text(words, weight, size, x, y, gap=0.0, middle=False):
    font = instantiateVariableFont(TTFont(sys.argv[1]), {"wght": weight}); k = size / font["head"].unitsPerEm
    glyphs, cmap, wide = font.getGlyphSet(), font.getBestCmap(), font["hmtx"]
    if middle: x -= (sum(wide[cmap[ord(c)]][0] * k + gap for c in words) - gap) / 2
    pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.1f}")
    for c in words: glyphs[cmap[ord(c)]].draw(TransformPen(pen, (k, 0, 0, -k, x, y))); x += wide[cmap[ord(c)]][0] * k + gap
    return pen.getCommands()


def triangle(cx, cy, r): h = r * math.sqrt(3); return [(cx - r, cy - h * .42), (cx + r, cy - h * .42), (cx, cy + h * .58)]
def points(t): return " ".join(f"{x:.1f},{y:.1f}" for x, y in t)
def between(a, b, k): return a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k


cx, cy, r = 1010, 208, 176
inner, outer = triangle(cx, cy, r * .86), triangle(cx, cy + 4, r * 1.1)
band = (cy - 12, cy + 64)
frame = ""
for i, (a, b) in enumerate(((.12, .16), (.55, .59), (.4, .44))):
    p, q = outer[i], outer[(i + 1) % 3]
    for s, e in ((.03, a - .04), (a, b), (b + .04, .97)): (x0, y0), (x1, y1) = between(p, q, s), between(p, q, e); frame += f"M{x0:.1f} {y0:.1f}L{x1:.1f} {y1:.1f}"
    d = 8.5 if i < 2 else -8.5; frame += f"M{p[0] - 6:.1f} {p[1] - 1:.1f}L{p[0]:.1f} {p[1] + d:.1f}L{p[0] + 6:.1f} {p[1] - 1:.1f}"
cells = "".join(f'<rect x="{72 + i * 13}" y="372" width="8" height="5" style="animation-delay:{i * .11:.2f}s"/>' for i in range(22))
open(sys.argv[2], "w").write(f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" role="img" aria-label="Linux on the UMIDIGI A9 Pro">
<style>.bar rect{{fill:{YELLOW};opacity:.22;animation:run 3.2s linear infinite}}@keyframes run{{0%{{opacity:1}}25%,100%{{opacity:.22}}}}@media(prefers-reduced-motion:reduce){{.bar rect{{animation:none}}}}</style>
<defs><clipPath id="plate"><path d="M0 0H{W - 44}L{W} 44V{H}H44L0 {H - 44}Z"/></clipPath>
<clipPath id="map"><polygon points="{points(inner)}"/></clipPath>
<clipPath id="free"><path d="M0 0H{W}V{band[0]}H0ZM0 {band[1]}H{W}V{H}H0Z"/></clipPath>
<linearGradient id="fade"><stop offset=".2" stop-color="#fff" stop-opacity="0"/><stop offset=".85" stop-color="#fff"/></linearGradient><mask id="right"><path fill="url(#fade)" d="M0 0H{W}V{H}H0Z"/></mask></defs>
<g clip-path="url(#plate)"><path fill="{GROUND}" d="M0 0H{W}V{H}H0Z"/>
<path mask="url(#right)" fill="none" stroke="{INK}" stroke-opacity=".2" stroke-width="1.2" d="{lines(0, 0, W, H, 10, lambda x, y: 4.2 * land(x * 1.25 + 300, y * 1.25 + 200, 3))}"/>
<path fill="{YELLOW}" d="M0 0H9V{H - 35}L0 {H - 44}Z"/></g>
<g clip-path="url(#free)"><g clip-path="url(#map)"><path fill="{INK}" d="M{cx - r} 40H{cx + r}V{H}H{cx - r}Z"/>
<path fill="none" stroke="{GROUND}" stroke-width="2" d="{lines(cx - r, 60, cx + r, 400, 5, lambda x, y: 5.2 * land((x - cx) * 2.1 + 540, (y - cy) * 2.1 + 1110, 8.6))}"/></g>
<path fill="none" stroke="{INK}" stroke-width="1.8" d="{frame}"/></g>
<path fill="{INK}" d="{text("A9 PRO", 900, 80, cx, cy + 41, 0, True)}"/><path fill="{INK}" fill-opacity=".85" d="{text("MAINLINE LINUX", 700, 11.5, cx, cy + 60, 7.4, True)}"/>
<path fill="{INK}" d="{text("Linux on the", 800, 70, 68, 158)}{text("UMIDIGI A9 Pro", 800, 70, 68, 236)}"/>
<path fill="{GREY}" d="{text("Mainline Linux 7.3, Debian 13 and a real phone interface,", 500, 21, 72, 288)}{text("on a budget phone from 2020.", 500, 21, 72, 316)}"/>
<g class="bar">{cells}</g>
</svg>
''')
