#!/usr/bin/python3
"""Depot: complete monthly copies of the owner's devices, their storage's wear, and the code behind them. One page, only standard Python (3.14).

  depot.py serve           the page and the monthly copies (127.0.0.1:18094, HTTPS by tailscale serve)
  depot.py copy DEVICE     one copy now, in the terminal
  depot.py code NAME       takes a compressed archive of code from standard input (its first line is JSON: title, device, files, mark)

A copy is a folder: info.json, files.tar.zst and parts/. Raw areas that did not change are the same file on the disk in every copy (hard links)."""
import base64, datetime, gzip, hashlib, http.server, json, os, pathlib, re, secrets, shutil, socket, socketserver, subprocess, sys, tarfile, threading, time, traceback, urllib.parse, urllib.request
from compression import zstd
HERE = pathlib.Path(__file__).resolve().parent; WWW, DATA = HERE / "www", HERE / "data"; CONFIG = json.loads((HERE / "config.json").read_text())        # {"stores", "owner", "hosts", "port"}
STORES = {s["id"]: {**s, "path": pathlib.Path(s["path"]).expanduser()} for s in CONFIG["stores"]}; MAIN = next(iter(STORES)); STORE = STORES[MAIN]["path"]; KEY = HERE / "key"; DAY = 86400; MB = 1 << 20; GB = 1 << 30; KEEP, KEEP_CODE = STORES[MAIN]["keep"], 12
ID = re.compile(r"[a-z0-9][a-z0-9-]{0,30}"); STAMP = re.compile(r"\d{4}-\d\d-\d\d_\d{4}"); lock = threading.RLock(); jobs, seen, joins = {}, {}, {}
KINDS = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".ttf": "font/ttf", ".svg": "image/svg+xml", ".webmanifest": "application/manifest+json"}
SAFE = "default-src 'self'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'"


class Problem(Exception): """Said to the person as it is"""


def load(f, other=None):
    try: return json.loads(f.read_text())
    except (OSError, ValueError): return other
def save(f, d): f.parent.mkdir(parents=True, exist_ok=True); n = f.with_name(f.name + ".new"); n.write_text(json.dumps(d, indent=1)); n.replace(f)


# --- devices ---------------------------------------------------------------------------------------------------------------
def devices(): return load(DATA / "devices.json", {})
def change(id, **what):
    with lock: d = devices(); d[id] = {**d.get(id, {}), **what}; save(DATA / "devices.json", d); return d[id]
def device(id):
    d = devices().get(id)
    if not d: raise Problem("This device is not known")
    return d


def way(a):
    """An address is {"at": "host[:port]", "by": "cable" or "wifi"} or just the host; tried in order, the cable first"""
    a = a if isinstance(a, dict) else {"at": a, "by": "wifi"}; host, _, port = a["at"].rpartition(":") if re.search(r"[^:]:\d+$", a["at"]) else (a["at"], "", ""); return host, port or "22", a["by"]


def ssh(id, words, **more):
    """Runs one of the agent's words on the device, on the first address that answers. Its key is remembered at the first contact."""
    d = device(id); base = ["ssh", "-i", str(KEY), "-o", "IdentitiesOnly=yes", "-o", "BatchMode=yes", "-o", "ConnectTimeout=6", "-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=2", "-o", "StrictHostKeyChecking=accept-new",
                            "-o", f"HostKeyAlias=depot-{id}", "-o", f"UserKnownHostsFile={DATA / 'known_hosts'}", "-o", "Compression=no", "-o", "LogLevel=ERROR"]
    at, when = seen.get(id, {}).get("at", (None, 0))
    if words != "stats" and time.time() - when < 600: return subprocess.Popen([*base, "-p", at[1], f"{d['user']}@{at[0]}", words], stdout=subprocess.PIPE, stdin=subprocess.DEVNULL, **more)
    for a in sorted(map(way, d["addresses"]), key=lambda a: a[2] != "cable"):
        try:
            socket.create_connection(a[:2], 2 if a[2] == "cable" else 6).close()
            r = subprocess.run([*base, "-p", a[1], f"{d['user']}@{a[0]}", "stats"], capture_output=True, text=True, timeout=40)
        except (OSError, subprocess.TimeoutExpired): continue
        if r.returncode == 0: seen[id] = {**seen.get(id, {}), "at": (a, time.time())}; return subprocess.Popen([*base, "-p", a[1], f"{d['user']}@{a[0]}", words], stdout=subprocess.PIPE, stdin=subprocess.DEVNULL, **more) if words != "stats" else r.stdout
        if "HOST IDENTIFICATION" in r.stderr or "Host key verification" in r.stderr: raise Problem("Another device answers at this address, so nothing was copied")
        if "Permission denied" in r.stderr: raise Problem("The device does not accept Depot's key. Run the set-up command on it again")
        seen[id] = {**seen.get(id, {}), "why": r.stderr.strip()[-200:]}
    raise Problem("The device does not answer. Is it on and connected?")


