"""What the phone pretends to be on the cable, beside being a phone: a USB stick, or a keyboard with trackpad and music keys, or a
MIDI instrument. Used by phone-usb, which runs as root. The phone's own USB device is switched off while another shape is on."""
import json, os, pathlib, pwd, stat, subprocess, time
GADGETS = pathlib.Path("/sys/kernel/config/usb_gadget"); SHAPE = GADGETS / "a9shape"
ADDONS = pathlib.Path("/usr/local/lib/a9")
KINDS = ("stick", "keys", "midi")
OWNER = 1000

# A plain keyboard as computers know it before their system has started, so it also works in their setup screens
KEYBOARD = bytes.fromhex("05010906a101050719e029e71500250175019508810295017508810395057501050819012905910295017503910395067508150025650507190029658100c0")
# Trackpad (report 1: buttons, x, y, wheel, sideways) and music keys (report 2: one 16-bit code)
POINTER = bytes.fromhex("05010902a1018501" "0901a100" "05091901290315002501950375018102" "95017505" "8103" "050109300931" "1601f826ff07" "7510" "9502" "8106"
                        "0938" "1581257f" "75089501" "8106" "050c0a3802" "1581257f" "75089501" "8106" "c0c0"
                        "050c0901a1018502" "150026ff03" "19002aff03" "751095018100" "c0")


def text(path, value): path.write_text(str(value) + "\n")
def udc(): return os.listdir("/sys/class/udc")[0]
def used(): return next((g for g in GADGETS.glob("*") if (g / "UDC").read_text().strip()), None)


def addon(name):
    if not pathlib.Path(f"/sys/module/{name}").exists(): subprocess.run(["insmod", str(ADDONS / f"{name}.ko")], check=True)


def picture(path):
    """Only an ordinary file of the phone's owner may become a stick, never a disk of the phone or somebody else's file."""
    p = pathlib.Path(path).resolve(strict=True); s = p.stat(); home = pathlib.Path(pwd.getpwuid(OWNER).pw_dir)
    if not stat.S_ISREG(s.st_mode) or s.st_uid != OWNER or not p.is_relative_to(home): raise ValueError("Only files in your own folders can be a stick")
    if s.st_size < 512: raise ValueError("This file is empty")
    return p


def end():
    """Takes the shape away again. Every part has to go in the reverse order it came."""
    if not SHAPE.exists(): return
    if (SHAPE / "UDC").read_text().strip():
        try: text(SHAPE / "UDC", "")
        except OSError: pass
    for link in (SHAPE / "configs/c.1").glob("*.*"):
        if link.is_symlink(): link.unlink()
    for folder in [*SHAPE.glob("configs/c.1/strings/*"), *SHAPE.glob("configs/*"), *SHAPE.glob("functions/*"), *SHAPE.glob("strings/*"), SHAPE]:
        for _ in range(20):
            try: folder.rmdir(); break
            except FileNotFoundError: break
            except OSError: time.sleep(.1)
    if SHAPE.exists(): raise RuntimeError("The old shape did not go away")


def begin(kind, file=None, writable=False):
    """The own USB device has to be off already."""
    end(); path = picture(file) if kind == "stick" else None
    if kind == "keys": addon("usb_f_hid")
    if kind == "midi":
        if not pathlib.Path("/sys/module/snd_rawmidi").exists(): subprocess.run(["insmod", "/usr/local/lib/a9/snd-rawmidi.ko"], check=True)
        addon("usb_f_midi")
    SHAPE.mkdir()
    try:
        # 0xf055 is the number hobby projects use. Each shape has its own, since computers remember a device by it
        for f, v in (("idVendor", "0xf055"), ("idProduct", f"0x0a9{KINDS.index(kind) + 1}"), ("bcdUSB", "0x0200"), ("bcdDevice", "0x0100")): text(SHAPE / f, v)
        words = SHAPE / "strings/0x409"; words.mkdir(); me = os.uname().nodename.split(".")[0].capitalize()
        for f, v in (("manufacturer", "Linux phone"), ("product", f"{me} " + {"stick": "USB stick", "keys": "keyboard", "midi": "pads"}[kind]), ("serialnumber", f"{me}-{kind}")): text(words / f, v)
        config = SHAPE / "configs/c.1"; config.mkdir(); text(config / "MaxPower", 500)
        for name in {"stick": ["mass_storage.0"], "keys": ["hid.keys", "hid.pointer"], "midi": ["midi.0"]}[kind]:
            f = SHAPE / "functions" / name; f.mkdir()
            if kind == "stick":
                text(f / "stall", 1); lun = f / "lun.0"; text(lun / "removable", 1); text(lun / "ro", 0 if writable else 1); text(lun / "cdrom", 0)
                text(lun / "inquiry_string", f"{'Linux':8}{'phone stick':16}0001"); text(lun / "file", path)
            elif kind == "keys":
                board = name == "hid.keys"
                for a, v in (("protocol", 1 if board else 0), ("subclass", 1 if board else 0), ("report_length", 8)): text(f / a, v)
                (f / "report_desc").write_bytes(KEYBOARD if board else POINTER)
            else: text(f / "id", me); text(f / "in_ports", 1); text(f / "out_ports", 1)
            (config / name).symlink_to(f)
        for _ in range(30):
            try: text(SHAPE / "UDC", udc()); break
            except OSError: time.sleep(.1)
        else: raise RuntimeError("The port is still busy. Try again")
        if kind == "keys":
            nodes = [node(SHAPE / "functions" / n) for n in ("hid.keys", "hid.pointer")]
            for n in nodes: os.chown(n, OWNER, OWNER); os.chmod(n, 0o600)
            return {"keyboard": nodes[0], "pointer": nodes[1]}
        return {}
    except BaseException: end(); raise


def node(function):
    """The device file of a keyboard function; udev may need a moment for it."""
    want = tuple(map(int, (function / "dev").read_text().split(":")))
    for _ in range(30):
        for n in pathlib.Path("/dev").glob("hidg*"):
            d = n.stat().st_rdev
            if (os.major(d), os.minor(d)) == want: return str(n)
        time.sleep(.1)
    raise RuntimeError("The keyboard did not get ready")


def connected(): return used() == SHAPE and pathlib.Path(f"/sys/class/udc/{udc()}/state").read_text().strip() == "configured"
