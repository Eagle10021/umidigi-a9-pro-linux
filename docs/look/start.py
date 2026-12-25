"""Draws how the phone starts, for docs/how-it-works.md: start.py OUTFIT.ttf OUT.svg. Needs what shapes.py needs."""
import sys
import shapes
from shapes import *
shapes.FONT, W, H, PLATE = sys.argv[1], 1280, 470, "#262628"


def plate(x, y, w, h, title, *below, main=False):
    c, ink, dim = 16, GROUND if main else INK, GROUND if main else GREY
    out = f'<path fill="{YELLOW if main else PLATE}" d="M{x} {y}H{x + w - c}L{x + w} {y + c}V{y + h}H{x + c}L{x} {y + h - c}Z"/><path fill="{ink}" d="{text(title, 700, 22, x + 20, y + 38)}"/>'
    return out + "".join(f'<path fill="{dim}" d="{text(l, 500, 15.5, x + 20, y + 64 + 21 * i)}"/>' for i, l in enumerate(below))


def arrow(x0, y0, x1, y1, dashed=False):
    bend = f"M{x0} {y0}H{(x0 + x1) / 2}V{y1}H{x1 - 3}" if y0 != y1 else f"M{x0} {y0}H{x1 - 3}"
    return f'<path fill="none" stroke="{INK}" stroke-width="2"{" stroke-dasharray=\"6 6\"" if dashed else ""} d="{bend}"/><path fill="none" stroke="{INK}" stroke-width="2" d="M{x1 - 10} {y1 - 6}L{x1 - 2} {y1}L{x1 - 10} {y1 + 6}"/>'


note = lambda x, y, *l: "".join(f'<path fill="{GREY}" d="{text(s, 500, 15.5, x, y + 21 * i)}"/>' for i, s in enumerate(l))
open(sys.argv[2], "w").write(f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" role="img" aria-label="The bootloader starts Linux; the first program chooses the phone's own system, or the one on a rescue card; that starts Debian, and Denial opens out of the animation's triangle">
<defs><clipPath id="p"><path d="M0 0H{W - 40}L{W} 40V{H}H40L0 {H - 40}Z"/></clipPath></defs><g clip-path="url(#p)"><path fill="{GROUND}" d="M0 0H{W}V{H}H0Z"/>
<path fill="none" stroke="{INK}" stroke-opacity=".09" stroke-width="1.2" d="{lines(0, 0, W, H, 10, lambda x, y: 4.2 * land(x * 1.2 + 300, y * 1.2 + 200, 3))}"/></g>
{plate(50, 170, 200, 116, "Bootloader", "The phone's own,", "left as it was")}{arrow(256, 228, 300, 228)}
{plate(306, 170, 226, 116, "First program", "boot/init: USB, the", "animation, the choice", main=True)}
{arrow(538, 228, 604, 128)}{arrow(538, 228, 604, 336, True)}
{plate(610, 70, 260, 116, "The phone's system", "Checked first: is it whole,", "and does it take writes?")}
{plate(610, 278, 260, 116, "Rescue card", "The same system,", "on an SD card")}
{note(300, 366, "Volume down held, or the", "phone's own system is missing,", "damaged or read-only")}
{arrow(876, 128, 942, 228)}{arrow(876, 336, 942, 228)}
{plate(948, 170, 280, 116, "Debian and Denial", "The triangle opens onto the", "home screen after 30 seconds")}
</svg>
''')