def look(id):
    """Asks how the device is, and keeps one line for the estimates"""
    try: s = json.loads(ssh(id, "stats"))
    except Problem as e: seen[id] = {**seen.get(id, {}), "here": False, "tried": time.time(), "why": str(e)}; raise
    if s.get("rescue"): raise Problem("It is running from its rescue card right now, so no copy is made")
    seen[id] = {"here": True, "tried": time.time(), "at": seen[id]["at"], "by": seen[id]["at"][0][2]}; save(DATA / id / "stats.json", s)
    c = s["chip"]; written = c.get("written", c.get("fs_written")); line = {"t": int(s["time"]), "w": written, "life": c.get("life") or ([c["used"]] if c.get("used") is not None else None), "free": s["space"][0]["free"], "b": (s.get("battery") or {}).get("level")}
    with lock, open(DATA / id / "samples.jsonl", "a") as f: f.write(json.dumps(line) + "\n")
    return s


def outlook(id, s):
    """What is used of the storage's life and how long the rest may last. The chip gives steps of ten percent; the writing is measured."""
    c = s["chip"]; rows = [json.loads(l) for l in (DATA / id / "samples.jsonl").read_text().splitlines()] if (DATA / id / "samples.jsonl").exists() else []; rows = [r for r in rows if r.get("w") is not None and r["t"] > time.time() - 32 * DAY]; days = {}
    for a, b in zip(rows, rows[1:]):                                  # a new file system starts again at a lower number
        if b["w"] >= a["w"]: k = datetime.date.fromtimestamp(b["t"]).isoformat(); days[k] = days.get(k, 0) + b["w"] - a["w"]
    span = (rows[-1]["t"] - rows[0]["t"]) / DAY if len(rows) > 1 else 0; pace = sum(days.values()) / span if span >= 3 else None; out = {"days": days, "span": round(span, 2), "pace": pace, "written": c.get("written", c.get("fs_written")), "size": c["size"]}
    if c.get("life") and max(c["life"]): n = max(c["life"]); out["used"] = [min(100, 10 * (n - 1)), min(100, 10 * n)]
    elif c.get("used") is not None: out["used"] = [min(100, c["used"])] * 2
    if c.get("state"): out["state"] = {1: "normal", 2: "warning", 3: "urgent"}.get(c["state"])
    if pace and out.get("used"):                                   # 1,000 to 3,000 rewrites; the chip itself writes 1.5 to 2.5 times as much as it is told
        low, high = (c["size"] * f / a * (1 - u / 100) / pace / 365 for f, a, u in ((1000, 2.5, out["used"][1]), (3000, 1.5, out["used"][0]))); out["years"] = [round(low, 1), round(high, 1)]
    return out


def there(id):
    """The drive is really mounted: otherwise the copy would land on the system's own disk"""
    m = STORES[id].get("mount")
    try: m and os.listdir(m)                                       # wakes a drive that is mounted on demand
    except OSError: return False
    return not m or any(l.split()[1] == m and l.startswith("/dev/") for l in open("/proc/mounts"))


