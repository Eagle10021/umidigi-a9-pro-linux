#!/usr/bin/python3
"""The A9 Pro's fingerprint sensor (Sunwave 8273) as a touch key. Sets it up, learns what "nothing there" looks like and then sleeps
until the sensor itself reports a touch. Only finds out THAT something touches; it never reads a picture of the finger.
  touch.py look 10     print the raw surface values for 10 seconds
  touch.py watch 60    print touches for 60 seconds
  touch.py             tell the side button's program about touches, until stopped"""
import fcntl, os, pathlib, struct, select, signal, sys, time
sys.path.insert(0, str(pathlib.Path(__file__).parent))
import ask
from ask import data, out, touched

hexes = bytes.fromhex
START = hexes("0c0110f115f01d511d521b414100487880138280c000ca00cbffcd01c911e408e509e609e70ee807d302d406d207d50bd605d706d80ad902da01db01dc02dd44f800fa00df1121018a13")
DETECT, POINTS = hexes("13031d530601070108008c03ea00e007cd02"), hexes("0601110084 4c83801600".replace(" ", ""))
OFF = hexes("13031d520600070008008c00ea00e007cd01"), hexes("10f1140015f017011b411d528d00")


CS, MOSI, CLK, MISO = out.at[ask.CS], out.at[ask.MOSI], out.at[ask.CLK], data.at[ask.MISO]


def put(on, which): fcntl.ioctl(out.fd, 0xC010B40F, struct.pack("<QQ", on, which))
def talk(send):
    """SPI mode 0 in as few steps as possible: the next bit goes out together with the falling clock."""
    back = []; put(0, CS | CLK)
    for byte in send:
        got = 0
        for bit in range(7, -1, -1):
            put(MOSI if byte >> bit & 1 else 0, MOSI | CLK); put(CLK, CLK)
            got = got << 1 | (fcntl.ioctl(data.fd, 0xC010B40E, struct.pack("<QQ", 0, MISO))[0] & 1)
        back.append(got)
    put(0, CLK); put(CS, CS); return bytes(back)
def crc(b):
    c = 0
    for x in b:
        c ^= x
        for _ in range(8): c = ((c << 1) ^ 0x31 if c & 128 else c << 1) & 255
    return c
def order(cmd, value):
    """The sensor's way of taking a short order: number, its opposite, value, checksum."""
    m = bytes([cmd, cmd ^ 255, value]); talk(m + bytes([crc(m)]))
def taken(sent):
    """Fresh from a reset the sensor answers with the checksum of what it received, later with an "accepted" flag."""
    got = talk(b"\x21\xde\0\0")
    if got[3] != 1 and got[2] != crc(sent): raise OSError(f"the sensor did not accept a setting: {got.hex(' ')}, not {crc(sent):02x}")
def registers(pairs, area=0x51): order(0x28, 1); order(0x28, 0); m = bytes([area, area ^ 255]) + pairs; talk(m); taken(m)
def register(n): return talk(bytes([0x60, 0x9f, n, 0, 0]))[4]
def state(): return talk(b"\x13\xec\0")[2]
def why(): return talk(b"\x11\xee\0")[2]


def idle():
    for _ in range(20):
        if state() in (2, 3): return                  # 3 = awake after watching
        order(0x08, 0); time.sleep(.005)
    raise OSError("the sensor does not wake up")
def start():
    out.put(ask.POWER, 1); time.sleep(.02); ask.reset(); order(0x08, 0); order(0x07, 0); ask.reset()
    order(0x08, 0)
    if (n := register(2) << 8 | 0) != 0x8200: raise OSError(f"no answer from the sensor ({n:#x})")
    idle(); order(0x8f, 0); order(0x24, 1); time.sleep(.03); idle(); time.sleep(.005)
    registers(START); registers(hexes("182019771a0f")); registers(b"".join(bytes([i, 0]) for i in range(64)), 0x52)
    for v in (1, 0, 1): order(0x17, v)
def prepare(): idle(); registers(DETECT); registers(POINTS); order(0x15, 0)
def look():
    """The six spots, 0-255 each, in about 12 ms: two columns (even, odd), three rows (0-1, 2-3, 4-5)."""
    registers(hexes("1d528d45")); time.sleep(.001); b = talk(b"\x60\x9f\xa0\0" + bytes(12))[4:]; registers(hexes("8b1f"))
    return [(b[i] << 8 | b[i + 1]) >> 6 & 255 for i in range(0, 12, 2)]
def calm():
    for block in OFF: registers(block)
def surface():
    prepare(); v = look(); calm(); return v
