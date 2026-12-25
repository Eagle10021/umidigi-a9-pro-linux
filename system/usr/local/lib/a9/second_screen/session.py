"""The phone as an Inkwell computer: a second screen without a panel, shown on the tablet, with its pen and touch.

python3 -m second_screen run            the service
python3 -m second_screen pair           the link that lets a tablet in, as text and as a QR code
python3 -m second_screen on WxH[@FPS]   the second screen by hand, for other viewers; "off" takes it away

The network part, the protocol and the input devices are Inkwell's own files."""
import base64, collections, hmac, json, os, pathlib, signal, socket, struct, subprocess, sys, threading, time

from . import net, protocol as P
from .config import load_config
from .uinput import EV_KEY, Pen, Touch, _Device

SCREEN = pathlib.Path("/sys/module/simpledrm/parameters/second_screen")
PANEL = pathlib.Path("/sys/class/drm/card0-DSI-1/dpms")
OUTPUT, PORT, SENDER = "Virtual-1", 47161, "/usr/local/lib/a9/mirror-send"
MAX_QUEUED, PING_TIMEOUT = 4, 6.0
SIZES = {"small": 960, "medium": 1280, "large": 1600}
current, current_lock = None, threading.Lock()


def say(*text): print(*text, file=sys.stderr, flush=True)


def shown():
    """Whether the desktop draws on the second screen."""
    return (PANEL.parent.parent / "card0-Virtual-1/enabled").read_text().strip() == "enabled"


def awake(): return PANEL.read_text().strip() == "On"


def wake():
    """The desktop only takes a new screen in while it is awake."""
    if awake(): return
    key = _Device("Second screen wake", 0x1C0F, [42], [], direct=False)
    for _ in range(3):
        time.sleep(.6); key.emit([(EV_KEY, 42, 1)]); key.emit([(EV_KEY, 42, 0)])
        end = time.monotonic() + 2
        while not awake() and time.monotonic() < end: time.sleep(.1)
        if awake(): break
    key.close(); time.sleep(.5)


def switch(size):
    if size != "off": wake()
    SCREEN.write_text(size)
    end = time.monotonic() + 6
    while size != "off" and time.monotonic() < end:
        if shown(): time.sleep(1); return True
        time.sleep(.15)
    return size == "off"


