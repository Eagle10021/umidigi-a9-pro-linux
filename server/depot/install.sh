#!/bin/bash
# Sets Depot up for the user who runs this, on a server with Python 3.14 or newer, zstd and Tailscale. Safe to run again.
set -e; cd "$(dirname "$(readlink -f "$0")")"; to=~/depot
python3 -c 'import compression.zstd' 2>/dev/null || { echo "Depot needs Python 3.14 or newer."; exit 1; }
for p in zstd tailscale ssh-keygen; do command -v $p >/dev/null || { echo "Please install $p first."; exit 1; }; done
mkdir -p $to/data $to/www/fonts ~/.config/systemd/user; chmod 700 $to
cp -r www card depot.py depot-agent join.sh how-to.md $to/; cp ../fonts/RobotoFlex.ttf $to/www/fonts/; cp depot.service ~/.config/systemd/user/
[ -e $to/key ] || ssh-keygen -q -t ed25519 -N "" -C depot -f $to/key
[ -e $to/config.json ] || python3 - > $to/config.json <<'P'
import json, subprocess
me = json.loads(subprocess.run(["tailscale", "status", "--self", "--json"], capture_output=True, text=True, check=True).stdout)
json.dump({"owner": me["User"][str(me["Self"]["UserID"])]["LoginName"], "hosts": [me["Self"]["DNSName"].rstrip(".")], "port": 8094,
           "stores": [{"id": "main", "name": "Main drive", "path": "~/depot-copies", "keep": 6}]}, __import__("sys").stdout, indent=1)
P
python3 - $to/config.json <<'P'
import json, pathlib, sys
for s in json.load(open(sys.argv[1]))["stores"]: pathlib.Path(s["path"]).expanduser().mkdir(mode=0o700, parents=True, exist_ok=True)
P
if command -v docker >/dev/null; then docker image inspect depot-card >/dev/null 2>&1 || docker build -q -t depot-card card; else echo "Without Docker everything works but making SD card images."; fi
systemctl --user daemon-reload; systemctl --user enable -q depot; systemctl --user restart depot
tailscale serve --bg --https=8094 http://127.0.0.1:18094 >/dev/null
echo "Ready: https://$(python3 -c "import json;print(json.load(open('$to/config.json'))['hosts'][0])"):8094"
echo "To keep it running while nobody is signed in: sudo loginctl enable-linger $USER"
