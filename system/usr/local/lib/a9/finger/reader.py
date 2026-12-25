#!/usr/bin/python3
"""The fingerprint sensor as a service: touches and swipes as before (touch.py), and the interface of fprintd (net.reactivated.Fprint),
so that the lock screen and Settings can use it. Fingers are kept in /var/lib/finger/USER, readable for root only. Adding and
removing is only for root and the Settings app, which asks for the PIN first. Watch() gives the session's user a live picture, which is stored nowhere."""
import ctypes as C, os, pathlib, pwd, signal, struct, sys, threading, time
from multiprocessing.pool import ThreadPool
sys.path.insert(0, str(pathlib.Path(__file__).parent))
import touch, picture
from gi.repository import Gio, GLib

STORE, EMPTY = pathlib.Path("/var/lib/finger"), pathlib.Path("/var/lib/finger/empty.raw")
STAGES, MOST, SAME, LEARN, SHARE = 16, 40, .80, .86, .5      # limits from 2000 comparisons of different fingers, best .79
BASE, DOTS = 0x5a, 4096
SETTINGS = "/usr/lib/denial-apps/settings.own", "/usr/lib/denial-apps/settings.real", "/usr/lib/denial-apps/settings"      # the last one: Denial without this port's changes
FINGERS = [f"{s}-{f}" for s in ("left", "right") for f in ("thumb", "index-finger", "middle-finger", "ring-finger", "little-finger")]
M = C.CDLL(str(pathlib.Path(__file__).parent / "match.so")); M.ready.restype = M.compare.restype = C.c_float
workers = ThreadPool(4)


class Skin:
    """One picture, prepared for comparing."""
    def __init__(self, raw, empty):
        self.raw, self.empty = raw, empty; self.v, self.m = (C.c_float * DOTS)(), (C.c_float * DOTS)(); self.share = M.ready(raw, empty, self.v, self.m); self.angles = None
    def turned(self):
        if not self.angles: self.angles = C.create_string_buffer(M.turned_size()); M.turned(self.v, self.m, self.angles)
        return self.angles
def compare(stored, new):
    """Best score and the share of the sensor that was compared."""
    f = (C.c_float * 4)(); return M.compare(stored.turned(), new.v, new.m, C.c_float(SHARE), f), f[3]


class Fingers:
    """USER/FINGER holds pairs of a picture and the empty sensor of that time."""
    def __init__(self): self.known, self.lock = {}, threading.Lock()
    def of(self, user):
        with self.lock:
            if user not in self.known:
                d = STORE / user; self.known[user] = {}
                for f in FINGERS:
                    try: b = (d / f).read_bytes()
                    except OSError: continue
                    self.known[user][f] = [Skin(b[i:i + DOTS], b[i + DOTS:i + 2 * DOTS]) for i in range(0, len(b) - 2 * DOTS + 1, 2 * DOTS)]
            return self.known[user]
    def keep(self, user, finger, skins):
        d = STORE / user; d.mkdir(mode=0o700, parents=True, exist_ok=True); new = d / (finger + ".new")
        fd = os.open(new, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "wb") as f:
            for s in skins: f.write(s.raw + s.empty)
            f.flush(); os.fsync(f.fileno())
        os.replace(new, d / finger); self.of(user)[finger] = skins
    def drop(self, user, finger): (STORE / user / finger).unlink(missing_ok=True); self.of(user).pop(finger, None)
    def find(self, user, skin, only=None):
        """The finger that matches best: name, score, share."""
        jobs = [(f, s) for f, l in list(self.of(user).items()) if only in (None, "any", f) for s in list(l)]
        if not jobs: return None, 0, 0
        return max((((f, *r)) for (f, _), r in zip(jobs, workers.map(lambda j: compare(j[1], skin), jobs, chunksize=1))), key=lambda r: r[1])
fingers = Fingers()


