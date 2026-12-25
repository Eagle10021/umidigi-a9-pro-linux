"""Virtual pen tablet and touchscreen through /dev/uinput (no extra modules)."""
import ctypes
import fcntl
import glob
import os
import struct
import subprocess
import time

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
SYN_REPORT = 0
BTN_TOOL_PEN, BTN_TOOL_RUBBER, BTN_TOOL_FINGER = 0x140, 0x141, 0x145
BTN_TOUCH, BTN_STYLUS, BTN_STYLUS2 = 0x14A, 0x14B, 0x14C
BTN_TOOL_DOUBLETAP, BTN_TOOL_TRIPLETAP, BTN_TOOL_QUADTAP = 0x14D, 0x14E, 0x14F
ABS_X, ABS_Y, ABS_PRESSURE, ABS_DISTANCE, ABS_TILT_X, ABS_TILT_Y = 0x00, 0x01, 0x18, 0x19, 0x1A, 0x1B
ABS_MT_SLOT, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID = 0x2F, 0x35, 0x36, 0x39
INPUT_PROP_DIRECT = 0x01
BUS_VIRTUAL = 0x06

UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT, UI_SET_PROPBIT = 0x40045564, 0x40045565, 0x40045567, 0x4004556E
UI_DEV_SETUP, UI_ABS_SETUP = 0x405C5503, 0x401C5504
UI_DEV_CREATE, UI_DEV_DESTROY = 0x5501, 0x5502

VENDOR, PRODUCT_PEN, PRODUCT_TOUCH, PRODUCT_MOUSE = 0x1209, 0x1C01, 0x1C02, 0x1C03
BTN_LEFT, BTN_RIGHT, BTN_MIDDLE = 0x110, 0x111, 0x112
EV_REL, REL_X, REL_Y = 2, 0, 1
UI_SET_RELBIT = 0x40045566
PRESSURE_MAX = 4095
MAX_SLOTS = 10


def _ui_get_sysname(length):
    return 0x80000000 | (length << 16) | (ord("U") << 8) | 44