class Session:
    def __init__(self, raw):
        self.raw, self.sock = raw, raw
        self.closed, self.lock = threading.Event(), threading.Lock()
        self.queue, self.more, self.skip = collections.deque(), threading.Condition(), False
        self.sender = self.hold = self.pen = self.touch = None
        self.frames = self.bytes = self.dropped = 0
        self.fingers = True

    def send(self, data):
        with self.lock:
            try: self.sock.sendall(data)
            except OSError: self.closed.set()

    def tell(self, kind, thing): self.send(P.pack_json(kind, thing))

    def end(self):
        self.closed.set()
        for action in (lambda: self.raw.shutdown(socket.SHUT_RDWR),):
            try: action()
            except OSError: pass

    def fresh(self):
        if self.sender and self.sender.poll() is None: self.sender.send_signal(signal.SIGUSR1)

    # ---- picture ---------------------------------------------------------------------------
    def capture(self, width):
        """Reads the sender's pictures: size, time, H.264. A slow link loses pictures instead of falling behind."""
        while not self.closed.is_set():
            self.sender = subprocess.Popen([SENDER, str(width), "30", OUTPUT], stdout=subprocess.PIPE)
            read = self.sender.stdout.read
            head = read(12)
            if len(head) == 12:
                size = struct.unpack("<3I", head)[2]
                self.tell(P.H_CONFIG, {"codec": "avc", "width": size >> 16, "height": size & 0xffff, "encoder": "cpu", "reason": "", "mode": "extend"})
                while len(info := read(8)) == 8 and not self.closed.is_set():
                    length, ms = struct.unpack("<2I", info); data = read(length)
                    if len(data) < length: break
                    self.offer(P.FRAME_HEAD.pack(ms * 1000, int(self.starts(data))) + data, self.starts(data))
            self.sender.kill(); self.sender.wait()
            self.closed.wait(.5)

    @staticmethod
    def starts(data): return any(data[i + 3] & 31 in (5, 7) for i in (data.find(b"\0\0\1"),) if i >= 0)

    def offer(self, message, key):
        with self.more:
            if key: self.skip = False
            elif self.skip: self.dropped += 1; return
            elif len(self.queue) >= MAX_QUEUED:
                self.dropped += len(self.queue) + 1; self.queue.clear(); self.skip = True; self.fresh(); return
            self.queue.append(message); self.more.notify()

    def pump(self):
        while not self.closed.is_set():
            with self.more:
                if not self.queue: self.more.wait(.5)
                if not self.queue: continue
                message = self.queue.popleft()
            self.send(P.pack(P.H_FRAME, message)); self.frames += 1; self.bytes += len(message)

    def count(self):
        last = time.monotonic()
        while not self.closed.wait(2):
            now = time.monotonic(); gone, last = now - last, now
            self.tell(P.H_STATS, {"connected": True, "mode": "extend", "encoder": "cpu", "reason": "", "output": OUTPUT, "outputs": [], "error": "",
                                  "fps": round(self.frames / gone, 1), "kbps": round(self.bytes * 8 / 1000 / gone), "dropped": self.dropped})
            self.frames = self.bytes = self.dropped = 0

    # ---- input -----------------------------------------------------------------------------
    def handle_pen(self, payload):
        action, buttons, x, y, pressure, tx, ty = P.PEN.unpack(payload)
        if action == P.PEN_LEAVE: self.pen.update(False, x, y); return
        self.pen.update(True, x, y, pressure, (tx, ty), action in (P.PEN_DOWN, P.PEN_MOVE), bool(buttons & P.PEN_BUTTON_ERASER_TIP), bool(buttons & P.PEN_BUTTON_SIDE))

    def handle_touch(self, payload):
        points = {}
        for i in range(payload[0]):
            name, x, y = P.TOUCH_POINT.unpack_from(payload, 1 + i * P.TOUCH_POINT.size); points[name] = (x, y)
        if self.fingers or not points: self.touch.update(points)

    # ---- one visit -------------------------------------------------------------------------
    def run(self):
        global current
        self.raw.settimeout(10); self.raw.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1); self.raw.setsockopt(socket.IPPROTO_TCP, 25, 128 * 1024)
        self.sock = net.TlsChannel(self.raw, net.server_context()); self.sock.handshake()
        kind, payload = P.recv_message(self.sock)
        if kind != P.T_HELLO: raise ConnectionError("expected hello")
        hello = json.loads(payload); token = str(hello.pop("token", ""))
        if not hmac.compare_digest(token.encode(), net.pairing()["token"].encode()):
            self.tell(P.H_STATS, {"error": "This phone does not know this tablet yet. Open its pairing link again.", "unpaired": True}); raise PermissionError("unpaired tablet")
        with current_lock: before, current = current, self
        if before: before.end(); before.finished.wait(5)
        wide, high = max(320, int(hello["width"])), max(240, int(hello["height"]))
        width = SIZES.get(load_config().get("size"), 1280); height = int(width * high / wide) // 4 * 4
        if height > 1200: raise ConnectionError("this shape does not fit")
        self.fingers = bool(hello.get("settings", {}).get("touch", True))
        say("visitor", hello.get("name"), f"{width}x{height}")
        if not switch(f"{width}x{height}@30"): self.tell(P.H_STATS, {"error": "The second screen did not come up. Is the phone's screen on?"}); raise ConnectionError("no second screen")
        millimetres = float(hello.get("mm_width", 225))
        self.pen, self.touch = Pen(wide, high, millimetres), Touch(wide, high, millimetres)      # udev ties both to the second screen
        pair = net.pairing()
        self.tell(P.H_HELLO, {"version": "phone", "output": OUTPUT, "host_settings": {"mode": "extend"}, "transport": net.transport_of(self.raw.getpeername()[0]),
                              "pair": {"fingerprint": pair["fingerprint"], "port": PORT, "addresses": net.addresses(), "host": name(), "kind": "phone"}})
        for work, *more in ((self.capture, width), (self.pump,), (self.count,)): threading.Thread(target=work, args=more, daemon=True).start()
        self.hold = subprocess.Popen(["systemd-inhibit", "--what=idle", "--who=Second screen", "--why=Someone is watching", "sleep", "infinity"])
        self.raw.settimeout(PING_TIMEOUT)
        while not self.closed.is_set():
            kind, payload = P.recv_message(self.sock)
            if kind == P.T_PEN: self.handle_pen(payload)
            elif kind == P.T_TOUCH and payload: self.handle_touch(payload)
            elif kind == P.T_PING and payload: self.send(P.pack(P.H_PONG, payload))
            elif kind == P.T_KEYFRAME: self.fresh()
            elif kind == P.T_CONTROL: self.fingers = bool(json.loads(payload).get("touch", self.fingers))

    def visit(self):
        global current
        self.finished = threading.Event()
        try: self.run()
        except (OSError, ValueError, KeyError, struct.error, ConnectionError) as error: say("visit over:", error)
        finally:
            self.end()
            if self.sender and self.sender.poll() is None: self.sender.kill()
            if self.hold: self.hold.terminate(); self.hold.wait()
            for device in (self.pen, self.touch):
                if device: device.close()
            with current_lock:
                if current is self: current = None; SCREEN.write_text("off")
            self.raw.close(); self.finished.set()


def name(): return socket.gethostname().split(".")[0].capitalize()


def link():
    pair = net.pairing()
    text = json.dumps({"kind": "phone", "host": name(), "port": PORT, "token": pair["token"], "fingerprint": pair["fingerprint"], "addresses": net.addresses()}, separators=(",", ":"))
    return "inkwell://pair?d=" + base64.urlsafe_b64encode(text.encode()).decode().rstrip("=")


def serve():
    net.pairing(); SCREEN.write_text("off")
    door = socket.create_server(("::", PORT), family=socket.AF_INET6, dualstack_ipv6=True, backlog=8)
    waiting = threading.BoundedSemaphore(6)
    say("ready")
    while True:
        raw, address = door.accept()
        if not net.allowed_peer(address[0]) or not waiting.acquire(blocking=False): raw.close(); continue
        def one(raw=raw):
            try:
                raw.settimeout(5)
                if raw.recv(1, socket.MSG_PEEK): Session(raw).visit()           # the tablet first tries which address answers, and hangs up
                else: raw.close()
            except OSError: raw.close()
            finally: waiting.release()
        threading.Thread(target=one, daemon=True).start()


def main():
    what = sys.argv[1:] or ["help"]
    if what[0] == "run": signal.signal(signal.SIGTERM, lambda *_: (SCREEN.write_text("off"), os._exit(0))); serve()
    elif what[0] == "pair":
        text = link(); print(text)
        try: subprocess.run(["qrencode", "-t", "ANSIUTF8", "-m", "2", text])
        except OSError: pass
    elif what[0] == "on" and len(what) == 2: sys.exit(not switch(what[1]))
    elif what[0] == "off": switch("off")
    else: print(__doc__)