# --- copies ----------------------------------------------------------------------------------------------------------------
def place(id): return STORE / id
def copies(id):
    out = []
    for f in sorted(place(id).glob("*/info.json"), reverse=True) if place(id).is_dir() else []:
        if STAMP.fullmatch(f.parent.name) and (i := load(f)): card = f.parent / "card.img"; out.append({"on": [t for t, v in STORES.items() if t == MAIN or (v["path"] / id / f.parent.name / "info.json").exists()], **{k: i[k] for k in ("id", "made", "seconds", "size", "stored", "files", "areas", "shared", "system", "keep") if k in i}, "card": card.stat().st_size if card.exists() else 0})
    return out


def say(id, **what):
    with lock: jobs[id] = {**jobs.get(id, {}), **what}


def fetch(id, words, file, what, before=0, total=0):
    """Takes it once more from the start, on whichever way still works, if the connection breaks (the cable was pulled)"""
    try: return fetch_once(id, words, file, what, before, total)
    except Problem as e:
        if str(e) == "Stopped": raise
        print(f"{what}: {e}; trying again", flush=True); seen[id] = {**seen.get(id, {}), "at": (None, 0)}; time.sleep(3); look(id); return fetch_once(id, words, file, what, before, total)


def fetch_once(id, words, file, what, before, total):
    """Writes what the device sends into the file; gives the length and the checksum"""
    p = ssh(id, words, stderr=subprocess.PIPE); errors = []; threading.Thread(target=lambda: errors.extend(p.stderr.read().decode(errors="replace").splitlines()[-8:]), daemon=True).start(); h, n = hashlib.sha256(), 0
    try:
        with open(file, "wb") as f:
            while b := p.stdout.read(MB):
                f.write(b); h.update(b); n += len(b); say(id, done=before + n, total=max(total, before + n))
                if jobs.get(id, {}).get("stop"): raise Problem("Stopped")
            f.flush(); os.fsync(f.fileno())
        if p.wait(60): raise Problem(f"{what} did not come through" + (f": {errors[-1]}" if errors else ""))
        return n, h.hexdigest()
    finally: p.kill()


def unpacked(file, limit=None):
    """Checksum and length of what is inside, read back from the disk"""
    h, n = hashlib.sha256(), 0
    with zstd.open(file, "rb") as f:
        while b := f.read(4 * MB): h.update(b); n += len(b)
    return h.hexdigest(), n


def check_files(file, want):
    """Reads the finished archive back: same bytes as they came, and every file in it readable to the end"""
    h, n, size = hashlib.sha256(), 0, 0
    with open(file, "rb") as f:
        while b := f.read(4 * MB): h.update(b)
    if h.hexdigest() != want: raise Problem("The archive on the disk is not what the device sent")
    with zstd.open(file, "rb") as z, tarfile.open(fileobj=z, mode="r|", bufsize=MB) as t:
        for m in t: n += 1; size += m.size; t.members = []
    return n, size


def mirror(id, name):
    """The same copy on the other drives that are switched on for this device, compared byte by byte. Gives what went wrong."""
    wrong = []; src = place(id) / name
    for t in device(id).get("also", []):
        v = STORES[t]; to = v["path"] / id
        if (to / name / "info.json").exists(): continue
        if not there(t): wrong.append(f"{v['name']} is not connected"); continue
        v["path"].mkdir(parents=True, exist_ok=True); need = sum(f.stat().st_size for f in src.rglob("*") if f.is_file() and f.name != "card.img")
        if shutil.disk_usage(v["path"]).free < need * 1.2 + 20 * GB: wrong.append(f"{v['name']} has too little space"); continue
        say(id, step=f"Copying to {v['name']}", done=0, total=0); to.mkdir(mode=0o700, exist_ok=True); new = to / (name + ".new"); old = [f"--link-dest={p.parent}" for p in sorted(to.glob("*/info.json"), reverse=True)][:4]
        c = ["rsync", "-aH", "--exclude=/card.img", "--exclude=/work", "--delete", *old, f"{src}/", f"{new}/"]
        if subprocess.run(c, capture_output=True).returncode: wrong.append(f"{v['name']} did not take the copy"); continue
        os.sync(); say(id, step=f"Comparing the copy on {v['name']}")
        q = subprocess.run([c[0], "-aHcni", *c[2:5], f"{src}/", f"{new}/"], capture_output=True, text=True)
        if q.returncode or any(l[:1] in "<>c*" for l in q.stdout.splitlines()): wrong.append(f"The copy on {v['name']} is not the same"); shutil.rmtree(new); continue
        new.rename(to / name); all = [f.parent for f in sorted(to.glob("*/info.json"), reverse=True) if STAMP.fullmatch(f.parent.name)]
        for p in [p for p in all if not (load(place(id) / p.name / "info.json") or load(p / "info.json")).get("keep")][v["keep"]:]: shutil.rmtree(p)
    return wrong


