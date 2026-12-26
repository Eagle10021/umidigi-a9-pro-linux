"""The studio's server: hands out the page, keeps the packs, and passes finished looks on to the phone. Only standard Python."""
import base64, gzip, http.server, io, json, os, pathlib, re, threading, time, urllib.error, urllib.request, zipfile
WWW = pathlib.Path(__file__).resolve().parent / "www"; DATA = pathlib.Path(os.environ.get("DATA", "/data")); PACKS = DATA / "packs"; PACKS.mkdir(parents=True, exist_ok=True)
PHONE, KEY = os.environ["PHONE"], pathlib.Path(os.environ.get("KEY", "/run/key")).read_text().strip(); HOSTS = set(os.environ["HOSTS"].split(","))
KINDS = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".json": "application/json", ".ttf": "font/ttf", ".otf": "font/otf", ".woff2": "font/woff2", ".jpg": "image/jpeg", ".svg": "image/svg+xml", ".webmanifest": "application/manifest+json"}
SAFE = "default-src 'self'; img-src 'self' data: blob:; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'"
lock = threading.Lock(); NAME = re.compile(r"[a-z0-9]{4,24}")


def phone(path, data=None):
    r = urllib.request.Request(PHONE + path, data=data, headers={"X-Key": KEY, "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(r, timeout=20 if data or path.startswith("/scene/") else 5) as a: return a.status, json.load(a)
    except urllib.error.HTTPError as e:
        try: return e.code, json.load(e)
        except ValueError: return e.code, {"error": "The phone gave an unclear answer"}
    except (OSError, ValueError): return 503, {"error": "The phone does not answer. Is it on and in the tailnet?"}


def save(f, b): n = f.with_name(f"{f.name}.{threading.get_ident()}.new"); n.write_bytes(b); n.replace(f)          # two requests at once do not share the half-written file


class Page(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass

    def send(self, code, body, kind="application/json", **more):
        b = json.dumps(body).encode() if kind == "application/json" and not isinstance(body, bytes) else body
        if len(b) > 2000 and "Content-Encoding" not in more and "gzip" in self.headers.get("Accept-Encoding", "") and "zip" not in kind: b = gzip.compress(b, 5); more["Content-Encoding"] = "gzip"
        self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(b)))
        for k, v in {"X-Content-Type-Options": "nosniff", "Content-Security-Policy": SAFE, "Referrer-Policy": "no-referrer", "Cache-Control": "no-cache", **more}.items(): self.send_header(k, v)
        self.end_headers(); self.command != "HEAD" and self.wfile.write(b)

    def known(self):
        """Only this page may talk to the server: right name, and changes only from the page itself."""
        host = self.headers.get("Host", "").rsplit(":", 1)[0]; origin = self.headers.get("Origin", ""); own = not origin or origin.split("//")[-1].rsplit(":", 1)[0] in HOSTS
        return host in HOSTS and own and (self.command in ("GET", "HEAD") or self.headers.get("X-Studio") == "1")

    def body(self, most=16_000_000):
        n = int(self.headers.get("Content-Length", 0))
        if not 0 <= n <= most: self.close_connection = True; raise ValueError("too large")
        return self.rfile.read(n)

    def do_GET(self):
        if not self.known(): return self.send(403, {"error": "not allowed"})
        path = self.path.partition("?")[0]
        if path == "/api/packs": return self.send(200, sorted((json.loads(f.read_text()) for f in PACKS.glob("*.json")), key=lambda p: -p.get("changed", 0)))
        if path == "/api/phone":
            code, d = phone("/apps"); f = DATA / "phone.json"
            if code == 200: save(f, json.dumps(d).encode())
            else: d = json.loads(f.read_text()) if f.exists() else {"apps": []}
            return self.send(200, {**d, "here": code == 200, "seen": f.stat().st_mtime if f.exists() else None})
        if (m := re.fullmatch(r"/api/phone/scene/(wallpaper|keyboard)", path)):
            """The phone's own picture. The last one is kept for when the phone is away."""
            kind, f = m[1], DATA / f"{m[1]}.jpg"; seen = DATA / "phone.json"; want = ((json.loads(seen.read_text()).get("scenes") or {}).get(kind) or {}).get("mark") if seen.exists() else None; note = DATA / f"{kind}.mark"
            with lock: old = note.read_text() if note.exists() and f.exists() else None
            if want and want != old:
                code, d = phone(f"/scene/{kind}")
                if code == 200:
                    with lock: save(f, base64.b64decode(d["data"])); save(note, d["mark"].encode())
            if not want or not f.exists(): return self.send(404, {"error": "no picture"})
            return self.send(200, f.read_bytes(), "image/jpeg", **{"Cache-Control": "private, max-age=86400"})
        f = (WWW / ("index.html" if path == "/" else path.lstrip("/"))).resolve()
        if WWW not in f.parents or not f.is_file() or f.suffix not in KINDS: return self.send(404, {"error": "not found"})
        mark = f'"{f.stat().st_mtime_ns:x}"'
        if self.headers.get("If-None-Match") == mark: self.send_response(304); self.send_header("ETag", mark); self.send_header("Content-Length", "0"); return self.end_headers()
        z = f.with_name(f.name + ".gz"); packed = z.exists() and "gzip" in self.headers.get("Accept-Encoding", ""); self.send(200, (z if packed else f).read_bytes(), KINDS[f.suffix], ETag=mark, **({"Content-Encoding": "gzip"} if packed else {}))
    do_HEAD = do_GET

    def do_PUT(self):
        name = self.path.removeprefix("/api/packs/")
        try:
            b = self.body(3_000_000)
            if not self.known() or not NAME.fullmatch(name): return self.send(403, {"error": "not allowed"})
            d = json.loads(b); d["id"], d["changed"] = name, time.time()
            with lock: save(PACKS / f"{name}.json", json.dumps(d).encode())
            self.send(200, {"ok": True})
        except ValueError as e: self.send(400, {"error": str(e)})

    def do_DELETE(self):
        """A deleted pack moves aside, so a slip can be taken back by hand."""
        name = self.path.removeprefix("/api/packs/"); self.body()
        if not self.known() or not NAME.fullmatch(name): return self.send(403, {"error": "not allowed"})
        old = DATA / "deleted"; old.mkdir(exist_ok=True); f = PACKS / f"{name}.json"
        with lock: f.exists() and f.replace(old / f.name)
        self.send(200, {"ok": True})

    def do_POST(self):
        try: b = self.body()
        except ValueError as e: return self.send(413, {"error": str(e)})
        if not self.known(): return self.send(403, {"error": "not allowed"})
        if self.path == "/api/zip":
            try: d = json.loads(b); name = re.sub(r"[^\w -]", "", d["name"])[:40].strip() or "Icons"; icons = {k: v for k, v in d["icons"].items() if re.fullmatch(r"[A-Za-z0-9][\w.+-]{0,120}", k)}
            except (ValueError, KeyError, AttributeError): return self.send(400, {"error": "unclear"})
            out = io.BytesIO()
            with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
                z.writestr(f"{name}/index.theme", f"[Icon Theme]\nName={name}\nInherits=hicolor\nDirectories=scalable/apps\n\n[scalable/apps]\nSize=128\nMinSize=16\nMaxSize=1024\nType=Scalable\nContext=Applications\n")
                for k, v in icons.items(): z.writestr(f"{name}/scalable/apps/{k}.svg", v)
            return self.send(200, out.getvalue(), "application/zip", **{"Content-Disposition": f'attachment; filename="{name}.zip"'})
        if (m := re.fullmatch(r"/api/phone(/icons|/clock|/keyboard|/picture|/undo)", self.path)): return self.send(*phone(m[1], b))
        self.send(404, {"error": "unknown"})


http.server.ThreadingHTTPServer(("127.0.0.1", int(os.environ.get("PORT", 8000))), Page).serve_forever()