XML = """<node><interface name="net.reactivated.Fprint.Manager">
<method name="GetDevices"><arg type="ao" direction="out"/></method><method name="GetDefaultDevice"><arg type="o" direction="out"/></method></interface>
<interface name="net.reactivated.Fprint.Device">
<method name="ListEnrolledFingers"><arg type="s" direction="in"/><arg type="as" direction="out"/></method>
<method name="DeleteEnrolledFingers"><arg type="s" direction="in"/></method><method name="DeleteEnrolledFingers2"/>
<method name="DeleteEnrolledFinger"><arg type="s" direction="in"/></method>
<method name="Claim"><arg type="s" direction="in"/></method><method name="Release"/>
<method name="VerifyStart"><arg type="s" direction="in"/></method><method name="VerifyStop"/>
<method name="EnrollStart"><arg type="s" direction="in"/></method><method name="EnrollStop"/>
<signal name="VerifyFingerSelected"><arg type="s"/></signal><signal name="VerifyStatus"><arg type="s"/><arg type="b"/></signal>
<signal name="EnrollStatus"><arg type="s"/><arg type="b"/></signal>
<property name="name" type="s" access="read"/><property name="num-enroll-stages" type="i" access="read"/><property name="scan-type" type="s" access="read"/>
<property name="finger-present" type="b" access="read"/><property name="finger-needed" type="b" access="read"/></interface>
<interface name="local.a9.Finger"><method name="Watch"><arg type="b" name="follow_brightness" direction="in"/><arg type="h" direction="out"/></method></interface></node>"""
MANAGER, DEVICE, IFACE = "/net/reactivated/Fprint/Manager", "/net/reactivated/Fprint/Device/0", "net.reactivated.Fprint.Device"
class Refused(Exception): pass


