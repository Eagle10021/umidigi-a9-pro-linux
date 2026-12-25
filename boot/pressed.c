// SPDX-License-Identifier: GPL-2.0
/* pressed KEY FILE: makes FILE as soon as the key with this number is down on any input device; runs until then or until it is ended. */
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int n, char **a)
{
	int key = n == 3 ? atoi(a[1]) : -1;

	if (key < 1 || key > KEY_MAX)
		return 2;
	for (;; usleep(50000))
		for (int i = 0; i < 24; i++) {	/* opened anew each time: devices come up one after another */
			unsigned char down[KEY_MAX / 8 + 1] = { 0 };
			char path[32];
			int fd;

			snprintf(path, sizeof(path), "/dev/input/event%d", i);
			fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
			if (fd < 0)
				continue;
			n = ioctl(fd, EVIOCGKEY(sizeof(down)), down);
			close(fd);
			if (n > 0 && down[key / 8] >> key % 8 & 1) {
				fd = open(a[2], O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
				return fd < 0;
			}
		}
}
