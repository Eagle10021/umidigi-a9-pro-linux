# What is in this copy

- `files.tar.zst`: every file of the system, apps and home folders, with owners and permissions
- `parts/`: the raw areas of the storage (start-up code, calibration, partition table), one compressed file each
- `info.json`: where each area belongs (disk, start and size in bytes), its checksum, and how the device was that day

This is private: it holds everything on the device, and calibration that belongs to this one device. Never write one device's areas to another.

## One file back

    zstd -dc files.tar.zst | tar -x ./home/NAME/path/to/file

## The whole system back

Start the device from a card or a rescue system, make a new file system on its data partition, mount it at /mnt, then as root:

    zstd -dc files.tar.zst | tar -xp --numeric-owner --acls --xattrs --xattrs-include='*' -C /mnt

## One raw area back

Only if it is really damaged. Check the checksum first, and the name twice:

    zstd -dc parts/NAME.zst | sha256sum          # must match sha256 in info.json
