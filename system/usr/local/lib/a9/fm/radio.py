"""The FM receiver behind /dev/fm: on, off, tuning, signal strength and the text stations send. It counts in 10 kHz: 87.5 MHz is 8750."""
import ctypes as C, fcntl, os

LOW, HIGH = 8750, 10800


class Parm(C.Structure): _fields_ = [("err", C.c_ubyte), ("band", C.c_ubyte), ("space", C.c_ubyte), ("hilo", C.c_ubyte), ("deemphasis", C.c_ubyte), ("freq", C.c_ushort)]
class Quick(C.Structure): _fields_ = [("strength", C.c_int), ("freq", C.c_ushort), ("good", C.c_int)]


class Radio:
    def __init__(self, america=True): self.fd, self.america = os.open("/dev/fm", os.O_RDWR | os.O_CLOEXEC), america

    def ask(self, number, what, size=8):
        fcntl.ioctl(self.fd, 3 << 30 | size << 16 | 0xf5 << 8 | number, what)      # _IOWR, mostly of a pointer
        return what

    def on(self, freq):
        self.ask(0, Parm(0, 1, 1, 0, self.america, freq))       # America softens treble by 75 us, Europe by 50
        self.ask(18, C.c_ushort(1))                             # the stations' text; it stays on while tuning

    def off(self): self.ask(1, C.c_int(0))
    def tune(self, freq): self.ask(2, Parm(0, 1, 1, 0, self.america, freq))
    def strength(self): return self.ask(7, C.c_int(0)).value            # dBm, about -110 (nothing) to -60 (strong)
    def stereo(self): return bool(self.ask(13, C.c_ushort(0)).value)

    def band(self, step, stop=lambda: False):
        """Strength of every channel, quickly and without sound; it ends early when stop() says so."""
        self.ask(45, C.c_int(0), 4)
        try:
            for f in range(LOW, HIGH + 1, step):
                if stop(): return
                q = self.ask(63, Quick(0, f, 0)); yield f, q.strength * 6 / 16, bool(q.good)
        finally: self.ask(46, C.c_int(0), 4)

    def text(self):
        """What the station sent since the last call, or nothing: the driver's struct rds_t."""
        try: return os.read(self.fd, 1024)
        except OSError: return b""

    def close(self): os.close(self.fd)


class Text:
    """Puts a station's text together. Weak signals lose letters, so each place keeps what most of the last copies say."""
    def __init__(self): self.letters, self.side, self.shown, self.names = [""] * 64, None, "", {}

    def name(self):
        """The station's short name, if it keeps to one; many stations send their songs there too, word by word."""
        n = max(self.names, key=self.names.get, default=""); return n if len(self.names) == 1 and self.names[n] > 2 else ""

    def take(self, data):
        if len(data) < 688: return self.shown
        short = data[272:280]
        if all(32 <= c < 127 for c in short) and short.strip(): short = short.decode().strip(); self.names[short] = self.names.get(short, 0) + 1
        side = data[19]                                         # changes whenever a new text begins
        if side != self.side: self.side, self.letters = side, [""] * 64
        copies = [data[290 + 64 * i:354 + 64 * i] for i in range(3)]
        for i in range(64):
            seen = [chr(c[i]) for c in copies if 32 <= c[i] < 127 or c[i] == 13] + [x for x in self.letters[i:i + 1] if x]
            if seen: self.letters[i] = max(seen, key=lambda x: (seen.count(x), -seen.index(x)))
        whole = self.letters[:self.letters.index("\r")] if "\r" in self.letters else self.letters
        text = "".join(x or " " for x in whole); known = [x for x in whole if x]
        if len(known) >= 8 and len(known) >= .9 * len(text.rstrip() or " "): self.shown = " ".join(text.split())
        return self.shown


def stations(values, step):
    """The channels where a station sends: strong neighbours spill over, so only the strongest of a group counts."""
    near = lambda f: max((values[g][0] for g in (f - step, f + step) if g in values), default=-120)
    return sorted(f for f, (s, good) in values.items() if good and s > near(f) - 1.5)
