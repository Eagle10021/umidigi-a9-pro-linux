// SPDX-License-Identifier: GPL-2.0-only
/* UMIDIGI A9 Pro (MT6771): prints the state of the power manager. Reads only; loading always ends with an error. */
#include <linux/arm-smccc.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>

static const struct { const char *name; u32 at; } regs[] = {
	{ "PCM_REG_DATA_INI", 0x10006028 }, { "PCM_CON0", 0x10006018 }, { "PCM_CON1", 0x1000601c },
	{ "PCM_REG13", 0x10006134 }, { "PCM_REG15", 0x1000613c }, { "PCM_FSM", 0x10006178 },
	{ "PWR_STATUS", 0x10006180 }, { "PWR_STATUS_2ND", 0x10006184 },
	{ "SRC_REQ", 0x100060b8 }, { "SRC_REQ_STA", 0x1000617c }, { "SW_FLAG", 0x10006600 },
	{ "SW_RSV_5", 0x1000661c }, { "IRQ_STA", 0x10006158 }, { "WAKEUP_MASK", 0x100060a8 },
	{ "INFRA1_CG_STA", 0x10001094 }, { "DVFSRC_BASIC", 0x10012000 }, { "DVFSRC_LEVEL", 0x100120dc },
	{ "SSPM mbox1 slot2", 0x10460008 }, { "SSPM mbox1 out", 0x10461004 },
	{ "WDT_MODE", 0x10007000 }, { "WDT_REQ_MODE", 0x10007030 }, { "WDT_REQ_IRQ_EN", 0x10007034 },
	{ "GIC pending 219", 0x0c000218 }, { "GIC enabled 219", 0x0c000118 },
};

static int __init a9_peek_init(void)
{
	struct arm_smccc_res res;
	int i;

	if (!of_machine_is_compatible("mediatek,mt6771"))
		return -ENODEV;
	arm_smccc_smc(0xC2000221, 0, 0, 0, 0, 0, 0, 0, &res);
	pr_info("a9-peek: SPM firmware status %ld\n", (long)res.a0);
	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		void __iomem *p = ioremap(regs[i].at, 4);

		if (!p)
			continue;
		pr_info("a9-peek: %-18s 0x%08x = 0x%08x\n", regs[i].name, regs[i].at, readl(p));
		iounmap(p);
	}
	return -ECANCELED;
}
module_init(a9_peek_init);
MODULE_DESCRIPTION("UMIDIGI A9 Pro: shows the power manager's state");
MODULE_LICENSE("GPL");
