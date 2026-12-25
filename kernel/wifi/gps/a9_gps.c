// SPDX-License-Identifier: GPL-2.0
/*
 * The satellite receiver in MediaTek's MT6631 behind /dev/stpgps: bytes in both directions, and the few questions
 * MediaTek's position program asks. After stp_chrdev_gps.c, copyright (c) 2020 MediaTek Inc.
 */
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include "osal_typedef.h"
#include "stp_exp.h"
#include "wmt_exp.h"

enum { HW_VERSION = 7, FW_VERSION = 8, EFUSE = 9, RTC_FLAG = 10, CO_CLOCK = 11, STATUS = 13, TAKE_LOCK = 14, GIVE_LOCK = 15,
       LNA_PIN = 16, WAIT_RESET = 20 };

static unsigned char in[MTKSTP_BUFFER_SIZE], out[MTKSTP_BUFFER_SIZE];
static DEFINE_MUTEX(reading);
static DEFINE_MUTEX(writing);
static DECLARE_WAIT_QUEUE_HEAD(news);
static DECLARE_WAIT_QUEUE_HEAD(resets);
static atomic_t used = ATOMIC_INIT(0);
static bool fresh, over;
static int reset;	/* 1 while the chip restarts, 2 afterwards */

static void data_came(void)
{
	WRITE_ONCE(fresh, true);
	wake_up(&news);
}

static void message(ENUM_WMTDRV_TYPE_T from, ENUM_WMTDRV_TYPE_T to, ENUM_WMTMSG_TYPE_T type, void *buf, unsigned int size)
{
	ENUM_WMTRSTMSG_TYPE_T what = WMTRSTMSG_RESET_MAX;

	if (size > sizeof(what) || from != WMTDRV_TYPE_WMT || to != WMTDRV_TYPE_GPS || type != WMTMSG_TYPE_RESET)
		return;
	memcpy(&what, buf, size);
	if (what == WMTRSTMSG_RESET_START)
		reset = 1;
	else if (what == WMTRSTMSG_RESET_END || what == WMTRSTMSG_RESET_END_FAIL)
		reset = 2;
	else
		return;
	over = true;
	wake_up(&resets);
}

static int gps_open(struct inode *inode, struct file *file)
{
	if (atomic_cmpxchg(&used, 0, 1))
		return -EBUSY;
	if (reset == 1 || mtk_wcn_wmt_func_on(WMTDRV_TYPE_GPS) == MTK_WCN_BOOL_FALSE)
		goto fail;
	mtk_wcn_wmt_msgcb_reg(WMTDRV_TYPE_GPS, message);
	reset = 0;
	over = false;
	if (!mtk_wcn_stp_is_ready()) {
		mtk_wcn_wmt_msgcb_unreg(WMTDRV_TYPE_GPS);
		mtk_wcn_wmt_func_off(WMTDRV_TYPE_GPS);
		goto fail;
	}
	mtk_wcn_stp_register_event_cb(GPS_TASK_INDX, data_came);
	return 0;
fail:
	atomic_set(&used, 0);
	return -ENODEV;
}

static int gps_release(struct inode *inode, struct file *file)
{
	if (reset != 1)
		mtk_wcn_wmt_func_off(WMTDRV_TYPE_GPS);
	mtk_wcn_stp_register_event_cb(GPS_TASK_INDX, NULL);
	mtk_wcn_wmt_msgcb_unreg(WMTDRV_TYPE_GPS);
	atomic_set(&used, 0);
	return 0;
}

static ssize_t gps_read(struct file *file, char __user *to, size_t count, loff_t *pos)
{
	int n;

	count = min(count, sizeof(in));
	if (mutex_lock_interruptible(&reading))
		return -ERESTARTSYS;
	for (;;) {
		WRITE_ONCE(fresh, false);
		n = reset == 1 ? -EIO : mtk_wcn_stp_receive_data(in, count, GPS_TASK_INDX);
		if (n)
			break;
		n = -EAGAIN;
		if (file->f_flags & O_NONBLOCK)
			break;
		n = wait_event_interruptible(news, READ_ONCE(fresh));
		if (n)
			break;
	}
	if (n > 0 && copy_to_user(to, in, n))
		n = -EFAULT;
	mutex_unlock(&reading);
	return n;
}

static ssize_t gps_write(struct file *file, const char __user *from, size_t count, loff_t *pos)
{
	int n;

	if (!count)
		return -EFAULT;
	count = min(count, sizeof(out));
	if (mutex_lock_interruptible(&writing))
		return -ERESTARTSYS;
	n = -EFAULT;
	if (!copy_from_user(out, from, count))
		n = mtk_wcn_stp_send_data(out, count, GPS_TASK_INDX) ?: -ENOSPC;
	mutex_unlock(&writing);
	return n;
}

static long gps_ioctl(struct file *file, unsigned int what, unsigned long arg)
{
	u32 __user *to = (u32 __user *)arg;

	switch (what) {
	case HW_VERSION:
		return put_user((u32)mtk_wcn_wmt_ic_info_get(WMTCHIN_HWVER), to);
	case FW_VERSION:
		return put_user((u32)mtk_wcn_wmt_ic_info_get(WMTCHIN_FWVER), to);
	case LNA_PIN:
		return put_user((u32)mtk_wmt_get_gps_lna_pin_num(), to);
	case CO_CLOCK:
		return mtk_wcn_wmt_co_clock_flag_get();
	case STATUS:
		return reset == 1 ? -888 : reset == 2 ? -889 : 0;
	case WAIT_RESET:
		over = false;
		return wait_event_interruptible(resets, over);
	case EFUSE:
	case RTC_FLAG:
	case TAKE_LOCK:
	case GIVE_LOCK:
		return 0;
	}
	pr_info("a9_gps: unknown question %u\n", what);
	return -EFAULT;
}

static const struct file_operations gps_fops = {
	.owner = THIS_MODULE,
	.open = gps_open,
	.release = gps_release,
	.read = gps_read,
	.write = gps_write,
	.unlocked_ioctl = gps_ioctl,
	.compat_ioctl = gps_ioctl,
};

static struct miscdevice gps = { .minor = MISC_DYNAMIC_MINOR, .name = "stpgps", .fops = &gps_fops, .mode = 0600 };
module_misc_device(gps);
MODULE_DESCRIPTION("Satellite receiver of the MediaTek MT6631");
MODULE_LICENSE("GPL");
