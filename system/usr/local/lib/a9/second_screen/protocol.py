"""Wire protocol shared by the host and the Android app.

Every message is a 5-byte header (type u8, payload length u32, little endian)
followed by the payload.
"""
import json
import struct

HEADER = struct.Struct("<BI")

# Host -> tablet
H_HELLO = 1      # JSON: host version, output name
H_CONFIG = 2     # JSON: codec, width, height, encoder
H_FRAME = 3      # u64 pts (microseconds), u8 flags (bit0 = keyframe), then Annex-B access unit
H_STATS = 4      # JSON
H_PONG = 5       # echo of a T_PING payload (round-trip time on the tablet)

# Tablet -> host
T_HELLO = 1      # JSON: width, height, scale, codecs, model, settings
T_PEN = 10       # u8 action, u8 buttons, f32 x, f32 y, f32 pressure, f32 tilt_x, f32 tilt_y
T_TOUCH = 11     # u8 count, then count x (u8 id, f32 x, f32 y)
T_KEYFRAME = 12  # empty: request a keyframe
T_CONTROL = 13   # JSON: settings changes
T_PING = 14      # heartbeat; any payload comes back in H_PONG

PEN = struct.Struct("<BBfffff")
TOUCH_POINT = struct.Struct("<Bff")
FRAME_HEAD = struct.Struct("<QB")

PEN_HOVER, PEN_DOWN, PEN_MOVE, PEN_UP, PEN_LEAVE = range(5)
PEN_BUTTON_SIDE = 1
PEN_BUTTON_ERASER_TIP = 2


def pack(kind, payload=b""):
    return HEADER.pack(kind, len(payload)) + payload


def pack_json(kind, obj):
    return pack(kind, json.dumps(obj, separators=(",", ":")).encode())


def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("peer closed")
        buf += chunk
    return bytes(buf)


def recv_message(sock):
    kind, length = HEADER.unpack(recv_exact(sock, HEADER.size))
    if length > 1 << 20:
        raise ConnectionError("message too large")
    return kind, recv_exact(sock, length) if length else b""
