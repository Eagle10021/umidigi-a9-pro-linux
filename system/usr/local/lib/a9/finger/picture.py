#!/usr/bin/python3
"""Takes pictures from the fingerprint sensor, one byte per dot, for reader.py. Alone, for trying the sensor without a finger:
  picture.py FILE     finds the brightness and writes empty pictures, full (64x64) and middle (48x48), with three gains"""
import os, sys, time
KEY = bytes.fromhex("8964b1e2")


def clear(b):
    """The sensor scrambles: a fixed key, and in three of four dots also every earlier dot of the
    lane before, starting afresh every 128 bytes."""
    lanes = [[], [], [], []]
    for n in range(0, len(b), 4):
        if not n & 127: run = [0, 0, 0]
        x = [b[n + i] ^ KEY[i] for i in range(4)]; run[0] ^= x[0]; lanes[0].append(x[0])
        for i in 1, 2, 3:
            v = x[i] ^ run[i - 1]; lanes[i].append(v)
            if i < 3: run[i] ^= v
    o = bytearray(len(b))
    for i in range(4): o[i::4] = bytes(lanes[i])
    return bytes(o)
if __name__ == "__main__" or "touch" in sys.modules:
    import touch
    from touch import hexes, idle, order, registers, talk, why, register
    FULL = hexes("1303060007010801c000c300c43fc500c60fea00e007cd014878410410f0140115f117001b401d534b014a01")
    SMALL = FULL.replace(hexes("c300c43fc500c60f"), hexes("c308c437c502c60d"))


def shot(base, side=64, high=3, low=1):
    """One picture: gain, mode, start, wait for the sensor's word, read, compare its checksum."""
    idle(); registers(hexes("4b01")); registers(bytes([0x06, 1, 0x11, high << 4 | low, 0x84, base, 0x83, 0x80, 0x16, 0])); registers(FULL if side == 64 else SMALL)
    registers(hexes("c201")); end = time.monotonic() + .3; time.sleep(.001)
    while not why() & 1:
        if time.monotonic() > end: raise OSError("the picture does not get ready")
    time.sleep(.003); order(0x26, 1); order(0x26, 0); order(0x22, 1); b = talk(b"\x09\xf6\0", side * side)[3:]; want = talk(b"\x20\xdf\0")[2]
    registers(hexes("4b01"))
    if want != touch.crc(b): raise OSError("the picture arrived damaged")
    return clear(b)
def bright(b): return sum(b) / len(b)
def level(want=128, **how):
    """The base at which the picture is half bright: more base makes it darker."""
    lo, hi = 0, 255
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if bright(shot(mid, **how)) > want: lo = mid
        else: hi = mid
    return hi
def tell(name, b, t=0):
    s = sorted(b); print(f"{name:22} low {s[len(s) // 50]:3} middle {s[len(s) // 2]:3} high {s[-len(s) // 50]:3} mean {bright(b):5.1f} black {b.count(0):4} white {b.count(255):4}  {1000 * t:.0f} ms", flush=True)
if __name__ == "__main__":
    os.close(touch.ask.touched.fd); touch.line = touch.ask.Pins([touch.ask.TOUCHED], touch.ask.IN | touch.ask.PULL_DOWN | 1 << 5)
    try:
        touch.start(); out = open(sys.argv[1], "wb")
        for side in 64, 48:
            for high in 0, 3, 7:
                base = level(side=side, high=high); t = time.monotonic(); b = shot(base, side, high); t = time.monotonic() - t; tell(f"{side} gain {high} base {base:02x}", b, t); out.write(b)
    finally: touch.stop()
