"""Bluetooth things nearby, and how loud each one is. It only listens."""
from gi.repository import Gio, GLib
PODS = {0x02: "AirPods", 0x0F: "AirPods 2", 0x13: "AirPods 3", 0x19: "AirPods 4", 0x1B: "AirPods 4", 0x0E: "AirPods Pro", 0x14: "AirPods Pro 2", 0x24: "AirPods Pro 2", 0x27: "AirPods Pro 3", 0x0A: "AirPods Max", 0x1F: "AirPods Max"}


def who(path, d):
    """Which thing a call belongs to, what to name it, and whether that is a real name. AirPods change their address, so their kind stands for them."""
    apple = bytes(d.get("ManufacturerData", {}).get(0x4C, b"")); said = {u[4:8] for u in d.get("ServiceData", {})} | {u[4:8] for u in d.get("UUIDs", [])}; name = d.get("Name")
    if apple[:1] == b"\x07" and len(apple) > 4: pod = PODS.get(apple[3], "AirPods or Beats"); return pod, pod, True
    if name: return path, name, True
    if apple[:1] == b"\x12": return path, "Find My tag or AirPods", False
    if apple: return path, "Apple device", False
    if "fe2c" in said: return path, "Headphones or speaker", False
    if "feed" in said or "fd5a" in said: return path, "Tracker tag", False
    if 0x06 in d.get("ManufacturerData", {}): return path, "Windows computer", False
    return path, "Unnamed device", False


class Ear:
    """BlueZ, asked to pass on every call it hears."""
    def __init__(self, tell):
        self.tell, self.known, self.on = tell, {}, False; self.bus = Gio.bus_get_sync(Gio.BusType.SYSTEM); self.bus.signal_subscribe("org.bluez", None, None, None, None, 0, self.changed)
    def ask(self, interface, method, args, done=None):
        def back(bus, r):
            try: bus.call_finish(r); problem = None
            except GLib.Error as e: problem = e.message
            if done: done(problem)
        self.bus.call("org.bluez", "/org/bluez/hci0", interface, method, args, None, 0, 8000, None, back)
    def listen(self, yes, done=None):
        if yes == self.on: return
        self.on = yes
        if not yes: return self.ask("org.bluez.Adapter1", "StopDiscovery", None)
        def failed(problem):
            if problem: self.on = False
            if done: done(problem)
        self.ask("org.bluez.Adapter1", "SetDiscoveryFilter", GLib.Variant("(a{sv})", ({"DuplicateData": GLib.Variant("b", True), "Transport": GLib.Variant("s", "le")},)))
        self.ask("org.bluez.Adapter1", "StartDiscovery", None, failed)
    def power(self, done): self.ask("org.freedesktop.DBus.Properties", "Set", GLib.Variant("(ssv)", ("org.bluez.Adapter1", "Powered", GLib.Variant("b", True))), done)
    def changed(self, bus, sender, path, interface, name, args):
        a = args.unpack()
        if name == "InterfacesAdded" and "org.bluez.Device1" in a[1]: path, new = a[0], a[1]["org.bluez.Device1"]; self.known[path] = dict(new)
        elif name == "InterfacesRemoved": self.known.pop(a[0], None); return
        elif name == "PropertiesChanged" and a[0] == "org.bluez.Device1":
            new = a[1]
            if path not in self.known:
                try: self.known[path] = bus.call_sync("org.bluez", path, "org.freedesktop.DBus.Properties", "GetAll", GLib.Variant("(s)", ("org.bluez.Device1",)), None, 0, 500, None).unpack()[0]
                except GLib.Error: self.known[path] = {}
            self.known[path].update(new)
        else: return
        if "RSSI" in new: self.tell(who(path, self.known[path]), new["RSSI"])
