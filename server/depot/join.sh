#!/bin/sh
# Sets this device up for Depot, the backup page: a small program that can only read, and a key that may run nothing but that program.
set -e
[ "$(id -u)" = 0 ] || { echo "Run this with sudo."; exit 1; }
user='@USER@'; key='@KEY@'; home=$(getent passwd "$user" | cut -d: -f6)
[ -n "$home" ] || { echo "There is no user called $user here."; exit 1; }
need=; for p in python3 tar zstd; do command -v $p >/dev/null || need="$need $p"; done
if [ -n "$need" ]; then
    if command -v apt-get >/dev/null; then apt-get install -y $need; elif command -v pacman >/dev/null; then pacman -S --needed --noconfirm $(echo $need | sed 's/python3/python/'); elif command -v dnf >/dev/null; then dnf install -y $need; else echo "Please install:$need"; exit 1; fi
fi
base64 -d >/usr/local/sbin/depot-agent.new <<'AGENT'
@AGENT@
AGENT
chmod 755 /usr/local/sbin/depot-agent.new; mv /usr/local/sbin/depot-agent.new /usr/local/sbin/depot-agent
echo "$user ALL=(root) NOPASSWD: /usr/local/sbin/depot-agent" >/etc/sudoers.d/depot.new; chmod 440 /etc/sudoers.d/depot.new
visudo -cqf /etc/sudoers.d/depot.new && mv /etc/sudoers.d/depot.new /etc/sudoers.d/depot || { rm -f /etc/sudoers.d/depot.new; echo "The permission could not be set."; exit 1; }
[ -d "$home/.ssh" ] || install -d -m 700 -o "$user" -g "$(id -gn "$user")" "$home/.ssh"
f=$home/.ssh/authorized_keys; [ -e "$f" ] || install -m 600 -o "$user" -g "$(id -gn "$user")" /dev/null "$f"
grep -qF "$key" "$f" || { [ -z "$(tail -c1 "$f")" ] || echo >>"$f"; printf 'restrict,command="sudo -n /usr/local/sbin/depot-agent \\"$SSH_ORIGINAL_COMMAND\\"" %s\n' "$key" >>"$f"; }
/usr/local/sbin/depot-agent stats >/dev/null && echo "Ready. Go back to Depot and choose Check connection."
(systemctl is-active -q ssh || systemctl is-active -q sshd || systemctl is-active -q ssh.socket || systemctl is-active -q sshd.socket) 2>/dev/null || echo "Note: the SSH server is off on this device. Depot needs it: systemctl enable --now sshd"
