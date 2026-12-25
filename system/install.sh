#!/bin/bash
# As root on the phone, or in its new system: install.sh USER NAME [COUNTRY]. Puts the phone's own services and settings in place.
# NAME is what other devices see; COUNTRY is two letters for the Wi-Fi rules, such as DE. Deep sleep is installed but stays off.
set -e; cd "$(dirname "$0")"; user=${1:?user} name=${2:?name of the phone} country=$3
case $name in *[!A-Za-z0-9\ -]*|[\ -]*|*[\ -]) echo "letters, numbers, spaces and dashes only"; exit 1;; esac
[ "$(id -u "$user")" = 1000 ] || { echo "$user has to be the first user (1000)"; exit 1; }
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT; cp -r etc usr home "$t/"; mv "$t/home/USER" "$t/home/$user"
grep -rlE '@(USER|NAME)@' "$t" | while read -r f; do sed -i "s/@USER@/$user/g; s/@NAME@/$name/g" "$f"; done
cp -r --no-preserve=ownership "$t/etc" "$t/usr" /
cp -r "$t/home/$user/." "/home/$user/"; chown -R "$user:$user" "/home/$user"
[ -z "$country" ] || echo "$country" > /etc/wifi-country
host=$(echo "$name" | tr 'A-Z ' 'a-z-'); echo "$host" > /etc/hostname; printf '127.0.0.1 localhost\n127.0.1.1 %s\n' "$host" > /etc/hosts
printf 'PRETTY_HOSTNAME="%s"\nCHASSIS=handset\n' "$name" > /etc/machine-info
echo "Linux phone" > /etc/phone-name      # the maker a computer shows when the phone is plugged in
systemctl enable a9-gps a9-poweroff camera-setup deep-idle finger hide-boot-text memory-swap off-charge phone-files phone-power phone-usb second-screen shell-keep side-button speed-guard start-sensors start-touch start-wireless tap-to-wake unused-power-off wifi-watch systemd-networkd ssh
systemctl mask suspend.target sleep.target hibernate.target hybrid-sleep.target systemd-networkd-wait-online.service NetworkManager-wait-online.service
systemctl set-default multi-user.target
echo "installed as $name. The name on the start animation is part of the start-up image: boot/pack.sh"
