#!/bin/bash
# In the depot-card container: unpacks a copy and makes card.img, one partition the phone's start-up code finds by its name
set -eo pipefail; cd /copy; rm -rf work card.new; trap 'rm -rf /copy/work /copy/card.new' EXIT; mkdir work
zstd -dc files.tar.zst | tar -xp --numeric-owner --acls --xattrs --xattrs-include='*' -C work
sed -i -E 's/^\S+(\s+\/\s)/PARTLABEL=a9root\1/' work/etc/fstab; grep -q '^PARTLABEL=a9root' work/etc/fstab
install -m 755 /card/card-grow work/usr/local/sbin/card-grow; install -m 644 /card/card-grow.service work/etc/systemd/system/; ln -sf ../card-grow.service work/etc/systemd/system/multi-user.target.wants/card-grow.service
size=$(( ($(du -sm work | cut -f1) * 108 / 100 + 1500) / 4 * 4 ))
truncate -s $(( size + 8 ))M card.new
echo 'start=8192, type=linux, name=a9root' | sfdisk -q --label gpt card.new
mke2fs -q -t ext4 -m 1 -L a9card -E offset=4194304,nodiscard,lazy_itable_init=0,lazy_journal_init=0 -d work card.new "$(( size ))M" >&2
[ "$(blkid -p -O 4194304 -s LABEL -o value card.new)" = a9card ] || { echo "no file system in the image" >&2; exit 1; }
chown "$1:$1" card.new; chmod 600 card.new; mv card.new card.img
