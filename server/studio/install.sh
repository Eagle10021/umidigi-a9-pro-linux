#!/bin/bash
# Sets the Studio up for the user who runs this: install.sh PHONE_ADDRESS (the phone's Tailscale address). Safe to run again.
set -e; [ -n "$1" ] || { sed -n 2p "$0"; exit 1; }; cd "$(dirname "$(readlink -f "$0")")"; to=~/phone-studio
[ -e www/lib/sharp.json ] || ./get-symbols.sh
umask 077; mkdir -p $to/data $to/www/fonts ~/.config/systemd/user; cp -r www server.py $to/; cp ../fonts/*.?tf $to/www/fonts/; cp studio.service ~/.config/systemd/user/
[ -e $to/key ] || python3 -c 'import secrets; print(secrets.token_urlsafe(32))' > $to/key
name=$(tailscale status --self --json | python3 -c 'import json, sys; print(json.load(sys.stdin)["Self"]["DNSName"].rstrip("."))')
printf 'PHONE=http://%s:47300\nHOSTS=%s\nKEY=%s\nDATA=%s\nPORT=18093\n' "$1" "$name" $to/key $to/data > $to/settings
systemctl --user daemon-reload; systemctl --user enable -q studio; systemctl --user restart studio
tailscale serve --bg --https=8093 http://127.0.0.1:18093 >/dev/null
echo "Ready: https://$name:8093"
echo "Now on the phone: server/studio/phone/install.sh $(tailscale ip -4)"
echo "It asks for the key in $to/key. To keep the Studio running while nobody is signed in: sudo loginctl enable-linger $USER"
