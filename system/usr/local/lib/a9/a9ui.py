"""Shared look and helpers of the phone's own apps."""
import os, pathlib, subprocess, sys, threading
# This GTK version crashes with Denial without the small fix. Only the app itself gets it: other programs crash because of it
FIX = "/usr/local/lib/a9/gtk-dmabuf-fix.so"
if os.environ.get("LD_PRELOAD") != FIX:
    os.execve(sys.executable, [sys.executable, *sys.argv], {**os.environ, "LD_PRELOAD": FIX, "GTK_A11Y": "none"})
del os.environ["LD_PRELOAD"]
import gi
gi.require_version("Gtk", "4.0"); gi.require_version("Adw", "1")
from gi.repository import Adw, Gdk, Gio, GLib, Gtk, Pango

PINK, CRIMSON, BLUE, GREEN, INK, DIM = "#f5d1cf", "#e0526a", "#8cc4f2", "#a8d8b0", "#2a1519", "#c9aeb0"
CSS = f"""
window, .page {{ background: #1c1315; color: #f7e9ea; }}
headerbar {{ background: transparent; box-shadow: none; }}
.big {{ font-size: 34px; font-weight: 700; }}
.dim {{ color: {DIM}; }}
.value {{ font-size: 22px; font-weight: 600; font-feature-settings: "tnum"; }}
.card {{ background: #2b1e21; border-radius: 28px; padding: 18px; box-shadow: none; color: #f7e9ea; }}
.row {{ background: #2b1e21; border-radius: 22px; padding: 14px 18px; box-shadow: none; border: none; color: #f7e9ea; }}
.row:active {{ background: #3a292d; border-radius: 32px; }}
.main {{ background: {PINK}; color: {INK}; border-radius: 36px; padding: 18px 28px; font-size: 18px; font-weight: 700; border: none; box-shadow: none; }}
.main:active {{ border-radius: 18px; }}
.main:disabled {{ opacity: .55; }}
.soft {{ background: #46323a; color: {PINK}; border-radius: 28px; padding: 14px 20px; font-weight: 600; border: none; box-shadow: none; }}
.soft:active, .soft:checked {{ background: {PINK}; color: {INK}; border-radius: 16px; }}
.ok {{ color: {GREEN}; font-weight: 700; }}
.bad {{ color: {CRIMSON}; font-weight: 700; }}
progressbar trough, progressbar progress {{ min-height: 14px; border-radius: 7px; }}
progressbar trough {{ background: #46323a; }}
progressbar progress {{ background: {PINK}; }}
scale trough {{ min-height: 14px; border-radius: 7px; background: #46323a; }}
scale highlight {{ background: {PINK}; border-radius: 7px; }}
scale slider {{ background: {PINK}; min-width: 26px; min-height: 26px; }}
"""


def style():
    Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
    p = Gtk.CssProvider(); p.load_from_string(CSS)
    Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), p, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)


def rgb(c):
    return [int(c[i:i + 2], 16) / 255 for i in (1, 3, 5)]


def label(text="", *classes, wrap=True, align=0.5):
    w = Gtk.Label(label=text, wrap=wrap, xalign=align, justify=Gtk.Justification.CENTER if align == .5 else Gtk.Justification.LEFT)
    if wrap: w.set_wrap_mode(Pango.WrapMode.WORD_CHAR)
    for c in classes: w.add_css_class(c)
    return w


def button(text, run, *classes, toggle=False):
    w = Gtk.ToggleButton(label=text) if toggle else Gtk.Button(label=text)
    for c in classes or ("soft",): w.add_css_class(c)
    w.connect("toggled" if toggle else "clicked", lambda b: run(b.get_active()) if toggle else run())
    return w


def box(*children, gap=14, across=False, even=False, classes=()):
    w = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL if across else Gtk.Orientation.VERTICAL, spacing=gap, homogeneous=even)
    for c in children: w.append(c)
    for c in classes: w.add_css_class(c)
    return w


def later(work, done=None):
    """Runs work beside the window and hands its result to done in the window."""
    def go():
        try: r = work()
        except Exception as e: r = e
        if done: GLib.idle_add(lambda: (done(r), False)[1])
    threading.Thread(target=go, daemon=True).start()


def sh(*command, wait=20):
    r = subprocess.run(command, capture_output=True, text=True, timeout=wait)
    if r.returncode: raise RuntimeError((r.stderr.strip().splitlines() or [f"{command[0]} failed"])[-1])
    return r.stdout.strip()


def iio(name):
    for f in pathlib.Path("/sys/bus/iio/devices").glob("iio:device*/name"):
        if f.read_text().strip() == name: return f.parent


def number(path, default=None):
    try: return float(pathlib.Path(path).read_text())
    except (OSError, ValueError, TypeError): return default
