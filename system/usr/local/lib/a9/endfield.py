"""The look of the phone's newer apps: plates with cut corners, white and yellow on near black, as in the icons and the start animation."""
from a9ui import *
YELLOW, GROUND, PLATE, WHITE, GREY = "#FFF300", "#111113", "#222226", "#ECEBE6", "#8C8C88"


def cut(c, n=14):
    """A plate with its upper right and lower left corner cut off."""
    side = lambda a: f"linear-gradient({a}deg, transparent {n}px, {c} {n + .7}px)"
    return f"background-color: transparent; background-image: {side(45)}, {side(225)}; background-size: 50.5% 100%; background-position: left, right; background-repeat: no-repeat; border-radius: 0; border: none; box-shadow: none;"


LOOK = f"""
window, dialog {{ background: {GROUND}; color: {WHITE}; }} .dim {{ color: {GREY}; }} .value {{ color: {WHITE}; }}
.huge {{ font-size: 46px; font-weight: 800; letter-spacing: -1.5px; }}
.now {{ border-left: 5px solid {YELLOW}; padding: 4px 0 4px 16px; }}
.soft {{ {cut(PLATE)} color: {WHITE}; padding: 0 12px; min-height: 54px; font-weight: 600; }}
.soft:active, .soft:checked {{ {cut(WHITE)} color: {GROUND}; }} .soft:disabled {{ opacity: .45; }}
.main {{ {cut(YELLOW, 18)} color: {GROUND}; min-height: 64px; padding: 0 20px; }} .main:active {{ {cut(WHITE, 18)} }}
.line {{ {cut(PLATE)} color: {WHITE}; padding: 12px 16px; min-height: 52px; font-weight: 500; }} .line:active, .line.here {{ {cut("#3a3a40")} }} .here .value {{ color: {YELLOW}; }}
.small {{ padding: 0 4px; min-height: 48px; min-width: 40px; font-size: 14px; }}
entry {{ background: {PLATE}; color: {WHITE}; border-radius: 0; min-height: 50px; padding: 0 14px; box-shadow: none; outline-color: {YELLOW}; }}
switch:checked {{ background: {YELLOW}; }} switch:checked > slider {{ background: {GROUND}; }}
.soft:focus-visible, .main:focus-visible, .line:focus-visible {{ outline: 2px solid {WHITE}; outline-offset: 2px; }}
"""


def shade(c, a=1.0): r = Gdk.RGBA(); r.red, r.green, r.blue, r.alpha = *rgb(c), a; return r


def dress(css=""):
    style(); p = Gtk.CssProvider(); p.load_from_string(LOOK + css)
    Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), p, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)


def margins(w, n=20, top=0):
    for side in ("start", "end", "bottom"): getattr(w, f"set_margin_{side}")(n)
    w.set_margin_top(top); return w


def picture_button(name, tip, run, *classes):
    b = Gtk.Button(child=Gtk.Image(icon_name=name), tooltip_text=tip); b.connect("clicked", lambda *_: run())
    for c in classes: b.add_css_class(c)
    return b


class Fingers(Gtk.DrawingArea):
    """An area that hears every finger by itself: down(finger, x, y), move(finger, x, y), up(finger, lost). A mouse counts as one."""
    def __init__(self, down, move, up, **more):
        super().__init__(hexpand=True, **more); self.calls, self.there, self.held = (down, move, up), {}, None
        c = Gtk.EventControllerLegacy(); c.connect("event", self.heard); self.add_controller(c)

    def place(self, e):
        ok, x, y = e.get_position(); root = self.get_root()
        ox, oy = root.get_surface_transform(); done, spot = root.compute_point(self, __import__("gi.repository", fromlist=["Graphene"]).Graphene.Point().init(x - ox, y - oy))
        return (spot.x, spot.y) if done else (x, y)

    def heard(self, _, e):
        kind, T, (down, move, up) = e.get_event_type(), Gdk.EventType, self.calls
        if kind in (T.TOUCH_BEGIN, T.TOUCH_UPDATE, T.TOUCH_END, T.TOUCH_CANCEL): one = hash(e.get_event_sequence())
        elif kind in (T.BUTTON_PRESS, T.BUTTON_RELEASE) or kind == T.MOTION_NOTIFY and "mouse" in self.there: one = "mouse"
        else: return False
        if kind in (T.TOUCH_BEGIN, T.BUTTON_PRESS): self.there[one] = 1; down(one, *self.place(e))
        elif one not in self.there: return False
        elif kind in (T.TOUCH_UPDATE, T.MOTION_NOTIFY): move(one, *self.place(e))
        else: del self.there[one]; up(one, kind == T.TOUCH_CANCEL)
        return True
