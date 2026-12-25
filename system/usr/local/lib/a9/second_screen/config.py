"""Host settings in ~/.config/inkwell/host.json, shared by the watcher, sessions and the widget."""
import json
import os

SIDE_BUTTONS = ("right_click", "middle_click", "pen_button", "eraser", "none")

DEFAULTS = {
    "port": 47160,               # USB: loopback only, reached through adb reverse
    "wireless": True,            # also accept paired tablets over Wi-Fi and Tailscale
    "wireless_port": 47161,      # TLS, every interface; pairing happens over USB first
    "wifi_bitrate_kbps": 12000,  # bitrate used when the tablet is not on USB
    "mode": "extend",            # extend | mirror | window
    "mirror_output": "",         # empty = the first real screen
    "window_uuid": "",
    "window_caption": "",
    "position_anchor": "",       # output the tablet sits next to; empty = where KWin puts it
    "position_side": "right",    # left | right | above | below
    "encoder": "auto",           # auto | nvenc | vaapi | cpu
    "bitrate_kbps": 20000,
    "scale": 1.5,
    "side_button": "",           # right_click | middle_click | pen_button | eraser | none; empty = not chosen yet
    "tablet_models": ["SM-P620", "SM-P625"],
}


def config_path():
    base = os.environ.get("XDG_CONFIG_HOME", os.path.expanduser("~/.config"))
    return os.path.join(base, "inkwell", "host.json")


def load_config():
    cfg = dict(DEFAULTS)
    try:
        with open(config_path()) as f:
            cfg.update(json.load(f))
    except (OSError, ValueError):
        pass
    return cfg


def save_config(change):
    """Merges CHANGE into the saved settings."""
    cfg = {}
    try:
        with open(config_path()) as f:
            cfg = json.load(f)
    except (OSError, ValueError):
        pass
    cfg.update(change)
    os.makedirs(os.path.dirname(config_path()), exist_ok=True)
    tmp = config_path() + ".tmp"
    with open(tmp, "w") as f:
        json.dump(cfg, f, indent=2)
    os.replace(tmp, config_path())