class _Device:
    def __init__(self, name, product, keys, axes, direct=True, rels=()):
        self.fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, UI_SET_EVBIT, EV_KEY)
        if axes:
            fcntl.ioctl(self.fd, UI_SET_EVBIT, EV_ABS)
        if rels:
            fcntl.ioctl(self.fd, UI_SET_EVBIT, EV_REL)
            for code in rels:
                fcntl.ioctl(self.fd, UI_SET_RELBIT, code)
        for key in keys:
            fcntl.ioctl(self.fd, UI_SET_KEYBIT, key)
        if direct:
            fcntl.ioctl(self.fd, UI_SET_PROPBIT, INPUT_PROP_DIRECT)
        for code, lo, hi, res in axes:
            fcntl.ioctl(self.fd, UI_SET_ABSBIT, code)
            fcntl.ioctl(self.fd, UI_ABS_SETUP, struct.pack("<HxxIiiiii", code, 0, lo, hi, 0, 0, res))
        setup = struct.pack("<HHHH80sI", BUS_VIRTUAL, VENDOR, product, 1, name.encode()[:79], 0)
        fcntl.ioctl(self.fd, UI_DEV_SETUP, setup)
        fcntl.ioctl(self.fd, UI_DEV_CREATE)
        buf = ctypes.create_string_buffer(64)
        fcntl.ioctl(self.fd, _ui_get_sysname(64), buf)
        self.sysname = buf.value.decode()
        self.name = name

    def event_node(self, timeout=2.0):
        """Returns the eventN name of this device once udev has created it."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            nodes = glob.glob(f"/sys/devices/virtual/input/{self.sysname}/event*")
            if nodes:
                return os.path.basename(nodes[0])
            time.sleep(0.05)
        return None

    def map_to_output(self, output_name, timeout=3.0):
        """Asks KWin to confine this device to one output; returns True on success."""
        node = self.event_node()
        if not node:
            return False
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            res = subprocess.run(
                ["busctl", "--user", "set-property", "org.kde.KWin",
                 f"/org/kde/KWin/InputDevice/{node}", "org.kde.KWin.InputDevice",
                 "outputName", "s", output_name],
                capture_output=True)
            if res.returncode == 0:
                return True
            time.sleep(0.1)
        return False

    def emit(self, events):
        data = b"".join(struct.pack("<qqHHi", 0, 0, t, c, v) for t, c, v in events)
        data += struct.pack("<qqHHi", 0, 0, EV_SYN, SYN_REPORT, 0)
        try:
            os.write(self.fd, data)
        except BlockingIOError:
            pass

    def close(self):
        if self.fd is not None:
            try:
                fcntl.ioctl(self.fd, UI_DEV_DESTROY)
            finally:
                os.close(self.fd)
                self.fd = None


class Pen(_Device):
    """Absolute pen with pressure, tilt, hover, eraser and two barrel buttons."""

    def __init__(self, width, height, mm_width):
        self.xmax, self.ymax = width * 10, height * 10
        res = max(1, round(self.xmax / mm_width))
        super().__init__(
            "Inkwell Pen", PRODUCT_PEN,
            [BTN_TOOL_PEN, BTN_TOOL_RUBBER, BTN_TOUCH, BTN_STYLUS, BTN_STYLUS2],
            [(ABS_X, 0, self.xmax, res), (ABS_Y, 0, self.ymax, res),
             (ABS_PRESSURE, 0, PRESSURE_MAX, 0), (ABS_DISTANCE, 0, 1, 0),
             (ABS_TILT_X, -90, 90, 57), (ABS_TILT_Y, -90, 90, 57)])
        self.tool = None
        self.state = {}

    def update(self, in_range, x, y, pressure=0.0, tilt=(0.0, 0.0), touching=False,
               eraser=False, stylus=False, stylus2=False):
        events = []
        tool = (BTN_TOOL_RUBBER if eraser else BTN_TOOL_PEN) if in_range else None
        if tool != self.tool:
            if self.tool is not None:
                # A tool change needs a clean lift so libinput sees proximity out, then in.
                events += [(EV_KEY, BTN_TOUCH, 0), (EV_ABS, ABS_PRESSURE, 0), (EV_KEY, self.tool, 0)]
                self.emit(events)
                events = []
                self.state = {}
            self.tool = tool
            if tool is not None:
                events.append((EV_KEY, tool, 1))
        if tool is None:
            if events:
                self.emit(events)
            return
        want = {
            ABS_X: int(min(max(x, 0.0), 1.0) * self.xmax),
            ABS_Y: int(min(max(y, 0.0), 1.0) * self.ymax),
            ABS_PRESSURE: int(min(max(pressure, 0.0), 1.0) * PRESSURE_MAX) if touching else 0,
            ABS_DISTANCE: 0 if touching else 1,
            ABS_TILT_X: int(max(-90, min(90, tilt[0]))),
            ABS_TILT_Y: int(max(-90, min(90, tilt[1]))),
        }
        keys = {BTN_TOUCH: int(touching), BTN_STYLUS: int(stylus), BTN_STYLUS2: int(stylus2)}
        for code, value in want.items():
            if self.state.get(("a", code)) != value:
                events.append((EV_ABS, code, value))
                self.state[("a", code)] = value
        for code, value in keys.items():
            if self.state.get(("k", code), 0) != value:
                events.append((EV_KEY, code, value))
                self.state[("k", code)] = value
        if events:
            self.emit(events)


class Touch(_Device):
    """Multitouch screen (protocol B) for scrolling, pinching and taps."""

    def __init__(self, width, height, mm_width):
        self.xmax, self.ymax = width * 10, height * 10
        res = max(1, round(self.xmax / mm_width))
        super().__init__(
            "Inkwell Touch", PRODUCT_TOUCH,
            [BTN_TOUCH, BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP, BTN_TOOL_TRIPLETAP, BTN_TOOL_QUADTAP],
            [(ABS_X, 0, self.xmax, res), (ABS_Y, 0, self.ymax, res),
             (ABS_MT_SLOT, 0, MAX_SLOTS - 1, 0), (ABS_MT_TRACKING_ID, 0, 65535, 0),
             (ABS_MT_POSITION_X, 0, self.xmax, res), (ABS_MT_POSITION_Y, 0, self.ymax, res)])
        self.slots = {}          # pointer id -> slot
        self.next_tracking = 1
        self.tool_keys = 0

    def update(self, points):
        """points: {pointer_id: (x, y)} for every finger currently down."""
        events = []
        for pid in [p for p in self.slots if p not in points]:
            events += [(EV_ABS, ABS_MT_SLOT, self.slots.pop(pid)), (EV_ABS, ABS_MT_TRACKING_ID, -1)]
        for pid, (x, y) in points.items():
            if pid not in self.slots:
                free = next((s for s in range(MAX_SLOTS) if s not in self.slots.values()), None)
                if free is None:
                    continue
                self.slots[pid] = free
                events += [(EV_ABS, ABS_MT_SLOT, free), (EV_ABS, ABS_MT_TRACKING_ID, self.next_tracking)]
                self.next_tracking = self.next_tracking % 65535 + 1
            else:
                events.append((EV_ABS, ABS_MT_SLOT, self.slots[pid]))
            px = int(min(max(x, 0.0), 1.0) * self.xmax)
            py = int(min(max(y, 0.0), 1.0) * self.ymax)
            events += [(EV_ABS, ABS_MT_POSITION_X, px), (EV_ABS, ABS_MT_POSITION_Y, py)]
        if points:
            first = self.slots[next(iter(points))] if next(iter(points)) in self.slots else None
            if first is not None:
                x, y = next(iter(points.values()))
                events += [(EV_ABS, ABS_X, int(x * self.xmax)), (EV_ABS, ABS_Y, int(y * self.ymax))]
        count = len(self.slots)
        tools = {BTN_TOUCH: count > 0, BTN_TOOL_FINGER: count == 1, BTN_TOOL_DOUBLETAP: count == 2,
                 BTN_TOOL_TRIPLETAP: count == 3, BTN_TOOL_QUADTAP: count >= 4}
        mask = sum(1 << i for i, v in enumerate(tools.values()) if v)
        if mask != self.tool_keys:
            for i, (code, value) in enumerate(tools.items()):
                if bool(self.tool_keys & (1 << i)) != value:
                    events.append((EV_KEY, code, int(value)))
            self.tool_keys = mask
        if events:
            self.emit(events)


class Pointer(_Device):
    """Absolute pointer for side-button clicks, moved to the pen before a button is pressed.

    Wayland gives the pen its own cursor, so a mouse without a position would click wherever
    the laptop's mouse or trackpad last left the pointer.
    """

    RANGE = 65535

    def __init__(self):
        super().__init__("Inkwell Pen Buttons", PRODUCT_MOUSE, [BTN_LEFT, BTN_RIGHT, BTN_MIDDLE],
                         [(ABS_X, 0, self.RANGE, 0), (ABS_Y, 0, self.RANGE, 0)], direct=False)
        self.down = set()

    def move(self, x, y):
        """Puts the pointer at x, y (0..1 across the whole desktop)."""
        px = int(min(max(x, 0.0), 1.0) * self.RANGE)
        py = int(min(max(y, 0.0), 1.0) * self.RANGE)
        # The kernel drops unchanged axis values, even if another mouse has moved the pointer
        # since, so a one-step nudge comes first to make the position count.
        self.emit([(EV_ABS, ABS_X, px - 1 if px else 1), (EV_ABS, ABS_Y, py)])
        self.emit([(EV_ABS, ABS_X, px), (EV_ABS, ABS_Y, py)])

    def set(self, button, pressed):
        if pressed == (button in self.down):
            return
        (self.down.add if pressed else self.down.discard)(button)
        self.emit([(EV_KEY, button, int(pressed))])

    def release_all(self):
        for button in list(self.down):
            self.set(button, False)
