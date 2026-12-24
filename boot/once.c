/* Restarts into recovery one time, by asking the kernel directly. Android's init, which would store a lasting request, is not involved. */
#include <linux/reboot.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(void)
{
	sync();
	sleep(1);
	syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_RESTART2, "recovery");
	perror("reboot");
	return 1;
}
