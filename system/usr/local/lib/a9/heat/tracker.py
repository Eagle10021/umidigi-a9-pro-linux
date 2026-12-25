"""Where the phone is over a surface, from small pictures of it, and the two maps that grow from that: what it looks like, and how warm it is."""
import numpy as np
COLS, ROWS, SIZE, HALF = 96, 128, 640, 2                    # a picture, the maps' edge, and how many picture dots make one map dot


class Tracker:
    """Compares each picture with a key picture. A new key is taken once the view has moved on, so errors only grow with distance.
    When the view is lost, all keys so far are searched: moving back over a known place is enough to go on."""
    def __init__(self):
        self.window = np.outer(np.hanning(ROWS), np.hanning(COLS)).astype("f4"); fy, fx = np.fft.fftfreq(ROWS)[:, None], np.fft.rfftfreq(COLS)[None]; r = np.hypot(fy, fx)
        self.band = (np.exp(-(r / .11) ** 2) * (1 - np.exp(-(r / .025) ** 2))).astype("f4")          # neither noise nor shadows
        self.Y, self.X = np.ogrid[:ROWS, :COLS]; self.clear()

    def clear(self): self.key, self.at, self.pace, self.keys, self.lost, self.sure, self.turn = None, np.zeros(2), np.zeros(2), [], 0, 0., 0
    def spectrum(self, p): q = p.astype("f4"); q -= q.mean(); return np.fft.rfft2(q * self.window)

    def match(self, s, key, guess=None):
        """The move since a key, and how far that place stands out from the second best."""
        c = s * np.conj(key); c = np.fft.irfft2(c / (np.abs(c) ** .7 + 1e-3) * self.band, (ROWS, COLS)); far = lambda y, x: (np.abs((self.Y - y + ROWS // 2) % ROWS - ROWS // 2), np.abs((self.X - x + COLS // 2) % COLS - COLS // 2)); q = c
        if guess is not None: v, h = far(guess[1], guess[0]); q = c / (1 + (v * v + h * h) / 22 ** 2)               # near where the hand was heading
        y, x = divmod(int(q.argmax()), COLS); v, h = far(y, x); rest = c[np.maximum(v, h) > 7]; sure = float((c[y, x] - rest.max()) / (rest.std() + 1e-9)); top = c[y, x]
        near = lambda a, n: a - n if a > n // 2 else a; part = lambda l, m, h: 0 if l - 2 * m + h >= 0 else max(-.5, min(.5, .5 * (l - h) / (l - 2 * m + h)))
        return np.array((near(x, COLS) + part(c[y, x - 1], top, c[y, (x + 1) % COLS]), near(y, ROWS) + part(c[y - 1, x], top, c[(y + 1) % ROWS, x]))), sure

    def look(self, picture):
        """Tells whether the place is known; at is then the middle of the view, across and down, in picture dots."""
        s = self.spectrum(picture)
        if self.key is None: self.key = (s, np.zeros(2)); self.keys.append(self.key); self.sure = 9.; return True
        move, self.sure = self.match(s, self.key[0], self.key[1] - self.at - self.pace); need = 2.6 if not self.lost else 5.
        if self.sure < need:
            self.lost += 1; self.pace = self.pace * .5
            if self.lost < 3: return False
            for _ in range(min(6, len(self.keys))):                                                 # a few at a time, so that it stays quick
                self.turn = (self.turn + 1) % len(self.keys); key = self.keys[self.turn]; move, self.sure = self.match(s, key[0])
                if self.sure > 8 and max(abs(move) / (COLS, ROWS)) < .4: self.key = key; break
            else: return False
        at = self.key[1] - move; self.pace = at - self.at if not self.lost else np.zeros(2); self.lost, self.at = 0, at
        if max(abs(move) / (COLS, ROWS)) > .15:
            self.key = (s, at.copy()); there = min((float(np.hypot(*(k[1] - at))) for k in self.keys), default=99)
            if there > 22 and len(self.keys) < 400: self.keys.append(self.key)
        return True


class Maps:
    def __init__(self): self.clear()
    def clear(self): self.grey, self.seen, self.heat, self.weight = (np.zeros((SIZE, SIZE), "f4") for _ in range(4)); self.low = self.high = None; self.box = None

    def put(self, a, b, values, weights, at, fade=None):
        """Adds a small picture to a map, its middle at a place, as an average by weight; fade lets old values go."""
        h, w = values.shape; x, y = (int(round(v / HALF)) + SIZE // 2 for v in at); x -= w // 2; y -= h // 2; l, t, r, d = max(0, x), max(0, y), min(SIZE, x + w), min(SIZE, y + h)
        if l >= r or t >= d: return False
        put, cut = np.s_[t:d, l:r], np.s_[t - y:d - y, l - x:r - x]; k = weights[cut]; old = b[put] if fade is None else np.minimum(b[put], fade); total = old + k
        a[put] = (a[put] * old + values[cut] * k) / np.maximum(total, 1e-6); b[put] = total; c = (l, t, r, d); q = self.box; self.box = c if not q else (min(q[0], l), min(q[1], t), max(q[2], r), max(q[3], d)); return True

    EDGE = np.outer(np.hanning(ROWS // HALF + 2)[1:-1], np.hanning(COLS // HALF + 2)[1:-1]).astype("f4") + .02
    def look(self, picture, at): q = picture.astype("f4").reshape(ROWS // HALF, HALF, COLS // HALF, HALF).mean((1, 3)); self.put(self.grey, self.seen, q / max(30., float(q.mean())) * .5, self.EDGE, at, 1.)

    R = 13; BLOB = np.exp(-(np.add.outer(np.arange(-R, R + 1) ** 2, np.arange(-R, R + 1) ** 2)) / (2 * 4.6 ** 2)).astype("f4")
    def warm(self, degrees, at):
        self.put(self.heat, self.weight, np.full_like(self.BLOB, degrees), self.BLOB, at); there = self.heat[self.weight > .3]
        if there.size: self.low, self.high = float(there.min()), float(there.max())


STOPS = [(0, "#1b1036"), (.22, "#5b1a75"), (.45, "#b52a5b"), (.66, "#ec6a2c"), (.85, "#fbc02d"), (1, "#fff8d6")]          # cool to warm; brighter is always warmer
def colours(n=256):
    x = np.linspace(0, 1, n); c = np.array([[int(h[i:i + 2], 16) for i in (1, 3, 5)] for _, h in STOPS], "f4"); return np.stack([np.interp(x, [a for a, _ in STOPS], c[:, i]) for i in range(3)], 1)
TABLE = colours()


def span(m):
    """The scale's ends: at least two degrees apart, so noise does not look like a pattern."""
    if m.low is None: return None
    a, b = m.low, m.high
    if b - a < 2: a, b = (a + b) / 2 - 1, (a + b) / 2 + 1
    return a, b


def paint(m):
    """Both maps as one picture: the surface in dark grey, the heat over it."""
    g = np.repeat(np.clip(m.grey * 150 * np.minimum(1, m.seen * 6), 0, 150)[..., None], 3, 2) + np.array([17, 17, 19], "f4"); s = span(m)
    if s:
        k = np.clip((m.heat - s[0]) / (s[1] - s[0]), 0, 1); a = np.clip((m.weight - .06) * 3.2, 0, .86)[..., None]; g = g * (1 - a) + TABLE[(k * 255).astype("u1")] * a
    return np.clip(g, 0, 255).astype("u1")
