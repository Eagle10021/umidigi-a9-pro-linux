"""Wireless support: pairing secrets, TLS, the laptop's reachable addresses and mDNS.

Wireless connections use TLS with a self-signed certificate. The tablet learns the
certificate fingerprint and a pairing token over USB (a loopback connection through
`adb reverse`), so it only ever talks to this laptop and the laptop only accepts it.
"""
import hashlib
import ipaddress
import json
import os
import secrets
import socket
import ssl
import subprocess
import threading

from .config import config_path

TAILSCALE_NETS = (ipaddress.ip_network("100.64.0.0/10"), ipaddress.ip_network("fd7a:115c:a1e0::/48"))
SKIP_IFACES = ("lo", "docker", "br-", "veth", "virbr", "tailscale", "vnet", "waydroid")


def state_dir():
    return os.path.dirname(config_path())


def _private(path, data, binary=False):
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "wb" if binary else "w") as f:
        f.write(data)


def pairing():
    """Returns {"token", "fingerprint", "cert", "key"}, creating them on first use."""
    d = state_dir()
    os.makedirs(d, exist_ok=True)
    cert, key, tok = (os.path.join(d, n) for n in ("tls-cert.pem", "tls-key.pem", "pairing.json"))
    if not (os.path.exists(cert) and os.path.exists(key)):
        subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
                        "-nodes", "-days", "3650", "-subj", "/CN=Inkwell host", "-keyout", key, "-out", cert],
                       check=True, capture_output=True)
        os.chmod(key, 0o600)
    try:
        with open(tok) as f:
            token = json.load(f)["token"]
    except (OSError, ValueError, KeyError):
        token = secrets.token_urlsafe(32)
        _private(tok, json.dumps({"token": token}))
    with open(cert) as f:
        der = ssl.PEM_cert_to_DER_cert(f.read())
    return {"token": token, "fingerprint": hashlib.sha256(der).hexdigest(), "cert": cert, "key": key}


def reset_pairing():
    """Forgets the token, so every paired tablet has to pair over USB again."""
    try:
        os.remove(os.path.join(state_dir(), "pairing.json"))
    except FileNotFoundError:
        pass


def server_context():
    p = pairing()
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_3
    ctx.num_tickets = 0
    ctx.load_cert_chain(p["cert"], p["key"])
    return ctx


def transport_of(addr):
    """usb | tailscale | wifi, from the peer address of a connection."""
    try:
        ip = ipaddress.ip_address(addr)
    except ValueError:
        return "wifi"
    if ip.is_loopback:
        return "usb"
    if getattr(ip, "ipv4_mapped", None):
        ip = ip.ipv4_mapped
    return "tailscale" if any(ip in n for n in TAILSCALE_NETS) else "wifi"


def allowed_peer(addr):
    """Only local networks and the tailnet may even start a handshake."""
    try:
        ip = ipaddress.ip_address(addr)
    except ValueError:
        return False
    if getattr(ip, "ipv4_mapped", None):
        ip = ip.ipv4_mapped
    return ip.is_private or any(ip in n for n in TAILSCALE_NETS)


def tailscale_self():
    try:
        out = subprocess.run(["tailscale", "status", "--json"], capture_output=True, text=True, timeout=3)
        st = json.loads(out.stdout)
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return None
    if st.get("BackendState") != "Running":
        return None
    me = st.get("Self", {})
    v4 = [a for a in me.get("TailscaleIPs", []) if "." in a]
    if not v4:
        return None
    return {"kind": "tailscale", "addr": v4[0], "name": me.get("DNSName", "").rstrip(".")}


def lan_addresses():
    try:
        out = subprocess.run(["ip", "-j", "-4", "addr", "show", "up"], capture_output=True, text=True, timeout=3)
        ifaces = json.loads(out.stdout)
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return []
    found = []
    for iface in ifaces:
        if iface.get("ifname", "").startswith(SKIP_IFACES):
            continue
        for a in iface.get("addr_info", []):
            if a.get("scope") == "global" and a.get("local"):
                found.append({"kind": "lan", "addr": a["local"]})
    return found


def addresses():
    """Every address the tablet might reach the laptop on, Tailscale first."""
    ts = tailscale_self()
    return ([ts] if ts else []) + lan_addresses()


class TlsChannel:
    """A TLS server connection with a socket-like recv/sendall.

    It drives an SSLObject over memory BIOs under its own lock, so one thread can read
    input while another streams video, which a plain SSLSocket does not allow safely.
    """

    def __init__(self, sock, ctx):
        self.sock = sock
        self.inc, self.out = ssl.MemoryBIO(), ssl.MemoryBIO()
        self.obj = ctx.wrap_bio(self.inc, self.out, server_side=True)
        self.lock = threading.Lock()      # guards the SSL object
        self.wlock = threading.Lock()     # keeps ciphertext in order on the wire

    def handshake(self):
        while True:
            try:
                with self.lock:
                    self.obj.do_handshake()
                self._flush()
                return
            except ssl.SSLWantReadError:
                self._flush()
                data = self.sock.recv(65536)
                if not data:
                    raise ConnectionError("closed during the TLS handshake")
                with self.lock:
                    self.inc.write(data)

    def _flush(self):
        with self.wlock:
            with self.lock:
                data = self.out.read()
            if data:
                self.sock.sendall(data)

    def recv(self, n):
        while True:
            with self.lock:
                try:
                    data = self.obj.read(n)
                except ssl.SSLWantReadError:
                    data = None
                except ssl.SSLZeroReturnError:
                    return b""
                pending = self.out.pending
            if pending:
                self._flush()
            if data is not None:
                return data
            raw = self.sock.recv(65536)
            if not raw:
                return b""
            with self.lock:
                self.inc.write(raw)

    def sendall(self, data):
        with self.wlock:
            with self.lock:
                self.obj.write(data)
                out = self.out.read()
            self.sock.sendall(out)

    def settimeout(self, t):
        self.sock.settimeout(t)

    def setsockopt(self, *a):
        self.sock.setsockopt(*a)

    def shutdown(self, how):
        self.sock.shutdown(how)

    def close(self):
        self.sock.close()


class MdnsAdvert:
    """Announces the wireless port on the local network through Avahi (_inkwell._tcp)."""

    def __init__(self, port, fingerprint):
        self.args = ["avahi-publish-service", "-s", f"Inkwell {fingerprint[:8]}", "_inkwell._tcp", str(port),
                     f"fp={fingerprint[:16]}", f"host={socket.gethostname()}"]
        self.proc = None

    def run_forever(self, log):
        import time
        while True:
            try:
                self.proc = subprocess.Popen(self.args, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
                err = self.proc.stderr.read()
                self.proc.wait()
                if "Established" not in err and err.strip():
                    log("mDNS:", err.strip().splitlines()[-1])
            except OSError as e:
                log("mDNS unavailable:", e)
                return
            time.sleep(30)
