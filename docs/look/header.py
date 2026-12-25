"""Draws the narrow header of the documents: header.py OUTFIT.ttf OUT.svg. Needs what shapes.py needs."""
import sys
import shapes
from shapes import *
shapes.FONT, W, H = sys.argv[1], 1280, 440


cx, cy, r = 1010, 208, 176
inner, outer = triangle(cx, cy, r * .86), triangle(cx, cy + 4, r * 1.1)
band = (cy - 12, cy + 64)
frame = outline(outer)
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
