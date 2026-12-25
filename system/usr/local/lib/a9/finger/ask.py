#!/usr/bin/python3
"""First contact with the fingerprint sensor (Sunwave, SPI) from an ordinary program: powers it, resets it and asks for its
number with the four questions of Android's own kernel driver. The pins are moved by hand, so no driver is needed; wires.so
does that quickly, which pictures need."""
import ctypes, fcntl, os, pathlib, struct, sys, time
IN, OUT, PULL_UP, PULL_DOWN = 1 << 2, 1 << 3, 1 << 8, 1 << 9
MISO, CS, MOSI, CLK, POWER, RESET, TOUCHED = 85, 86, 87, 88, 176, 177, 8
chip = os.open("/dev/gpiochip0", os.O_RDWR)


class Pins:
    def __init__(self, pins, flags, start=0):
        attr = struct.pack("<IIQQ", 2, 0, start, (1 << len(pins)) - 1) if flags & OUT else b""
        config = struct.pack("<QI20x", flags, 1 if attr else 0) + attr.ljust(240, b"\0")
        ask = bytearray(struct.pack("<64I", *pins, *[0] * (64 - len(pins))) + b"fingerprint".ljust(32, b"\0") + config + struct.pack("<II20xi", len(pins), 0, 0))
        fcntl.ioctl(chip, 3 << 30 | len(ask) << 16 | 0xB407, ask)
        self.at, self.fd = {p: 1 << i for i, p in enumerate(pins)}, struct.unpack_from("<i", ask, 588)[0]
    def set(self, **_): raise NotImplementedError
    def put(self, pin, on): fcntl.ioctl(self.fd, 0xC010B40F, struct.pack("<QQ", self.at[pin] if on else 0, self.at[pin]))
    def get(self, pin): return bool(struct.unpack("<QQ", fcntl.ioctl(self.fd, 0xC010B40E, struct.pack("<QQ", 0, self.at[pin])))[0])


out = Pins([CS, MOSI, CLK, POWER, RESET], OUT, 0b00001)
data, touched = Pins([MISO], IN | (PULL_DOWN if "--down" in sys.argv else PULL_UP)), Pins([TOUCHED], IN | PULL_DOWN)
try:
    wires = ctypes.CDLL(str(pathlib.Path(__file__).resolve().parent / "wires.so"))
    if wires.wires_open(): wires = None
except OSError: wires = None


def talk(send, read=0):
    """SPI mode 0, highest bit first. Returns as many bytes as were sent, then those only read."""
    if wires:
        back = ctypes.create_string_buffer(len(send) + read); wires.wires_talk(bytes(send), len(send), back, read); return back.raw
    # Through the kernel, slowly: enough for touches, not for pictures. The next bit goes out together with the falling clock
    cs, mosi, clk, miso = out.at[CS], out.at[MOSI], out.at[CLK], data.at[MISO]
    put = lambda on, which: fcntl.ioctl(out.fd, 0xC010B40F, struct.pack("<QQ", on, which))
    back = []; put(0, cs | clk)
    for byte in bytes(send) + bytes(read):
        got = 0
        for bit in range(7, -1, -1):
            put(mosi if byte >> bit & 1 else 0, mosi | clk); put(clk, clk)
            got = got << 1 | (fcntl.ioctl(data.fd, 0xC010B40E, struct.pack("<QQ", 0, miso))[0] & 1)
        back.append(got)
    put(0, clk); put(cs, cs); return bytes(back)


def reset():
    for level, wait in ((1, .002), (0, .015), (1, .015)): out.put(RESET, level); time.sleep(wait)


ASK = {"53xx": ("659a000420048600000000", 7, b"SunW"), "82xx with name": ("a05f00000000", 2, b"SunW"), "82xx": ("609f2802000000", 5, b"\x82"), "82xx old": ("602802000000", 4, b"\x82")}
if __name__ == "__main__":
    try:
        off = talk(bytes(6)).hex(); out.put(POWER, 1); time.sleep(.02); reset()
        print("without power:", off, " touch line:", touched.get(TOUCHED))
        for name, (send, at, want) in ASK.items():
            reset(); got = talk(bytes.fromhex(send)); print(f"{name:15} {got.hex(' ')}", "<-- answered" if got[at:at + len(want)] == want else "")
        print("touch line:", touched.get(TOUCHED))
    finally: out.put(RESET, 0); out.put(POWER, 0)
