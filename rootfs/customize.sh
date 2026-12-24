#!/bin/bash
# Runs inside the new system while it is being built
set -e; user=$NEWUSER; s=/setup
useradd -m -s /bin/bash -G sudo,video,render,input,audio "$user"; passwd -l "$user"; passwd -l root
printf '%s ALL=(ALL) NOPASSWD: ALL\n' "$user" > /etc/sudoers.d/phone; chmod 440 /etc/sudoers.d/phone      # no password: "passwd" and removing this file change that
bash $s/system/install.sh "$user" "$NAME" "$COUNTRY"
for h in "/home/$user" /root; do install -d -m700 "$h/.ssh"; install -m600 $s/key.pub "$h/.ssh/authorized_keys"; done; chown -R "$user:$user" "/home/$user/.ssh"
install -d /usr/local/lib/a9 /lib/firmware; cp $s/modules/*.ko /usr/local/lib/a9/; cp $s/firmware/* /lib/firmware/
install -Dm600 -t /mnt/vendor/nvdata/APCFG/APRDEB $s/calibration/*
sh $s/apps/build.sh
printf 'PARTLABEL=a9root / ext4 noatime 0 1\ntmpfs /tmp tmpfs nosuid,nodev 0 0\n' > /etc/fstab
install -d -o "$user" -g "$user" "/home/$user/.local" "/home/$user/.local/state" "/home/$user/.local/state/denial"
{ cat /etc/denial/outputs.conf; printf '\nDSI-1=0,0\nmode=DSI-1,1080,2340,55552\nscale=DSI-1,2\n'; } > /etc/denial/outputs.conf.new; mv /etc/denial/outputs.conf.new /etc/denial/outputs.conf
rm -f /etc/ssh/ssh_host_*; ssh-keygen -A >/dev/null
systemctl enable getty@tty1 serial-getty@ttyGS0 bluetooth
su "$user" -c 'mkdir -p ~/.config/systemd/user/default.target.wants && ln -s ../aod-art.service ~/.config/systemd/user/default.target.wants/'