class Service:
    def __init__(self):
        self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM); self.owner, self.user, self.present = None, None, False
        self.job, self.watch, self.gone = None, None, 0          # job = ("verify" | "enroll", finger, user)
        node = Gio.DBusNodeInfo.new_for_xml(XML); self.wake = os.eventfd(0, os.EFD_NONBLOCK)
        for path, name in ((MANAGER, "net.reactivated.Fprint.Manager"), (DEVICE, IFACE), (DEVICE, "local.a9.Finger")):
            self.bus.register_object(path, node.lookup_interface(name), self.call, self.prop, None)
        Gio.bus_own_name_on_connection(self.bus, "net.reactivated.Fprint", Gio.BusNameOwnerFlags.NONE, None, lambda *_: os._exit(1))
        self.bus.signal_subscribe("org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged", "/org/freedesktop/DBus", None, 0, self.left)
    def left(self, _bus, _s, _p, _i, _n, args):
        name, _, new = args.unpack()
        if name == self.owner and not new: self.free()
    def free(self): self.owner = self.user = None; self.set(None)
    def set(self, job): self.job = job; self.poke()
    def poke(self): os.eventfd_write(self.wake, 1)
    def uid(self, sender): return self.bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetConnectionUnixUser", GLib.Variant("(s)", (sender,)), None, 0, 3000).unpack()[0]
    def who(self, sender, name):
        """Whose fingers: an empty name means the caller; others only for root."""
        uid = self.uid(sender); own = pwd.getpwuid(uid).pw_name; name = name or own
        if name != own and uid != 0: raise Refused("PermissionDenied", "not your fingers")
        try: pwd.getpwnam(name)
        except KeyError: raise Refused("PermissionDenied", "no such user")
        return name
    def root(self, sender):
        """Root, or the Settings app itself, which asks for the PIN first but then speaks as the user."""
        pid = self.bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetConnectionUnixProcessID", GLib.Variant("(s)", (sender,)), None, 0, 3000).unpack()[0]
        try: program = os.readlink(f"/proc/{pid}/exe")
        except OSError: program = ""
        if self.uid(sender) != 0 and not (program in SETTINGS and os.stat(program).st_uid == 0): raise Refused("PermissionDenied", "fingers are managed in Settings")
    def mine(self, sender):
        if self.owner != sender: raise Refused("ClaimDevice" if not self.owner else "AlreadyInUse", "claim the reader first")
    def prop(self, _bus, _sender, _path, _iface, name):
        return {"name": GLib.Variant("s", "Sunwave fingerprint sensor"), "num-enroll-stages": GLib.Variant("i", STAGES), "scan-type": GLib.Variant("s", "press"),
                "finger-present": GLib.Variant("b", self.present), "finger-needed": GLib.Variant("b", bool(self.job))}[name]
    def call(self, _bus, sender, _path, _iface, method, args, ask):
        try: ask.return_value(self.do(sender, method, args.unpack(), ask))
        except Refused as e:
            if e.args[0] != "NoEnrolledPrints": print("refused", method, *e.args, flush=True)
            ask.return_dbus_error("net.reactivated.Fprint.Error." + e.args[0], e.args[1])
        except NotImplementedError: pass                                    # already answered
        except Exception as e: print("call", method, repr(e), flush=True); ask.return_dbus_error("net.reactivated.Fprint.Error.Internal", "internal error")
    def do(self, sender, method, a, ask):
        if method == "GetDevices": return GLib.Variant("(ao)", ([DEVICE],))
        if method == "GetDefaultDevice": return GLib.Variant("(o)", (DEVICE,))
        if method == "ListEnrolledFingers":
            l = [f for f in FINGERS if f in fingers.of(self.who(sender, a[0]))]
            if not l: raise Refused("NoEnrolledPrints", "no fingers yet")
            return GLib.Variant("(as)", (l,))
        if method == "Claim":
            name = self.who(sender, a[0])
            if self.owner and self.owner != sender: raise Refused("AlreadyInUse", "the reader is in use")
            self.owner, self.user = sender, name; return None
        if method == "Watch":
            if self.uid(sender) not in (0, 1000): raise Refused("PermissionDenied", "only for the phone's user")
            r, w = os.pipe(); os.set_blocking(w, False); old, self.watch = self.watch, (w, a[0]); self.poke()
            if old: self.gone = 0
            l = Gio.UnixFDList.new(); at = l.append(r); os.close(r); ask.return_value_with_unix_fd_list(GLib.Variant("(h)", (at,)), l); raise NotImplementedError
        if method == "DeleteEnrolledFingers":
            self.root(sender); name = self.who(sender, a[0]); [fingers.drop(name, f) for f in FINGERS]; return None
        self.mine(sender)
        if method == "Release": self.free()
        elif method == "VerifyStart":
            if self.job: raise Refused("AlreadyInUse", "already busy")
            known = fingers.of(self.user)
            if not known or a[0] not in ("any", "", *known): raise Refused("NoEnrolledPrints", "no such finger")
            self.set(("verify", a[0] or "any", self.user)); self.tell("VerifyFingerSelected", "(s)", (a[0] or "any",))
        elif method == "EnrollStart":
            self.root(sender)
            if self.job: raise Refused("AlreadyInUse", "already busy")
            if a[0] not in FINGERS: raise Refused("InvalidFingername", "unknown finger")
            self.set(("enroll", a[0], self.user))
        elif method in ("VerifyStop", "EnrollStop"):
            if not self.job: raise Refused("NoActionInProgress", "nothing to stop")
            self.set(None)
        elif method in ("DeleteEnrolledFinger", "DeleteEnrolledFingers2"):
            self.root(sender)
            for f in FINGERS if method.endswith("2") else [a[0]]:
                if f in FINGERS: fingers.drop(self.user, f)
        return None
    def tell(self, signal_name, kind, values):
        GLib.idle_add(lambda to=self.owner: self.bus.emit_signal(to, DEVICE, IFACE, signal_name, GLib.Variant(kind, values)) and False)
    def finger(self, on):
        if on != self.present:
            self.present = on; GLib.idle_add(lambda: self.bus.emit_signal(None, DEVICE, "org.freedesktop.DBus.Properties", "PropertiesChanged", GLib.Variant("(sa{sv}as)", (IFACE, {"finger-present": GLib.Variant("b", on)}, []))) and False)


