// SPDX-License-Identifier: GPL-2.0-only
/*
 * UMIDIGI A9 Pro (MT6771): powers a core down while it has nothing to do.
 *
 * The phone's firmware wakes a powered-down core through the SSPM power
 * controller, and only cores named in its mask (mailbox 3, slot 7; empty after
 * start-up, so without this a core never wakes). Found by the Cosmo Communicator
 * port, cosmo-cpu-hotplug.c; times are the vendor kernel's "mcdi" state.
 *
 * Never take a core offline: it does not come back before a restart, nor after a kexec. The call the Cosmo
 * port uses for that (SIP 0xC2000218) does not exist in this phone's newer firmware.
 *
 * The deep state starts disabled: write 0 to
 * /sys/devices/system/cpu/cpuN/cpuidle/state1/disable to use it on a core.
 */
#include <linux/cpu_pm.h>
#include <linux/cpuidle.h>
#include <linux/io.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/of.h>
#include <asm/cpuidle.h>

#define MCDI_MBOX_BASE		0x10480000
#define MCDI_AVAIL_CPU_MASK	(4 * 7)
#define MCDI_CPU_ISOLATION_MASK	(4 * 12)
#define MCDI_CPU		0x00010001

static bool start_enabled;
module_param(start_enabled, bool, 0444);
MODULE_PARM_DESC(start_enabled, "use the deep state on all cores at once");

static void __iomem *mbox;
static int (*suspend_enter)(u32 state);

static __cpuidle int a9_wfi(struct cpuidle_device *dev, struct cpuidle_driver *drv, int i)
{
	dsb(sy);
	wfi();
	return i;
}

static __cpuidle int a9_core_off(struct cpuidle_device *dev, struct cpuidle_driver *drv, int i)
{
	int ret = cpu_pm_enter();

	if (ret)
		return -1;
	ret = suspend_enter(MCDI_CPU);
	cpu_pm_exit();
	return ret ? -1 : i;
}

#define A9_DRIVER(var, label, residency)				\
static struct cpuidle_driver var = {					\
	.name = label, .owner = THIS_MODULE, .state_count = 2,		\
	.states = {							\
		{ .enter = a9_wfi, .exit_latency = 1,			\
		  .target_residency = 1, .name = "WFI", .desc = "wait" }, \
		{ .enter = a9_core_off, .exit_latency = 600,		\
		  .target_residency = residency,			\
		  .flags = CPUIDLE_FLAG_TIMER_STOP | CPUIDLE_FLAG_RCU_IDLE, \
		  .name = "core-off", .desc = "core powered down" },	\
	},								\
}
A9_DRIVER(little, "a9_little", 4500);
A9_DRIVER(big, "a9_big", 1500);
static struct cpumask little_cores, big_cores;

static int __init a9_idle_init(void)
{
	struct kprobe find = { .symbol_name = "kallsyms_lookup_name" };
	unsigned long (*lookup)(const char *name);
	int ret, cpu;

	if (!of_machine_is_compatible("mediatek,mt6771") || num_online_cpus() != 8)
		return -ENODEV;
	/* The function is not exported, and closed to kprobes itself. */
	ret = register_kprobe(&find);
	if (ret)
		return ret;
	lookup = (void *)find.addr;
	unregister_kprobe(&find);
	suspend_enter = (void *)lookup("psci_cpu_suspend_enter");
	if (!suspend_enter)
		return -ENOENT;

	mbox = ioremap(MCDI_MBOX_BASE, 0x100);
	if (!mbox)
		return -ENOMEM;
	pr_info("a9-idle: mask was 0x%x, isolation 0x%x\n", readl(mbox + MCDI_AVAIL_CPU_MASK),
		readl(mbox + MCDI_CPU_ISOLATION_MASK));
	writel(0, mbox + MCDI_CPU_ISOLATION_MASK);
	writel(0xff, mbox + MCDI_AVAIL_CPU_MASK);
	pr_info("a9-idle: mask now 0x%x\n", readl(mbox + MCDI_AVAIL_CPU_MASK));

	for (cpu = 0; cpu < 8; cpu++)
		cpumask_set_cpu(cpu, cpu < 4 ? &little_cores : &big_cores);
	little.cpumask = &little_cores;
	big.cpumask = &big_cores;
	if (!start_enabled) {
		little.states[1].flags |= CPUIDLE_FLAG_OFF;
		big.states[1].flags |= CPUIDLE_FLAG_OFF;
	}
	ret = cpuidle_register(&little, NULL);
	if (ret)
		goto unmap;
	ret = cpuidle_register(&big, NULL);
	if (ret) {
		cpuidle_unregister(&little);
		goto unmap;
	}
	pr_info("a9-idle: ready, deep state %s\n", start_enabled ? "on" : "off");
	return 0;
unmap:
	iounmap(mbox);
	return ret;
}
module_init(a9_idle_init);

/* No exit: the driver is always in use, so it cannot be unloaded */
MODULE_DESCRIPTION("UMIDIGI A9 Pro: core power-down in idle");
MODULE_LICENSE("GPL");
