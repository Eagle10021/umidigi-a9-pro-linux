// SPDX-License-Identifier: GPL-2.0-only
/*
 * UMIDIGI A9 Pro (MT6771 with MT6358): switches the phone off for real.
 *
 * The phone's firmware stops the cores at a power-off but leaves the power chip holding, so the screen stays lit and
 * the battery drains until the power key is held. This releases the hold as Trusted Firmware-A does for the MT8183,
 * which has the same power chip (rtc_power_off_sequence, wk_pmic_enable_sdn_delay, pmic_power_off), at the very end:
 * file systems, storage and all drivers are done by then. A restart is not touched.
 */
#include <linux/delay.h>
#include <linux/mfd/mt6358/registers.h>
#include <linux/mfd/mt6397/rtc.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/reboot.h>
#include <linux/regmap.h>

#define TMA_KEY		0x03a8
#define PWRHOLD		0x0a08
#define PSEQ_ELR11	0x0a62
#define SDN_DLY_ENB	BIT(10)
/* In the second's alarm register: a restart after the key was held, and its own power-down */
#define AUTO_PDN_SEL	BIT(6)
#define TWO_SEC_EN	BIT(8)

static bool dry;
module_param(dry, bool, 0644);
MODULE_PARM_DESC(dry, "Only say what would be written");

static struct regmap *map;
static struct sys_off_handler *handler;

static void put(u32 reg, u32 val)
{
	int ret = dry ? 0 : regmap_write(map, reg, val);

	pr_info("a9-poweroff: %04x = %04x%s\n", reg, val, ret ? " failed" : "");
}

static u32 get(u32 reg)
{
	u32 val = 0;

	if (regmap_read(map, reg, &val))
		pr_err("a9-poweroff: %04x unreadable\n", reg);
	return val;
}

static void trigger(void)
{
	u32 val;

	put(MT6358_RTC_WRTGR, 1);
	if (regmap_read_poll_timeout(map, MT6358_RTC_BBPU, val, !(val & RTC_BBPU_CBUSY), 10, 10000))
		pr_err("a9-poweroff: the clock chip stays busy\n");
}

static int release(struct sys_off_data *data)
{
	put(MT6358_RTC_PROT, 0x586a);
	trigger();
	put(MT6358_RTC_PROT, 0x9136);
	trigger();
	put(MT6358_RTC_AL_SEC, get(MT6358_RTC_AL_SEC) & ~(TWO_SEC_EN | AUTO_PDN_SEL));
	trigger();
	put(MT6358_RTC_BBPU, RTC_BBPU_KEY | RTC_BBPU_CLR | RTC_BBPU_PWREN);
	put(MT6358_RTC_AL_MASK, RTC_AL_MASK_DOW);
	trigger();
	mdelay(1);
	put(MT6358_RTC_BBPU, get(MT6358_RTC_BBPU) | RTC_BBPU_KEY | RTC_BBPU_RELOAD);
	trigger();

	put(TMA_KEY, 0x9ca7);
	put(PSEQ_ELR11, get(PSEQ_ELR11) & ~SDN_DLY_ENB);
	put(TMA_KEY, 0);
	put(PWRHOLD, 0);
	if (!dry)
		mdelay(1000);

	return NOTIFY_DONE;
}

static int try_set(const char *val, const struct kernel_param *kp)
{
	if (!dry)
		return -EPERM;
	release(NULL);
	return 0;
}
static const struct kernel_param_ops try_ops = { .set = try_set };
module_param_cb(try, &try_ops, NULL, 0200);
MODULE_PARM_DESC(try, "With dry=1: go through the steps without writing");

static int __init a9_poweroff_init(void)
{
	struct device_node *node = of_find_compatible_node(NULL, NULL, "mediatek,mt6358");
	struct platform_device *chip = node ? of_find_device_by_node(node) : NULL;

	of_node_put(node);
	if (!of_machine_is_compatible("mediatek,mt6771") || !chip)
		return -ENODEV;
	map = dev_get_regmap(chip->dev.parent, NULL);
	put_device(&chip->dev);
	if (!map)
		return -EPROBE_DEFER;
	if ((get(MT6358_SWCID) >> 8) != 0x58)
		return -ENODEV;

	handler = register_sys_off_handler(SYS_OFF_MODE_POWER_OFF_PREPARE, SYS_OFF_PRIO_LOW, release, NULL);
	return PTR_ERR_OR_ZERO(handler);
}

static void __exit a9_poweroff_exit(void)
{
	unregister_sys_off_handler(handler);
}

module_init(a9_poweroff_init);
module_exit(a9_poweroff_exit);
MODULE_DESCRIPTION("Power-off through the MT6358 for the UMIDIGI A9 Pro");
MODULE_LICENSE("GPL");