def arm(base, amount=12, spots=2):
    """Lets the sensor watch by itself: its line drops when this many spots differ from the base by the amount, in either direction."""
    idle(); order(0x15, 8); registers(DETECT); registers(POINTS); order(0x17, 1)
    registers(bytes([0x85, 10, 0x86, amount, 0x87, spots]) + b"".join(bytes([0xb0 + i, b]) for i, b in enumerate(base)))
    registers(hexes("8b1f")); registers(hexes("10f1140015f017011b411d528d05")); order(0x07, 0); order(0x0a, 0)
def on(now, base, amount=12, spots=2): return sum(abs(a - b) >= amount for a, b in zip(now, base)) >= spots
def wait(seconds):
    """Sleeps, without using the processor, until the line drops. False when nothing happened."""
    end = time.monotonic() + seconds
    while (left := end - time.monotonic()) > 0:
        if not line.get(ask.TOUCHED): return True
        if select.select([line.fd], [], [], min(left, 2))[0]: os.read(line.fd, 48 * 16)
    return False
def stop(): out.put(ask.RESET, 0); out.put(ask.POWER, 0)


def fresh():
    """A new start and a base from a few steady looks."""
    start(); surface(); looks = [surface() for _ in range(4)]; return [sorted(v)[len(v) // 2] for v in zip(*looks)]
def left(looks, spot, amount=12):
    """The moment (ms) at which the finger left a spot, between two looks."""
    for n in range(len(looks) - 2, -1, -1):
        (t, v), (later, w) = looks[n], looks[n + 1]
        if v[spot] >= amount: return t + (later - t) * (v[spot] - amount) / max(1, v[spot] - w[spot])
    return 0
def kind(looks):
    """A tap leaves all spots together, a swipe leaves them one after another. Limits from recorded taps and swipes."""
    if max(max(v) for _, v in looks) < 20: return "tap", 0, 0
    o = [left(looks, i) for i in range(6)]
    y, x = (o[0] + o[1] - o[4] - o[5]) / 2, (o[1] + o[3] + o[5] - o[0] - o[2] - o[4]) / 3
    if abs(x) >= 18: return ("right" if x > 0 else "left"), y, x
    if abs(y) >= 17: return ("down" if y > 0 else "up"), y, x
    return "tap", y, x
def touches(seconds, down, up):
    """Calls down() when something touches and up(kind, row ms, column ms) when it is gone again, for as long as asked."""
    base, end = fresh(), time.monotonic() + seconds
    while (rest := end - time.monotonic()) > 0:
        arm(base)
        if not wait(min(rest, 300)):
            now = surface()                                 # every five quiet minutes: follow slow changes, such as warmth
            if not on(now, base): base = now
            continue
        down(); began, looks = time.monotonic(), []
        prepare()
        while True:
            now = look(); looks.append((1000 * (time.monotonic() - began), [abs(a - b) for a, b in zip(now, base)]))
            if max(looks[-1][1]) < 12: break
            if len(looks) > 40: time.sleep(.02)             # a held finger needs no fast looks
            if len(looks) > 400: del looks[:200]
            if time.monotonic() - began > 20: base = fresh(); break      # not a finger: from now on this is "nothing"
        up(*kind(looks)); calm()


if __name__ == "__main__":
    what, seconds = sys.argv[1] if len(sys.argv) > 1 else "serve", float(sys.argv[2]) if len(sys.argv) > 2 else 1e9
    os.close(ask.touched.fd); line = ask.Pins([ask.TOUCHED], ask.IN | ask.PULL_DOWN | 1 << 5)
    try:
        if what == "look":
            start(); surface(); end = time.monotonic() + seconds
            while time.monotonic() < end: print(f"{time.time() % 1000:7.2f}", *[f"{v:4}" for v in surface()], flush=True); time.sleep(.25)
        elif what == "watch":
            touches(seconds, lambda: print(time.strftime("%X"), "down", flush=True), lambda *what: print(time.strftime("%X"), *what, flush=True)); print("finished")
        else:
            def tell(byte):
                """To the side button's program, which knows the actions. Nothing happens when it is not running."""
                try: fd = os.open("/run/finger", os.O_WRONLY | os.O_NONBLOCK); os.write(fd, byte); os.close(fd)
                except OSError: pass
            signal.signal(signal.SIGTERM, lambda *_: sys.exit())
            touches(seconds, lambda: tell(b"1"), lambda name, y, x: (tell({"tap": b"0"}.get(name, name[:1].encode())), print(f"{name} (rows {y:.0f}, columns {x:.0f} ms)", flush=True)))
    finally: stop()
