#!/bin/bash
# On the phone, as its user: install.sh SERVER_ADDRESS (the server's Tailscale address). Asks for the key the Studio made.
set -e; [ -n "$1" ] || { sed -n 2p "$0"; exit 1; }; cd "$(dirname "$(readlink -f "$0")")"; mkdir -p ~/.config/systemd/user
read -rsp "Key: " key; echo; [ ${#key} -ge 20 ] || { echo "That is not the key."; exit 1; }
(umask 077; KEY=$key python3 -c 'import json, os, sys; print(json.dumps({"server": sys.argv[1], "key": os.environ["KEY"]}))' "$1" > ~/.config/a9-studio.json)
sudo install -m 755 studio-receive studio-refresh /usr/local/bin/
sed "s/@ADDRESS@/$(tailscale ip -4)/" a9-studio.socket > ~/.config/systemd/user/a9-studio.socket; cp a9-studio@.service ~/.config/systemd/user/
systemctl --user daemon-reload; systemctl --user enable -q a9-studio.socket; systemctl --user restart a9-studio.socket; echo "Ready"