class Sensor:
    """The only thread that talks to the sensor."""
    def __init__(self, service):
        self.s, self.empty, self.base = service, None, None; self.collected = []; self.enrolling = None; self.refused = 0
    def shot(self, base=BASE, high=0): return picture.shot(base, 64, high)
    def fresh(self):
        """Base for touches, and a new picture of the empty sensor when it really looks empty."""
        self.base = touch.fresh()
        try: old = EMPTY.read_bytes()
        except OSError: old = None
        b = self.shot(); same = old and len(old) == DOTS and abs(picture.bright(b) - picture.bright(old)) < 25 and sum(abs(x - y) for x, y in zip(b, old)) / DOTS < 30 and Skin(b, old).share == 0
        if same or not old: self.empty = b; EMPTY.write_bytes(b); EMPTY.chmod(0o600)
        else: self.empty = old
    def run(self):
        while True:
            try: self.fresh(); self.loop()
            except OSError as e: print("sensor:", e, flush=True); time.sleep(1)
    def rest(self, seconds):
        """Sleeps until a touch (True) or until there is something else to do (False)."""
        import select
        if not touch.line.get(touch.ask.TOUCHED): return True
        p = select.poll(); p.register(touch.line.fd, select.POLLIN); p.register(self.s.wake, select.POLLIN)
        for fd, _ in p.poll(1000 * seconds):
            if fd == self.s.wake: os.eventfd_read(fd); return False
            os.read(fd, 48 * 16)
        return not touch.line.get(touch.ask.TOUCHED)
    def loop(self):
        quiet = time.monotonic()
        while True:
            if self.s.watch and not self.s.job: self.show(); touch.start(); touch.surface(); quiet = time.monotonic(); continue
            touch.arm(self.base)
            if not self.rest(300):
                if time.monotonic() - quiet > 290 and not self.s.job:
                    now = touch.surface(); quiet = time.monotonic()                      # follow slow changes, such as warmth
                    if not touch.on(now, self.base): self.base = now
                continue
            quiet = time.monotonic(); job = self.s.job
            if job: self.scan(job)
            else: self.gesture()
    def gesture(self, tell=True, before=0):
        """Follows a touch until the finger is gone: what kind it was."""
        if tell: say(b"1")
        began, looks = time.monotonic() - before, []; touch.idle(); touch.prepare()
        while True:
            now = touch.look(); looks.append((1000 * (time.monotonic() - began), [abs(a - b) for a, b in zip(now, self.base)]))
            if max(looks[-1][1]) < 12: break
            if len(looks) > 40: time.sleep(.02)
            if len(looks) > 400: del looks[:200]
            if time.monotonic() - began > 20: self.fresh(); break                         # not a finger: from now on this is "nothing"
        name, y, x = touch.kind(looks); touch.calm()
        if tell: say({"tap": b"0"}.get(name, name[:1].encode())); print(f"{name} (rows {y:.0f}, columns {x:.0f} ms)", flush=True)
        return name, looks[-1][0]
    def pictures(self, seconds):
        """Steady pictures of a finger, for as long as it stays."""
        end, last = time.monotonic() + seconds, None; dark = picture.bright(self.empty)
        while time.monotonic() < end:
            b = self.shot(); there = picture.bright(b) - dark > 30
            if there and last and sum(abs(x - y) for x, y in zip(b, last)) / DOTS < 5: yield Skin(b, self.empty)
            if not there and last: return
            last = b if there else None
    def lifted(self): touch.idle(); return self.gesture(tell=False)
    def scan(self, job):
        what, finger, user = job; self.s.finger(True)
        try: self.verify(finger, user) if what == "verify" else self.enroll(finger, user)
        finally: self.s.finger(False)
    def verify(self, finger, user):
        t = time.monotonic(); best = (None, 0, 0); tries = 0; skin = None
        for skin in self.pictures(.9):
            if not self.s.job: break
            if skin.share < .35: continue
            tries += 1; best = max(best, fingers.find(user, skin, finger), key=lambda r: r[1])
            if best[1] >= SAME or tries == 4: break
        took = round(1000 * (time.monotonic() - t)); print(f"verify: score {best[1]:.2f}, {tries} pictures, {took} ms", flush=True)
        if best[1] >= SAME:
            if self.s.job: self.s.tell("VerifyStatus", "(sb)", ("verify-match", True)); self.s.job = None
            self.lifted(); known = fingers.of(user).get(best[0])
            # A clear match that shows new skin at the edge is remembered, so that recognising gets better with use
            if known and best[1] >= LEARN and best[2] < .62 and len(known) < MOST and skin.share > .7: fingers.keep(user, best[0], known + [skin])
            return
        name, _ = self.lifted()
        if not self.s.job: return
        if tries: self.s.tell("VerifyStatus", "(sb)", ("verify-no-match", True)); self.s.job = None
        elif name in ("left", "right"): say(b"1"); say(name[:1].encode())                  # music on the lock screen
        else: self.s.tell("VerifyStatus", "(sb)", ("verify-retry-scan", False))
    def enroll(self, finger, user):
        if self.enrolling != self.s.job: self.enrolling, self.collected, self.refused = self.s.job, [], 0
        def tell(status, done=False):
            print("enroll:", status, len(self.collected), flush=True)
            if self.s.job: self.s.tell("EnrollStatus", "(sb)", (status, done))
            if done: self.s.job = self.enrolling = None
        skin = next((s for s in self.pictures(1.2) if s.share > .6), None)
        if not skin: tell("enroll-retry-scan")
        elif not self.collected and fingers.find(user, skin)[1] >= SAME: tell("enroll-duplicate", True)
        else:
            # The same spot twice teaches nothing: asks to shift, but at most twice in a row
            if self.refused < 2 and any(s > .9 and share > .72 for s, share in workers.map(lambda k: compare(k, skin), self.collected)): self.refused += 1; tell("enroll-finger-not-centered")
            else:
                self.refused = 0; self.collected.append(skin)
                if len(self.collected) < STAGES: tell("enroll-stage-passed")
                else: fingers.keep(user, finger, self.collected); tell("enroll-completed", True)
        self.lifted()
    def show(self):
        """Live pictures into the pipe: 'F9', brightness base, gain, the empty sensor or not, 4096 dots. Ends when nobody reads any more."""
        w, follow = self.s.watch; base, high, missed = BASE, 0, 0; touch.start(); print("live picture on", flush=True)
        os.set_blocking(w, False)
        import fcntl; fcntl.fcntl(w, 1031, 65536)
        try:
            def send(kind, b):
                """All of a picture or nothing, so that the reading side never loses its place."""
                d = struct.pack("<2sBBI", b"F9", base, high, kind) + b; n = os.write(w, d); end = time.monotonic() + 5
                while n < len(d):
                    try: n += os.write(w, d[n:])
                    except BlockingIOError:
                        if time.monotonic() > end: raise BrokenPipeError
                        time.sleep(.01)
            send(1, self.empty)
            while self.s.watch and self.s.watch[0] == w and not self.s.job:
                b = self.shot(base, high)
                try: send(0, b); missed = 0
                except BlockingIOError:
                    missed += 1; time.sleep(.05)
                    if missed > 100: break                                                # nobody has looked for five seconds
                if follow:
                    m = sorted(b)[DOTS // 2]
                    if m < 60: base = max(0x20, base - (6 if m < 20 else 2))
                    elif m > 190: base = min(0x90, base + (6 if m > 235 else 2))
        except BrokenPipeError: pass
        if not (self.s.job and self.s.watch and self.s.watch[0] == w): 
            if self.s.watch and self.s.watch[0] == w: self.s.watch = None
            os.close(w)
        print("live picture off", flush=True)


def say(byte):
    """To the side button's program, which knows the actions. Nothing happens when it is not running."""
    try: fd = os.open("/run/finger", os.O_WRONLY | os.O_NONBLOCK); os.write(fd, byte); os.close(fd)
    except OSError: pass
if __name__ == "__main__":
    signal.signal(signal.SIGPIPE, signal.SIG_IGN); os.umask(0o077); STORE.mkdir(mode=0o700, exist_ok=True)
    os.close(touch.ask.touched.fd); touch.line = touch.ask.Pins([touch.ask.TOUCHED], touch.ask.IN | touch.ask.PULL_DOWN | 1 << 5)
    loop = GLib.MainLoop(); service = Service()
    def work():
        try: Sensor(service).run()
        except BaseException: import traceback; traceback.print_exc()
        os._exit(1)
    threading.Thread(target=work, daemon=True).start()
    GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, lambda: loop.quit()); loop.run(); touch.stop(); os._exit(0)