def mirror_now(id):
    """After a drive is switched on: the newest copy goes there at once"""
    with lock:
        if jobs.get(id, {}).get("running") or not copies(id): return
        jobs[id] = {"running": True, "step": "Copying to the other drives", "began": time.time(), "done": 0, "total": 0, "kind": "mirror"}
    wrong = ["It stopped halfway"]
    try: wrong = mirror(id, copies(id)[0]["id"])
    finally: say(id, running=False, step=". ".join(wrong) or "Copy finished", error=". ".join(wrong) or None, ended=time.time()); change(id, problem=". ".join(wrong) or None)


def copy(id, why="by hand"):
    """One complete copy"""
    with lock:
        if jobs.get(id, {}).get("running"): raise Problem("A copy is already being made")
        jobs[id] = {"running": True, "step": "Asking the device", "began": time.time(), "done": 0, "total": 0, "kind": "copy"}
    began = time.time(); new = None
    try:
        if not there(MAIN): raise Problem(f"{STORES[MAIN]['name']} is not connected, so there is nowhere to put the copy")
        s = look(id); old = copies(id); last = load(place(id) / old[0]["id"] / "info.json") if old else None; place(id).mkdir(parents=True, exist_ok=True); os.chmod(place(id), 0o700); used = sum(x["used"] for x in s["space"])
        guess = last["archive"]["size"] * used / max(1, last["used"]) if last else used * .6
        if shutil.disk_usage(STORE).free < guess * 1.6 + 20 * GB: raise Problem("There is too little space on the backup drive")
        for left in place(id).glob("*.new"): shutil.rmtree(left)                      # of a copy that was cut off
        name = time.strftime("%Y-%m-%d_%H%M"); new = place(id) / (name + ".new"); (new / "parts").mkdir(parents=True); say(id, step="Checking which start-up areas changed")
        p = ssh(id, "parts"); d = p.stdout.read(); 
        if p.wait(): raise Problem("The device could not read its start-up areas")
        d = json.loads(d); known = {}
        for c in old:
            for a in (load(place(id) / c["id"] / "info.json") or {}).get("parts", []): known.setdefault(a["sha256"], place(id) / c["id"] / "parts" / (a["name"] + ".zst"))
        fresh = [a for a in d["parts"] if not (a["sha256"] in known and known[a["sha256"]].exists())]; stored = 0; say(id, step="Copying the start-up areas", total=int(guess) + sum(a["size"] for a in fresh) // 3)
        for a in d["parts"]:
            f = new / "parts" / (a["name"] + ".zst")
            if a not in fresh: os.link(known[a["sha256"]], f); a["packed"] = f.stat().st_size; continue
            if re.search(r"[^A-Za-z0-9_.-]", a["name"]): raise Problem("An area has an unusable name")
            for attempt in (1, 2):
                n, _ = fetch(id, "part " + a["name"], f, f"The area {a['name']}", before=stored, total=jobs[id]["total"]); sha, size = unpacked(f)
                if (sha, size) == (a["sha256"], a["size"]): break
                if attempt == 2: a["changing"] = True; a["sha256"] = sha                    # in use: this is how it was while it was read
            a["packed"] = n; stored += n
        say(id, step="Copying the system, apps and files", total=stored + int(guess)); n, sha = fetch(id, "files", new / "files.tar.zst", "The files", before=stored, total=stored + int(guess)); stored += n
        say(id, step="Reading the copy back to check it", done=0, total=0); count, size = check_files(new / "files.tar.zst", sha)
        if count < 1000 and last and last["files"] > 5000: raise Problem("The copy holds far too few files")
        save(new / "info.json", {"id": name, "device": id, "name": device(id)["name"], "made": began, "seconds": round(time.time() - began), "why": why, "system": s["system"], "kernel": s["kernel"], "model": s["model"], "used": used, "size": n + sum(a["packed"] for a in d["parts"]), "stored": stored, "files": count,
                                 "areas": len(d["parts"]), "shared": len(d["parts"]) - len(fresh), "archive": {"size": n, "sha256": sha, "unpacked": size}, "parts": d["parts"], "skipped": d["skipped"], "stats": s, "keep": False})
        (new / "HOW-TO.md").write_text((HERE / "how-to.md").read_text())
        for f in new.rglob("*"): f.is_file() and not f.parent.name == "parts" and os.chmod(f, 0o600)
        os.sync(); new.rename(place(id) / name); new = None
        for c in [c for c in copies(id) if not c.get("keep")][KEEP:]: shutil.rmtree(place(id) / c["id"])
        wrong = ". ".join(mirror(id, name)); change(id, problem=wrong or None, tried=time.time(), told=False); say(id, running=False, step=wrong or "Copy finished", ended=time.time(), error=wrong or None)
    except Exception as e:
        text = str(e) if isinstance(e, Problem) else f"Unexpected problem: {type(e).__name__}"; isinstance(e, Problem) or traceback.print_exc(); id in devices() and change(id, problem=text if text != "Stopped" else None, tried=time.time()); say(id, running=False, stop=False, error=None if text == "Stopped" else text, step=text, ended=time.time())
        raise
    finally:
        if new and new.exists(): shutil.rmtree(new, ignore_errors=True)


def card(id, name):
    """Turns a copy into a picture of a bootable card (devices that can start from one)"""
    with lock:
        if jobs.get(id, {}).get("running"): raise Problem("Another job is running")
        jobs[id] = {"running": True, "step": "Making the SD card image", "began": time.time(), "done": 0, "total": 0, "kind": "card"}
    box = f"depot-card-{id}"
    try:
        r = subprocess.run(["docker", "run", "--rm", "--name", box, "--network", "none", "--memory", "2g", "--cpus", "3", "-v", f"{place(id) / name}:/copy", "-v", f"{HERE / 'card'}:/card:ro", "depot-card", "bash", "/card/make.sh", str(os.getuid())], capture_output=True, text=True, timeout=5400)
        if r.returncode: print(r.stderr[-1500:], flush=True); raise Problem("The card image could not be made")
        say(id, running=False, step="Card image finished", ended=time.time(), error=None)
    except (Problem, subprocess.TimeoutExpired) as e: say(id, running=False, error=str(e), step=str(e), ended=time.time())


def due(id, d, now):
    """On the first of every month, at night; later, at any hour, if that did not work out"""
    if not d.get("auto") or jobs.get(id, {}).get("running") or now - (d.get("tried") or 0) < 3600: return False
    last = max((c["made"] for c in copies(id)), default=0); first = datetime.datetime.fromtimestamp(now).replace(day=1, hour=0, minute=0, second=0).timestamp()
    if last >= first: return False
    s = load(DATA / id / "stats.json") or {}; b = s.get("battery"); fine = not b or (b["status"] in ("Charging", "Full", "Not charging") or (b["level"] or 0) >= 50) and (b["temp"] or 0) < 42
    return fine and seen.get(id, {}).get("here") and (time.localtime(now).tm_hour in range(2, 7) or now - first > 2 * DAY)


def tell(text):
    """One message from the house's own bot in Element"""
    try:
        c = json.loads((pathlib.Path.home() / "matrix/fairy_bot.json").read_text())
        urllib.request.urlopen(urllib.request.Request(f"http://127.0.0.1:8008/_matrix/client/v3/rooms/{urllib.parse.quote(c['room'])}/send/m.room.message/depot{time.time_ns()}", data=json.dumps({"msgtype": "m.text", "body": text}).encode(), method="PUT", headers={"Authorization": "Bearer " + c["token"], "Content-Type": "application/json"}), timeout=20).close(); return True
    except (OSError, ValueError, KeyError): return False


def watch():
    while True:
        for id, d in devices().items():
            try:
                if d.get("ready") and not jobs.get(id, {}).get("running"):
                    if time.time() - seen.get(id, {}).get("tried", 0) > 3500: look(id)
                    if due(id, d, time.time()): look(id); copy(id, "monthly")
            except Problem: pass
            except Exception: traceback.print_exc()
            last = max((c["made"] for c in copies(id)), default=d.get("added", time.time()))
            if d.get("auto") and d.get("ready") and time.time() - last > 40 * DAY and not d.get("told"): tell(f"{d['name']} has had no backup for {int((time.time() - last) / DAY)} days. " + (d.get("problem") or "It could not be reached.")) and change(id, told=True)
        time.sleep(300)


# --- code ------------------------------------------------------------------------------------------------------------------
def code_list():
    out = []
    for d in sorted((STORE / "code").iterdir()) if (STORE / "code").is_dir() else []:
        v = sorted((i for f in d.glob("*.json") if (i := load(f))), key=lambda i: -i["made"])
        if v: out.append({"id": d.name, "title": v[0]["title"], "device": v[0].get("device"), "versions": [{k: i[k] for k in ("id", "made", "size", "files")} for i in v]})
    return out


def take_code(name):
    if not ID.fullmatch(name): sys.exit("unusable name")
    head = json.loads(sys.stdin.buffer.readline()); d = STORE / "code" / name; d.mkdir(parents=True, exist_ok=True); os.chmod(d, 0o700); stamp = time.strftime("%Y-%m-%d_%H%M"); f = d / f"{stamp}.tar.zst"; n = f.with_suffix(".new"); h = hashlib.sha256()
    try:
        with open(n, "wb") as o:
            while b := sys.stdin.buffer.read(MB): o.write(b); h.update(b)
            o.flush(); os.fsync(o.fileno())
        count, _ = check_files(n, h.hexdigest())
        if count != head["files"]: raise Problem(f"{count} files arrived, {head['files']} were sent")
        os.chmod(n, 0o600); n.replace(f); save(d / f"{stamp}.json", {"id": stamp, "made": time.time(), "title": head["title"], "device": head.get("device"), "mark": head["mark"], "files": count, "size": f.stat().st_size, "sha256": h.hexdigest()})
    finally: n.unlink(missing_ok=True)
    for old in sorted(d.glob("*.json"), reverse=True)[KEEP_CODE:]: old.with_suffix(".tar.zst").unlink(missing_ok=True); old.unlink()
    for t in (devices().get(head.get("device")) or {}).get("also", []):
        if there(t): to = STORES[t]["path"] / "code" / name; to.mkdir(parents=True, exist_ok=True); os.chmod(to, 0o700); subprocess.run(["rsync", "-a", "--delete", f"{d}/", f"{to}/"], check=True)
    print("kept", stamp)


# --- page ------------------------------------------------------------------------------------------------------------------
def state():
    out = []
    for id, d in devices().items():
        s = load(DATA / id / "stats.json"); out.append({"id": id, **{k: d.get(k) for k in ("name", "auto", "ready", "card", "problem", "also")}, "stats": s, "outlook": outlook(id, s) if s else None, "copies": copies(id), "job": jobs.get(id), "here": seen.get(id, {}).get("here"), "by": seen.get(id, {}).get("by"), "tried": seen.get(id, {}).get("tried")})
    drives = []
    for t, v in STORES.items():
        ok = there(t); u = shutil.disk_usage(v.get("mount") or v["path"].home()) if ok else None; drives.append({"id": t, "name": v["name"], "keep": v["keep"], "here": ok, "free": u and u.free, "total": u and u.total})
    return {"devices": out, "code": code_list(), "drives": drives, "now": time.time()}


def join_script(code):
    """Sets a device up: the agent, and Depot's key, which may run only the agent"""
    d = device(joins[code][0]); agent = base64.encodebytes((HERE / "depot-agent").read_bytes()).decode(); return (HERE / "join.sh").read_text().replace("@USER@", d["user"]).replace("@KEY@", (HERE / "key.pub").read_text().strip()).replace("@AGENT@", agent)


class Page(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass

    def send(self, code, body, kind="application/json", **more):
        b = body if isinstance(body, bytes) else (json.dumps(body) if kind == "application/json" else body).encode()
        if len(b) > 1500 and "gzip" in self.headers.get("Accept-Encoding", "") and "font" not in kind: b = gzip.compress(b, 5); more["Content-Encoding"] = "gzip"
        self.send_response(code)
        for k, v in {"Content-Type": kind, "Content-Length": len(b), "X-Content-Type-Options": "nosniff", "Content-Security-Policy": SAFE, "Referrer-Policy": "no-referrer", "Cache-Control": "no-cache", **more}.items(): self.send_header(k, str(v))
        self.end_headers(); self.command != "HEAD" and self.wfile.write(b)

    def known(self):
        """The copies hold everything, so only the owner's own login gets in; tailscale serve says who is asking and removes a forged name"""
        host = self.headers.get("Host", "").rsplit(":", 1)[0]; origin = self.headers.get("Origin", ""); own = not origin or origin.split("//")[-1].rsplit(":", 1)[0] in CONFIG["hosts"]
        return host in CONFIG["hosts"] and own and secrets.compare_digest(self.headers.get("Tailscale-User-Login", "").encode(), CONFIG["owner"].encode()) and (self.command in ("GET", "HEAD") or self.headers.get("X-Depot") == "1")

    def file(self, f, name):
        size = f.stat().st_size; start = 0; m = re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", ""))
        if m and int(m[1]) < size: start = int(m[1])
        self.send_response(206 if start else 200)
        for k, v in {"Content-Type": "application/octet-stream", "Content-Length": size - start, "Accept-Ranges": "bytes", "Content-Disposition": f'attachment; filename="{name}"', **({"Content-Range": f"bytes {start}-{size - 1}/{size}"} if start else {})}.items(): self.send_header(k, str(v))
        self.end_headers()
        if self.command != "HEAD":
            with open(f, "rb") as r: r.seek(start); shutil.copyfileobj(r, self.wfile, MB)

    def do_GET(self):
        if not self.known(): return self.send(403, "This page belongs to someone else.", "text/plain")
        path = urllib.parse.unquote(self.path.partition("?")[0]); w = path.strip("/").split("/")
        try:
            if path == "/api/state": return self.send(200, state())
            if w[0] == "join" and len(w) == 2: return self.send(200, join_script(w[1]), "text/plain") if w[1] in joins and joins[w[1]][1] > time.time() else self.send(404, "echo 'This set-up command has expired. Make a new one in Depot.'; exit 1\n", "text/plain")
            if w[0] == "get" and len(w) == 4 and ID.fullmatch(w[1]) and ID.fullmatch(w[2]) and STAMP.fullmatch(w[3]) and w[1] == "code" and (f := STORE / "code" / w[2] / f"{w[3]}.tar.zst").exists(): return self.file(f, f"{w[2]}-{w[3]}.tar.zst")
            if w[0] == "get" and len(w) == 4 and ID.fullmatch(w[1]) and STAMP.fullmatch(w[2]) and w[3] in ("files.tar.zst", "card.img") and (f := place(w[1]) / w[2] / w[3]).exists(): return self.file(f, f"{w[1]}-{w[2]}-{w[3]}")
        except Problem as e: return self.send(409, {"error": str(e)})
        except (BrokenPipeError, ConnectionResetError): self.close_connection = True; return
        f = (WWW / ("index.html" if path == "/" else path.lstrip("/"))).resolve()
        if WWW not in f.parents or not f.is_file() or f.suffix not in KINDS: return self.send(404, {"error": "not found"})
        mark = f'"{f.stat().st_mtime_ns:x}"'
        if self.headers.get("If-None-Match") == mark: self.send_response(304); self.send_header("ETag", mark); self.send_header("Content-Length", "0"); return self.end_headers()
        self.send(200, f.read_bytes(), KINDS[f.suffix], ETag=mark)
    do_HEAD = do_GET

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        if not 0 <= n <= 20000: self.close_connection = True; return self.send(400, {"error": "too large"})
        body = self.rfile.read(n)
        if not self.known(): return self.send(403, {"error": "not allowed"})
        try: self.send(200, self.act(self.path.strip("/").removeprefix("api/").split("/"), json.loads(body or b"{}")) or {"ok": True})
        except Problem as e: self.send(409, {"error": str(e)})
        except (ValueError, KeyError, TypeError): self.send(400, {"error": "That was not understood"})

    def act(self, w, b):
        if w == ["add"]:
            name, user, address = (str(b[k]).strip() for k in ("name", "user", "address")); id = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")[:30]
            if not ID.fullmatch(id) or id == "code": raise Problem("The name needs at least one letter or number")
            if not re.fullmatch(r"[a-z_][a-z0-9_.-]{0,31}", user): raise Problem("That is not a user name on a Linux device")
            if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.:-]{0,120}", address): raise Problem("That is not an address")
            if devices().get(id, {}).get("ready"): raise Problem("There is already a device with this name")
            change(id, name=name[:40], user=user, addresses=[address], auto=True, ready=False, added=time.time()); code = secrets.token_urlsafe(16); joins[code] = (id, time.time() + 3600); return {"id": id, "command": f"curl -fsS https://{CONFIG['hosts'][0]}:{CONFIG['port']}/join/{code} | sudo sh"}
        id = w[1]; d = device(id)
        if w[0] == "look": s = look(id); d.get("ready") or change(id, ready=True); return {"stats": s}
        if w[0] == "copy": 
            if jobs.get(id, {}).get("running"): raise Problem("A copy is already being made")
            threading.Thread(target=lambda: quiet(copy, id), daemon=True).start(); time.sleep(.2); return
        if w[0] == "stop": return say(id, stop=True) if jobs.get(id, {}).get("kind") == "copy" else None
        if w[0] == "auto": change(id, auto=bool(b["on"])); return
        if w[0] == "drive":
            t = str(b["drive"]); also = set(d.get("also", []))
            if t == MAIN or t not in STORES: raise Problem("This drive is always used")
            (also.add if b["on"] else also.discard)(t); change(id, also=[x for x in STORES if x in also])               # copies already there stay
            if b["on"]: threading.Thread(target=lambda: quiet(mirror_now, id), daemon=True).start()
            return
        if w[0] == "forget":
            if jobs.get(id, {}).get("running"): raise Problem("A copy is being made right now")
            with lock: all = devices(); all.pop(id); save(DATA / "devices.json", all)
            return                                      # its copies stay on the drive
        if len(w) != 3 or not STAMP.fullmatch(w[2]) or not (f := place(id) / w[2] / "info.json").exists(): raise Problem("This copy does not exist any more")
        if w[0] == "keep": save(f, {**load(f), "keep": bool(b["on"])}); return
        if w[0] == "delete":
            if jobs.get(id, {}).get("running"): raise Problem("Another job is running")
            for t, v in STORES.items():
                p = v["path"] / id / w[2]
                if there(t) and (p / "info.json").exists(): shutil.rmtree(p)
            return
        if w[0] == "card":
            if not d.get("card"): raise Problem("This device cannot start from a card")
            if jobs.get(id, {}).get("running"): raise Problem("Another job is running")
            threading.Thread(target=lambda: quiet(card, id, w[2]), daemon=True).start(); time.sleep(.2); return
        raise ValueError


def quiet(f, *a):
    try: f(*a)
    except Problem: pass
    except Exception: traceback.print_exc()


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer): daemon_threads = True


if __name__ == "__main__":
    os.umask(0o077); word = sys.argv[1:]
    if word[:1] == ["code"]: take_code(word[1])
    elif word[:1] == ["copy"]: copy(word[1])
    elif word == ["serve"]: threading.Thread(target=watch, daemon=True).start(); Server(("127.0.0.1", 18094), Page).serve_forever()
    else: sys.exit(__doc__)
