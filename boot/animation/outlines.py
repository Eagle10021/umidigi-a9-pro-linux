# Writes the lettering of masks.py as outlines for the shell's loading picture: outlines.py FONT OUT.dart NAME [LINE BELOW] (pixels of a 1080 wide screen)
import sys
from PIL import ImageFont
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
CX, CY = 540, 1110
NAME, BELOW = sys.argv[3].upper(), (sys.argv[4] if len(sys.argv) > 4 else "MAINLINE LINUX").upper()


def text(weight, size, words, y, gap, middle):
    font = instantiateVariableFont(TTFont(sys.argv[1]), {"wght": weight}); k = size / font["head"].unitsPerEm
    glyphs, cmap, hmtx = font.getGlyphSet(), font.getBestCmap(), font["hmtx"]
    widths = [hmtx[cmap[ord(c)]][0] * k for c in words]
    if middle:                                       # as masks.py sets it, with its pairs pulled together
        f = ImageFont.truetype(sys.argv[1], int(size * 4)); f.set_variation_by_axes([weight]); long = lambda t: f.getlength(t) / 4
        ends = [long(words[:i + 1]) - w for i, w in enumerate(widths)] + [long(words)]; widths = [b - a for a, b in zip(ends, ends[1:])]
    x = CX - (sum(widths) + gap * (len(words) - 1)) / 2; starts = []
    base = y + (font["hhea"].ascent + font["hhea"].descent) / 2 * k; pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.1f}")
    for c, w in zip(words, widths): starts.append(x); glyphs[cmap[ord(c)]].draw(TransformPen(pen, (k, 0, 0, -k, x, base))); x += w + gap
    return pen.getCommands(), starts, sum(widths)


face = ImageFont.truetype(sys.argv[1], 672); face.set_variation_by_axes([900]); size = 84
while face.getlength(NAME) / 672 * size > 350: size -= 1       # as in masks.py: a long name gets smaller letters
k = size / 84; long = lambda t: face.getlength(t) / 4 * k
name, at, wide = text(900, size * 2, NAME, CY + 52, 0, True); sub, _, _ = text(700, 26, BELOW, CY + 144, 16.8, False)
top, l, cuts = CY + 52 - 58 * k, CX - wide / 2, []             # cut corners in E and L
if NAME[0] == "E": e = l + long("E") * .36; cuts.append([(e, top + 40 * k), (e + 26 * k, top + 40 * k), (e, top + 66 * k)])
for i, c in enumerate(NAME):
    if c == "L": x = l + long(NAME[:i]) + 8 * k; cuts.append([(x - 2, top - 6), (x + 30 * k, top - 6), (x - 2, top + 26 * k)])
cut = "".join("M" + "L".join(f"{x:.1f},{y:.1f}" for x, y in c) + "Z" for c in cuts)
if sys.argv[2].endswith(".svg"):
    open(sys.argv[2], "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="1080" height="2340"><path fill="#ecebe6" d="{name}"/><path fill="#181818" d="{cut}"/><path fill="#ecebe6" d="{sub}"/></svg>')
else:
    open(sys.argv[2], "w").write("/// Lettering of the start animation, made by outlines.py from the font Outfit\n/// (OFL), in pixels of a 1080 wide screen.\nlibrary;\n\n" +
        "".join(f"const {n} =\n" + "\n".join(f"    '{d[i:i + 68]}'" for i in range(0, max(1, len(d)), 68)) + ";\n\n" for n, d in (("startCoverName", name), ("startCoverCuts", cut), ("startCoverMaker", sub))).rstrip() + "\n")
