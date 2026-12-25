"""The shapes of the start animation (boot/bootanim.c), for the pictures in this folder. Needs numpy, contourpy and fontTools."""
import functools, math
import contourpy, numpy as np
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

FONT = None                      # the path of Outfit.ttf, set by the script that draws
INK, GROUND, YELLOW, GREY = "#ecebe6", "#181818", "#fff300", "#8c8c88"


def land(px, py, t):
    x, y = px / 240, py / 240
    a, b = x + .55 * np.sin(1.3 * y + .35 * t) + .25 * np.sin(2.9 * x - .5 * t + 1), y + .5 * np.sin(1.1 * x - .28 * t + 2)
    return .55 * np.sin(1.25 * a + .4 * np.sin(b)) + .45 * np.sin(1.7 * b - .22 * t) + .28 * np.sin(2.3 * a + 1.9 * b + .3 * t) + .12 * np.sin(5.1 * a - 3.3 * b)


def lines(x0, y0, x1, y1, step, height):
    xs, ys = np.arange(x0, x1 + step, step), np.arange(y0, y1 + step, step)
    z = height(*np.meshgrid(xs, ys)); c = contourpy.contour_generator(xs, ys, z)
    return "".join("M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in line) for n in range(math.ceil(z.min()), math.floor(z.max()) + 1) for line in c.lines(n))


@functools.cache
def cut(weight): return instantiateVariableFont(TTFont(FONT), {"wght": weight})


def text(words, weight, size, x, y, gap=0.0, middle=False):
    font = cut(weight); k = size / font["head"].unitsPerEm
    glyphs, cmap, wide = font.getGlyphSet(), font.getBestCmap(), font["hmtx"]
    if middle: x -= (sum(wide[cmap[ord(c)]][0] * k + gap for c in words) - gap) / 2
    pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.1f}")
    for c in words: glyphs[cmap[ord(c)]].draw(TransformPen(pen, (k, 0, 0, -k, x, y))); x += wide[cmap[ord(c)]][0] * k + gap
    return pen.getCommands()


def triangle(cx, cy, r): h = r * math.sqrt(3); return [(cx - r, cy - h * .42), (cx + r, cy - h * .42), (cx, cy + h * .58)]
def points(t): return " ".join(f"{x:.1f},{y:.1f}" for x, y in t)
def between(a, b, k): return a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k



def outline(outer):
    """The broken line around the triangle, with its three hooks."""
    frame = ""
    for i, (a, b) in enumerate(((.12, .16), (.55, .59), (.4, .44))):
        p, q = outer[i], outer[(i + 1) % 3]
        for s, e in ((.03, a - .04), (a, b), (b + .04, .97)): (x0, y0), (x1, y1) = between(p, q, s), between(p, q, e); frame += f"M{x0:.1f} {y0:.1f}L{x1:.1f} {y1:.1f}"
        d = 8.5 if i < 2 else -8.5; frame += f"M{p[0] - 6:.1f} {p[1] - 1:.1f}L{p[0]:.1f} {p[1] + d:.1f}L{p[0] + 6:.1f} {p[1] - 1:.1f}"
    return frame
