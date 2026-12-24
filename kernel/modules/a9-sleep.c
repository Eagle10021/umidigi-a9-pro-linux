// SPDX-License-Identifier: GPL-2.0-only
/*
 * UMIDIGI A9 Pro (MT6771): sleep through suspend-to-idle ("freeze"); the cores stay on call,
 * because this phone's firmware does not bring back a core that was taken offline.
 *
 * The storage takes no part in it: this chip never leaves the storage link's own sleep state (HIBERN8), and one
 * attempt ends all access until a restart. Its controller and everything below it is marked so that the
 * kernel leaves out their suspend steps, and it stays runtime-active.
 *
 * deep=1 adds the chip's own deep idle, in the order of the phone's Android kernel (spm_go_to_sleep_dpidle),
 * deep=2 its full sleep. The order, the registers and the start of the power manager's program were worked out
 * for the same chip by the Cosmo Communicator port (cosmo-spm-suspend.c); the command numbers and the memory table
 * (LPDDR4X-3200) are this phone's. The other cores are parked in their own power-down state.
 *
 * net=1 (default) keeps the watchdog counting while asleep: a sleep that does not end restarts the phone.
 */
#include <linux/arm-smccc.h>
#include <linux/cpu_pm.h>
#include <asm/memory.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/kprobes.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/reboot.h>
#include <linux/suspend.h>
#include <linux/workqueue.h>
#include <linux/blk-mq.h>
#include <scsi/scsi_device.h>
#include <scsi/scsi_host.h>
#include <ufs/ufshcd.h>

#define WDT_BASE	0x10007000
#define WDT_MODE	0x00
#define WDT_LENGTH	0x04
#define WDT_RST		0x08

static bool net = true;
module_param(net, bool, 0644);
MODULE_PARM_DESC(net, "restart the phone if it sleeps longer than the watchdog allows");

static int stage = 3;
module_param(stage, int, 0644);
MODULE_PARM_DESC(stage, "how far to go: 1 devices asleep, 2 also their interrupts off, 3 really sleep");

static void __iomem *wdt;
static void (*set_ops)(const struct platform_s2idle_ops *ops);

static void feed(void)
{
	writel(0x1971, wdt + WDT_RST);
}

/* Leaves out the watchdog driver's own suspend step, which would stop it. */
static int __kprobes keep_watchdog(struct kprobe *p, struct pt_regs *regs)
{
	if (!net)
		return 0;
	feed();
	regs->regs[0] = 0;
	instruction_pointer_set(regs, regs->regs[30]);
	return 1;
}
static struct kprobe wdt_probe = { .symbol_name = "mtk_wdt_suspend", .pre_handler = keep_watchdog };

/* ---- Deep idle ---- */
static int deep;
module_param(deep, int, 0644);
MODULE_PARM_DESC(deep, "0 cores only, 1 deep idle, 2 full sleep; tests: 3 park the cores only, 4 also the messages, without sleep");
static uint wake_s = 5;
module_param(wake_s, uint, 0644);
MODULE_PARM_DESC(wake_s, "seconds until the power manager wakes the phone by itself");
static uint last_ms, wake_why;
module_param(last_ms, uint, 0444);
module_param(wake_why, uint, 0444);

#define SIP_FW_STATUS		0xC2000221
#define SIP_SLEEP_ARGS		0xC2000220
#define SIP_IRQ0		0xC2000222
#define SIP_VCOREFS		0xC2000226
#define SIP_DPIDLE_ARGS		0xC2000227
#define SIP_WAKE_ARGS		0xC2000229
#define SIP_SPM_ARGS		0xC200022A
#define SIP_SET_PWRCTRL		0xC2000224
#define SIP_GET_PWRCTRL		0xC200022B
#define SPMFW_LP4X_3200		1
#define VCOREFS_FIXED		0x418	/* Vcore and memory speed stay as they are */
#define CORE_OFF		0x00010001
#define CLUSTER_OFF		0x01010001
#define CHIP_DPIDLE		0x01010004
#define CHIP_SLEEP		0x01010005

static void __iomem *spm, *gicd, *ipi, *ipi_ctl, *mcdi;
static int (*core_suspend)(u32 state);
static void (*kick)(int cpu);
static void (*quiet_stall)(void);
static bool spm_ready;
static int gic_regs;
static u32 gic_saved[32];
static atomic_t parked;
static int release;
static bool mask = true;
module_param(mask, bool, 0644);
MODULE_PARM_DESC(mask, "tests: silence other interrupts");
static void __iomem *gicr;

/* Notes that survive a restart: the last step reached, and what the power manager said. */
static void __iomem *notes;

static void step(u32 n)
{
	writel(0x51ee0000 | n, notes);
	dsb(sy);
}

static void show_controller(const char *when)
{
	u32 v[20];
	int i;

	for (i = 0; i < 20; i++)
		v[i] = readl(mcdi + 4 * i);
	pr_info("a9-sleep: controller %s: %*ph\n", when, 40, v);
	pr_info("a9-sleep: controller %s: %*ph\n", when, 40, v + 10);
}
static uint test_ms = 50;
module_param(test_ms, uint, 0644);
MODULE_PARM_DESC(test_ms, "length of the tests in milliseconds");
static struct { u32 set[2], cores, clus[2], top[4], power[2], stuck, end[4]; int calls; int ret, ipi_in, ipi_out, pause, unpause, uart; u32 regs[12]; u64 t0, t1; 	u32 wdt;
} res;
static const u16 res_regs[12] = {
	0x028, 0x608, 0x144, 0x15c, 0x41c, 0x420, 0x134, 0x170, 0x17c, 0x424, 0x604, 0x780 };

static unsigned long sip(u32 id, unsigned long a, unsigned long b, unsigned long c)
{
	struct arm_smccc_res r;

	arm_smccc_smc(id, a, b, c, 0, 0, 0, 0, &r);
	return r.a0;
}

static irqreturn_t spm_irq0(int irq, void *data)
{
	sip(SIP_IRQ0, readl(spm + 0x158), 0, 0);
	return IRQ_HANDLED;
}

/* Values of the vendor's dvfsrc_init for LPDDR4X-3200 */
static const struct { u16 at; u32 val; } dvfsrc_start[] = {
	{ 0x0e0, 0x00100000 }, { 0x0e4, 0x00210020 }, { 0x0e8, 0x01100100 }, { 0x0ec, 0x01210120 },
	{ 0x0f0, 0x02100200 }, { 0x0f4, 0x02210220 }, { 0x0f8, 0x03210321 }, { 0x0fc, 0x03210321 },
	{ 0x024, 0x00000032 }, { 0x028, 0x0000004c }, { 0x030, 0x00000038 }, { 0x034, 0x000080c0 },
	{ 0x068, 0x000080c0 }, { 0x604, 0x0000001c }, { 0x0d8, 0x00000013 }, { 0x09c, 0x00000002 },
	{ 0x00c, 0x00290209 }, { 0x010, 0 }, { 0x048, 0x00150000 }, { 0x180, 0 },
	{ 0x300, 0x00400000 }, { 0x000, 0x0000c07b }, { 0x000, 0x0000017b },
};

/* Runs once: the line of the power manager's interrupt is active low, and its program has to be running. */
static int spm_start(void)
{
	struct of_phandle_args a = { .args_count = 3, .args = { 0, 187, IRQ_TYPE_LEVEL_LOW } };
	void __iomem *infra, *dvfsrc;
	unsigned long r0, r1, r2;
	int virq, ret, i, bad = 0;

	if (spm_ready)
		return 0;
	if (sip(SIP_FW_STATUS, 0, 0, 0) != 1 || readl(spm + 0x13c)) {
		pr_err("a9-sleep: power manager not as expected\n");
		return -ENODEV;
	}
	a.np = of_find_compatible_node(NULL, NULL, "mediatek,mt6577-sysirq");
	if (!a.np)
		return -ENODEV;
	virq = irq_create_of_mapping(&a);
	of_node_put(a.np);
	if (!virq)
		return -EINVAL;
	ret = request_irq(virq, spm_irq0, IRQF_NO_SUSPEND, "a9-spm", &spm_ready);
	if (ret)
		return ret;

	/* The first core does the last step, so the wake-up has to reach that one. */
	ret = irq_set_affinity(virq, cpumask_of(0));
	if (ret)
		pr_warn("a9-sleep: interrupt stays where it is (%d)\n", ret);

	infra = ioremap(0x10001000, 0x100);
	dvfsrc = ioremap(0x10012000, 0x1000);
	if (!infra || !dvfsrc || readl(infra + 0x94) & BIT(7)) {
		ret = -ENODEV;
		goto out;
	}
	r0 = sip(SIP_SPM_ARGS, 0, SPMFW_LP4X_3200, 0);
	r1 = sip(SIP_VCOREFS, 0, 0, 0);
	r2 = sip(SIP_VCOREFS, 1, VCOREFS_FIXED, 0);
	for (i = 0; i < ARRAY_SIZE(dvfsrc_start); i++) {
		writel(dvfsrc_start[i].val, dvfsrc + dvfsrc_start[i].at);
		if (readl(dvfsrc + dvfsrc_start[i].at) != dvfsrc_start[i].val)
			bad++;
	}
	msleep(20);
	pr_info("a9-sleep: power manager started: %ld/%ld/%ld, r15 0x%x rsv5 0x%x level 0x%x, %d values not kept\n",
		r0, r1, r2, readl(spm + 0x13c), readl(spm + 0x61c), readl(dvfsrc + 0xdc), bad);
	spm_ready = !r0 && !r1 && !r2 && readl(spm + 0x13c);
	ret = spm_ready ? 0 : -EIO;
out:
	if (ret)
		free_irq(virq, &spm_ready);
	if (dvfsrc)
		iounmap(dvfsrc);
	if (infra)
		iounmap(infra);
	return ret;
}

static void show_settings(void)
{
	int i;

	for (i = 0; i < 24; i += 8)
		pr_info("a9-sleep: settings %d: %lx %lx %lx %lx %lx %lx %lx %lx\n", i, sip(SIP_GET_PWRCTRL, 0x11, i, 0),
			sip(SIP_GET_PWRCTRL, 0x11, i + 1, 0), sip(SIP_GET_PWRCTRL, 0x11, i + 2, 0), sip(SIP_GET_PWRCTRL, 0x11, i + 3, 0),
			sip(SIP_GET_PWRCTRL, 0x11, i + 4, 0), sip(SIP_GET_PWRCTRL, 0x11, i + 5, 0), sip(SIP_GET_PWRCTRL, 0x11, i + 6, 0), sip(SIP_GET_PWRCTRL, 0x11, i + 7, 0));
}

static int probe_set(const char *val, const struct kernel_param *kp)
{
	int i;

	sip(SIP_SET_PWRCTRL, 0x11, 13, 0xabc);
	pr_info("a9-sleep: slots 8-19: %lx %lx %lx %lx %lx %lx %lx %lx\n", sip(SIP_GET_PWRCTRL, 0x11, 10, 0), sip(SIP_GET_PWRCTRL, 0x11, 11, 0), sip(SIP_GET_PWRCTRL, 0x11, 12, 0), sip(SIP_GET_PWRCTRL, 0x11, 13, 0), sip(SIP_GET_PWRCTRL, 0x11, 14, 0), sip(SIP_GET_PWRCTRL, 0x11, 15, 0), sip(SIP_GET_PWRCTRL, 0x11, 16, 0), sip(SIP_GET_PWRCTRL, 0x11, 17, 0));
	pr_info("a9-sleep: sleep request %lx\n", sip(SIP_SLEEP_ARGS, 0x80098, 0x300, 0x12345));
	for (i = 0; i < 0x18; i++)
		pr_info("a9-sleep: block %x: %lx %lx %lx %lx\n", i, sip(SIP_GET_PWRCTRL, i, 0, 0), sip(SIP_GET_PWRCTRL, i, 4, 0),
			sip(SIP_GET_PWRCTRL, i, 8, 0), sip(SIP_GET_PWRCTRL, i, 12, 0));
	return 0;
}
static const struct kernel_param_ops probe_ops = { .set = probe_set };
module_param_cb(probe, &probe_ops, NULL, 0200);

static int start_set(const char *val, const struct kernel_param *kp)
{
	return spm ? spm_start() : -ENODEV;
}
static const struct kernel_param_ops start_ops = { .set = start_set, .get = param_get_bool };
module_param_cb(start, &start_ops, &spm_ready, 0644);
MODULE_PARM_DESC(start, "write 1 to start the power manager's program, needed once before deep");

static int ipi_send(u32 command, u32 option)
{
	u32 v;
	int i, ret;

	if (readl(ipi_ctl + 4) & BIT(1))
		return -EBUSY;
	for (i = 0; i < 8; i++)
		writel(i == 0 ? command : i == 5 ? option : 0, ipi + 4 * (2 + i));
	writel(BIT(1), ipi_ctl);
	ret = readl_poll_timeout_atomic(ipi_ctl + 4, v, v & BIT(1), 1, 100000);
	if (ret)
		return ret;
	writel(BIT(1), ipi_ctl + 4);
	return readl(ipi + 4 * 2);
}

/* The power controller leaves the parked cores alone while paused. */
static int mcdi_pause(bool on)
{
	u32 v;

	writel(on, mcdi + 4 * 6);
	return readl_poll_timeout_atomic(mcdi + 4 * 13, v, v == on, 1, 10000);
}

static void gic_only_spm(void)
{
	int i;

	for (i = 1; i < gic_regs; i++) {
		gic_saved[i] = readl(gicd + 0x100 + 4 * i);
		writel(~0U, gicd + 0x180 + 4 * i);
	}
	writel(BIT((32 + 187) % 32), gicd + 0x100 + 4 * ((32 + 187) / 32));
}

static void gic_back(void)
{
	int i;

	for (i = 1; i < gic_regs; i++) {
		writel(~0U, gicd + 0x180 + 4 * i);
		writel(gic_saved[i], gicd + 0x100 + 4 * i);
	}
}

/* 0x300 lets the power manager cut the supply of the big cores; only right once their cluster is off. */
static uint flags1;
module_param(flags1, uint, 0644);
/*
 * Things to leave on: 1 processor, 2 main blocks, 4 memory interface, 0x40 bus clock, 0x200 processor supply,
 * 0x10000 system memory, 0x20000 the controller's memory.
 */
static uint keep;
module_param(keep, uint, 0644);
static void __iomem *uart;
static bool observe;
module_param(observe, bool, 0644);

/* Asks the serial port to let go of its clock. */
static int uart_sleep(bool on)
{
	int i;

	writel(on, uart + (0x2d << 2));
	if (!on)
		return 0;
	for (i = 0; i < 1000; i++) {
		if (readl(uart + (0x2e << 2)) & 1)
			return 0;
		udelay(10);
	}
	return -EBUSY;
}

/*
 * The first instructions of Linux after the firmware brings core 0 back, still without address translation: leaves a
 * mark in the memory that survives a restart, then goes on to the kernel's own code.
 */
asm(
"	.pushsection .text, \"ax\"\n"
"	.balign 64\n"
"a9_first:\n"
"	mov	x9, #0xd3ac\n"
"	movk	x9, #0x11, lsl #16\n"
"	mov	w10, #0x5a5a\n"
"	str	w10, [x9]\n"
"	dsb	sy\n"
"	ldr	x10, 1f\n"
"	br	x10\n"
"	.balign 8\n"
"1:	.quad	0\n"
"a9_first_end:\n"
"	.popsection\n");
static int (*suspend_core)(unsigned long arg, int (*fn)(unsigned long));
static phys_addr_t first_pa;
static void (*dcache_clean)(unsigned long start, unsigned long end);
extern char a9_first[], a9_first_end[];

static int chip_finisher(unsigned long state)
{
	struct arm_smccc_res r;

	arm_smccc_smc(0xC4000001, state, first_pa, 0, 0, 0, 0, 0, &r);
	return (int)r.a0;
}

/* Copies the marker code to memory whose real address is known. */
static int first_init(unsigned long resume_pa)
{
	void *page = (void *)get_zeroed_page(GFP_KERNEL);
	size_t n = a9_first_end - a9_first;

	if (!page || !resume_pa)
		return -ENOMEM;
	memcpy(page, a9_first, n);
	*(u64 *)(page + n - 8) = resume_pa;
	dcache_clean((unsigned long)page, (unsigned long)page + n);
	first_pa = virt_to_phys(page);
	return 0;
}

/*
 * The power manager blocks the bus ports of the clusters and of the graphics chip and waits for each to confirm
 * (register 0x16c, bits 18-21). Prints which do. helper: 1 = also with the graphics helper domain switched off.
 */
static uint helper;
module_param(helper, uint, 0644);

static void __iomem *axi;

static void ports_say(const char *when)
{
	pr_info("a9-sleep: ports %s: asked 0x%x confirmed 0x%x | bits 18-21 0x%x | helper 0x%x gpu 0x%x blocks 0x%x\n", when,
		readl(axi + 0x250), readl(spm + 0x16c), readl(spm + 0x16c) >> 18 & 15, readl(spm + 0x334), readl(spm + 0x338),
		readl(spm + 0x180));
}

static void helper_domain(bool on)
{
	static const u8 off[] = { 1, 4, 0, 3, 2 };	/* isolate, clock off, reset, then both power switches */
	void __iomem *con = spm + 0x334;
	int i;

	for (i = 0; i < 5; i++) {
		int bit = on ? off[4 - i] : off[i];
		bool set = (bit == 1 || bit == 4) != on;

		writel((readl(con) & ~BIT(bit)) | (set ? BIT(bit) : 0), con);
		udelay(20);
	}
}

static int core_down(u32 state)
{
	bool first = !smp_processor_id();
	int ret = cpu_pm_enter();

	if (ret)
		return ret;
	if (state == CHIP_SLEEP || state == CHIP_DPIDLE) {
		writel(0, notes + 0x2c);
		ret = suspend_core(state, chip_finisher);
	} else {
		ret = core_suspend(state);
	}
	if (first)
		step(6);
	cpu_pm_exit();
	if (first)
		step(7);
	return ret;
}

static u32 loops[8];

/* Also switch the big cores' cluster off: the power manager only starts once nothing there is on. */
static bool cluster = true;
module_param(cluster, bool, 0644);

/* Core 4 goes last in its cluster and allows the power controller to switch the cluster off. */
static void last_of_cluster(void)
{
	int i;

	for (i = 0; i < 3000 && (readl(mcdi + 4 * 8) & 0xe0) != 0xe0; i++)
		udelay(1);
	if (i == 3000) {
		core_down(CORE_OFF);
		return;
	}
	writel(1, mcdi + 4 * 1);
	core_down(CLUSTER_OFF);
	writel(0, mcdi + 4 * 1);
}

static u32 all_loops(void)
{
	u32 sum = 0;
	int i;

	for (i = 0; i < 8; i++)
		sum += READ_ONCE(loops[i]);
	return sum;
}

/* True once no parked core has woken for 2 ms */
static bool cores_quiet(void)
{
	u32 before;
	int i;

	for (i = 0; i < 10; i++) {
		before = all_loops();
		mdelay(6);
		if (all_loops() == before)
			return true;
	}
	return false;
}

/*
 * What the core power controller is told before the chip sleeps: 0 = pause (Android, light idle),
 * 1 = only core 0 is there (Android, full sleep), 2 = no core is there.
 */
static uint handoff = 1;
module_param(handoff, uint, 0644);

static bool core0_down, core0_back;

static int controller_off(void)
{
	if (!handoff)
		return mcdi_pause(true);
	writel(handoff == 1 ? 1 : 0, mcdi + 4 * 7);
	readl(mcdi + 4 * 7);
	udelay(100);
	return 0;
}

static int controller_on(void)
{
	if (!handoff)
		return mcdi_pause(false);
	writel(0xff, mcdi + 4 * 7);
	readl(mcdi + 4 * 7);
	udelay(100);
	return 0;
}

/*
 * The shared alarm that wakes switched-off cores also wakes the chip, so it is stopped for the sleep. Afterwards it
 * fires at once, and the kernel sets it anew.
 */
static void __iomem *alarm;
static uint sources = 1;	/* what may wake the chip; 1 = its own clock, 0 = as Android */
module_param(sources, uint, 0644);

static void alarm_stop(void)
{
	writel(BIT(4) | BIT(0), alarm);
	writel(0, alarm);
}

static void alarm_restart(void)
{
	writel(BIT(0), alarm);
	writel(1300, alarm + 4);	/* 0.1 ms */
	writel(BIT(0) | BIT(1), alarm);
}

static int chip_down(void)
{
	unsigned long wake = sip(SIP_GET_PWRCTRL, 0x11, 0xc, 0);
	int i, ret;

	step(2);
	res.pause = controller_off();
	if (res.pause) {
		controller_on();
		return -EBUSY;
	}
	res.uart = uart_sleep(true);
	alarm_stop();
	sip(SIP_SET_PWRCTRL, 0x11, 13, sources);
	res.set[0] = sip(SIP_GET_PWRCTRL, 0x11, 13, 0);
	step(3);
	if (deep == 4) {
		ports_say("now");
		if (helper && (readl(spm + 0x338) & 0xc) == 0 && (readl(spm + 0x334) & 0xc) == 0xc) {
			helper_domain(false);
			ports_say("helper off");
			helper_domain(true);
			ports_say("helper on again");
		}
		res.ipi_in = ipi_send(2, 9);
		mdelay(test_ms);
		ret = 0;
	} else if (deep == 2) {
		res.ipi_in = ipi_send(0, 0);
		sip(SIP_SPM_ARGS, 8, 1, 30);
		sip(SIP_SLEEP_ARGS, 0x80098 | keep, flags1, wake_s * 32768UL);
		/* Only after the line above, which puts Android's wake sources back. */
		sip(SIP_SET_PWRCTRL, 0x11, 12, sources ?: wake);
		sip(SIP_SET_PWRCTRL, 0x11, 13, sources);
		if (observe) {
			/* The big cluster stays on, so it has to be left out of the idle check. */
			res.set[0] = sip(SIP_SET_PWRCTRL, 0x11, 18, 1);
			res.set[1] = sip(SIP_SET_PWRCTRL, 0x11, 19, 1);
		}
		step(5);
		smp_store_release(&core0_down, true);
		ret = core_down(CHIP_SLEEP);
	} else {
		res.ipi_in = ipi_send(2, 9);
		sip(SIP_DPIDLE_ARGS, 0x100098 | keep, flags1, 0);
		sip(SIP_WAKE_ARGS, wake_s * 32768UL, sources ?: wake, 0);
		if (observe) {
			/* The big cluster stays on, so it has to be left out of the idle check. */
			res.set[0] = sip(SIP_SET_PWRCTRL, 0x11, 18, 1);
			res.set[1] = sip(SIP_SET_PWRCTRL, 0x11, 19, 1);
		}
		step(5);
		smp_store_release(&core0_down, true);
		ret = core_down(CHIP_DPIDLE);
	}
	for (i = 0; i < ARRAY_SIZE(res_regs); i++)
		res.regs[i] = readl(spm + res_regs[i]);
	smp_store_release(&core0_back, true);
	writel(ret, notes - 12);
	writel(res.regs[0], notes - 8);
	writel(res.regs[1], notes - 4);
	writel(res.regs[5], notes + 4);
	writel(res.regs[7], notes + 8);
	step(8);
	res.ipi_out = ipi_send(deep == 2 ? 1 : 3, deep == 2 ? 0 : 9);
	uart_sleep(false);
	alarm_restart();
	step(9);
	res.unpause = controller_on();
	step(10);
	return ret;
}

/*
 * Runs on every core but the first, until released. From a task, not from an interrupt: while one is being
 * handled, the call back would not get through.
 */
static void park(struct work_struct *work)
{
	unsigned long flags;
	u32 ctl, pctl;
	u64 cval, pval;
	int me;

	local_irq_save(flags);
	me = smp_processor_id();
	cval = read_sysreg(cntv_cval_el0);
	pval = read_sysreg(cntp_cval_el0);
	ctl = read_sysreg(cntv_ctl_el0);
	pctl = read_sysreg(cntp_ctl_el0);
	write_sysreg(0, cntv_ctl_el0);
	write_sysreg(0, cntp_ctl_el0);
	isb();
	atomic_or(BIT(me), &parked);
	while (!smp_load_acquire(&release)) {
		if (me == 4 && cluster)
			last_of_cluster();
		else if (me > 4 && cluster && !observe)
			core_down(CLUSTER_OFF);
		else if (me < 4)
			/*
			 * The firmware takes a cluster off the memory bus only if all its cores asked for that. Without it the
			 * little cluster never counts as idle, and core 0 waits forever for its power to be cut.
			 */
			core_down(CLUSTER_OFF);
		else
			core_down(CORE_OFF);
		loops[me]++;
	}
	write_sysreg(cval, cntv_cval_el0);
	write_sysreg(pval, cntp_cval_el0);
	write_sysreg(ctl, cntv_ctl_el0);
	write_sysreg(pctl, cntp_ctl_el0);
	isb();
	atomic_andnot(BIT(me), &parked);
	local_irq_restore(flags);
}
static struct work_struct park_work[8];

/* Test help: core 4 stays awake, writes down what the power manager does, and calls core 0 in the end. */
static const u16 seen_regs[] = { 0x13c, 0x178, 0x134, 0x130, 0x604, 0x600, 0x17c, 0x170, 0x0b0, 0x158, 0x180, 0x184, 0x028, 0x018, 0x104 };
static int seen_n;

/* The recorder: 30 lines of 6 words in memory that survives a watchdog restart; line 30 is the latest state. */
static const u16 full_regs[] = {
	0x000, 0x004, 0x008, 0x00c, 0x010, 0x014, 0x018, 0x01c, 0x020, 0x024, 0x028, 0x02c, 0x030, 0x034,
	0x0a8, 0x0ac, 0x0b0, 0x0b4, 0x0b8, 0x0bc, 0x0c0, 0x0c4, 0x0c8,
	0x100, 0x104, 0x108, 0x10c, 0x110, 0x114, 0x118, 0x11c, 0x120, 0x124, 0x128, 0x12c, 0x130, 0x134, 0x138, 0x13c,
	0x140, 0x144, 0x148, 0x14c, 0x150, 0x154, 0x158, 0x15c, 0x160, 0x164, 0x168, 0x16c, 0x170, 0x174, 0x178, 0x17c,
	0x180, 0x184, 0x41c, 0x420, 0x424, 0x570, 0x574, 0x5f8,
	0x600, 0x604, 0x608, 0x60c, 0x610, 0x614, 0x618, 0x61c, 0x620, 0x624, 0x628, 0x62c, 0x630, 0x634, 0x638, 0x63c,
};
/* A second list, by address: core 0's part of the interrupt controller, cluster settings, core power, mailbox. */
static const u32 near_regs[] = {
	0x0c000000, 0x0c100014, 0x0c100000, 0x0c11009c, 0x0c110100, 0x0c000118, 0x0c000218,
	0x0c53002c, 0x0c530038, 0x0c53003c, 0x0c530758, 0x0c530b00, 0x0c530b40, 0x0c530b44,
	0x0c530b58, 0x0c530b5c, 0x0c530660, 0x0c532008, 0x0c532200, 0x0c532728, 
	0x10006200, 0x10006204, 0x10006208, 0x1000620c, 0x10006210, 0x10006214, 0x10006218, 0x1000621c, 0x10006290,
	0x10006158, 0x10006180, 0x10006184, 0x1000613c, 0x10006608, 0x10006420,
	0x1048000c, 0x10480010, 0x10480014, 0x10480018, 0x1048001c, 0x10480020,
	0x10480030, 0x10480034, 0x10480040, 0x10480044, 
	/* What the power manager waits for, whose power it cuts, and what it sees as idle. */
	0x100060c0, 0x100060c4, 0x10006014, 0x10006530, 0x10006534, 0x10006538, 0x1000653c, 0x10006540, 0x10006544, 0x10006548, 0x1000654c,
	0x10006570, 0x10006574, 0x10006178, 0x1000617c, 0x10006170, 0x10006600, 0x10006604,
	/* Core 0's debug block: power and reset state, then where it is, a few times over. */
	0x0d410314, 0x0d4100a0, 0x0d4100a8, 0x0d4100ac, 0x0d410314, 0x0d4100a0, 0x0d4100a8, 0x0d4100ac,
	0x0d4100a0, 0x0d4100a0, 0x0d4100a0, 0x0d410088,
};
static void __iomem *debug0;

/* Where core 0 is can only be read while the core has power. */
static u32 near_read(int i, void __iomem *at)
{
	if (near_regs[i] >> 16 == 0x0d41 && near_regs[i] != 0x0d410314 && !(readl(debug0 + 0x314) & 1))
		return 0x0ff0ff;
	if (near_regs[i] >> 16 == 0x0d41)
		readl(at);
	return readl(at);
}

static void __iomem *near_at[ARRAY_SIZE(near_regs)];
/* Tests: cores the power manager need not wait for (one bit each), taken off its list by the watching core. */
static uint nowait;
module_param(nowait, uint, 0644);
/* Tests: idle signals of whole clusters to ignore, added to the firmware's choice (2 little, 4 big, 16 both). */
static uint nocluster;
module_param(nocluster, uint, 0644);
static uint snap_us = 2000;
module_param(snap_us, uint, 0644);
/* Tests: the debug block's clock, needed for look=1; has to be given when the module is loaded. */
static bool dbgclk;
module_param(dbgclk, bool, 0444);
static bool look;
module_param(look, bool, 0644);
static u32 full_then[ARRAY_SIZE(full_regs)];
static void note_line(int n, u32 us, const u32 *v)
{
	void __iomem *at = notes - 0x380 + 0x520 + 24 * n;

	writel(us, at);
	writel(v[0] | v[3] << 16, at + 4);	/* place, and the wake reason so far */
	writel(v[2], at + 8);
	writel(v[4], at + 12);
	writel(v[6], at + 16);
	writel(v[10], at + 20);
}

static void observer(struct work_struct *work)
{
	u32 hz = read_sysreg(cntfrq_el0) / 1000000, now, i, j, end = (wake_s + 3) * 1000000;
	static u32 last[ARRAY_SIZE(seen_regs)], place[64];
	int places = 0;
	bool dumped = false;
	unsigned long flags;
	bool diff, back;
	u64 t0;

	local_irq_save(flags);
	atomic_or(BIT(4), &parked);
	while (!smp_load_acquire(&core0_down))
		cpu_relax();
	t0 = read_sysreg(cntvct_el0);
	for (i = 0; i < (0x800 - 0x520) / 4; i++)
		writel(0, notes - 0x380 + 0x520 + 4 * i);
	do {
		u32 v[ARRAY_SIZE(seen_regs)];

		now = (u32)((read_sysreg(cntvct_el0) - t0) / hz);
		/* The firmware fills the list in while core 0 goes down, so it is corrected as often as needed. */
		if (nocluster && readl(spm + 0x570) && (readl(spm + 0x014) & nocluster) != nocluster)
			writel(readl(spm + 0x014) | nocluster, spm + 0x014);
		if (sources && readl(spm + 0x570) && readl(spm + 0x0c4) != ~sources)
			writel(~sources, spm + 0x0c4);
		for (i = 0; i < 8; i++)
			if (nowait & BIT(i) && readl(spm + 0x530 + 4 * i))
				writel(0, spm + 0x530 + 4 * i);
		for (i = 0; i < ARRAY_SIZE(seen_regs); i++)
			v[i] = readl(spm + seen_regs[i]);
		v[0] &= 0xffff;
		if (look) {
			v[2] = 0;
			v[4] = readl(debug0 + 0x314);
			v[6] = v[4] & 1 ? readl(debug0 + 0xa0) : 0;
			v[10] = v[4] & 1 ? readl(debug0 + 0xa8) : 0;
		}
		diff = !seen_n || (v[2] ^ last[2]) & ~0x02040000 || v[4] != last[4] || (!look && (v[6] != last[6] || v[10] != last[10]));
		if (seen_n && (v[0] == 0x849) != (last[0] == 0x849))
			diff = true;	/* every time it goes in or comes out */
		for (i = 0; i < places && place[i] != v[0]; i++)
			;
		if (i == places && places < 64) {
			place[places++] = v[0];
			diff = true;
		}
		if (diff && seen_n < 13)
			note_line(seen_n++, now, v);
		memcpy(last, v, sizeof(v));
		if (now > snap_us && !dumped) {
			dumped = true;
			for (i = 0; i < ARRAY_SIZE(full_regs) && !look; i++)
				writel(readl(spm + full_regs[i]), notes - 0x380 + 0x680 + 4 * i);
			for (i = 0; i < ARRAY_SIZE(near_regs) && look; i++)
				{
				writel(near_read(i, near_at[i]), notes - 0x380 + 0x680 + 4 * i);
				udelay(3);
			}
		}
		back = smp_load_acquire(&core0_back);
		isb();
	} while (!back && now < end);
	for (i = 0; i < 300 && !back; i++) {
		kick(0);
		udelay(1000);
		back = smp_load_acquire(&core0_back);
	}
	if (!back) {
		gic_back();
		uart_sleep(false);
		writel(0xff, mcdi + 4 * 7);
		writel(0, mcdi + 4 * 6);
		smp_store_release(&release, 1);
		for (i = 0; i < 100; i++) {
			for (j = 1; j < 8; j++)
				if (atomic_read(&parked) & BIT(j))
					kick(j);
			udelay(1000);
		}
	}
	atomic_andnot(BIT(4), &parked);
	local_irq_restore(flags);
	pr_info("a9-sleep: core 0 %s after %u us, others left 0x%x, %d changes\n", back ? "back" : "LOST", now, atomic_read(&parked), seen_n);
}

/* On the first core: parks the others, puts the chip to sleep, and calls the others back. */
static void all_down(void)
{
	u32 ctl, pctl, others = 0xfe;
	unsigned long flags;
	u64 cval, pval;
	int cpu, i;

	for (cpu = 1; cpu < 8; cpu++) {
		INIT_WORK(&park_work[cpu], cpu == 4 && observe ? observer : park);
		queue_work_on(cpu, system_highpri_wq, &park_work[cpu]);
	}
	/* Interrupts stay on until all are there, as they may need this core on their way. */
	for (i = 0; i < 20000 && atomic_read(&parked) != others; i++)
		udelay(1);
	local_irq_save(flags);
	cval = read_sysreg(cntv_cval_el0);
	pval = read_sysreg(cntp_cval_el0);
	ctl = read_sysreg(cntv_ctl_el0);
	pctl = read_sysreg(cntp_ctl_el0);
	write_sysreg(0, cntv_ctl_el0);
	write_sysreg(0, cntp_ctl_el0);
	isb();
	res.t0 = read_sysreg(cntvct_el0);
	res.power[0] = readl(spm + 0x180);
	res.power[1] = readl(spm + 0x184);
	if (atomic_read(&parked) != others) {
		res.ret = -ETIMEDOUT;
	} else {
		mdelay(2);
		/* Other interrupts would wake the parked cores. One that is awake would leave the chip half asleep. */
		if (mask || deep < 3)
			gic_only_spm();
		if (!cores_quiet())
			res.ret = -EBUSY;
		else if (deep == 3)
			mdelay(test_ms);
		else
			res.ret = chip_down();
		res.cores = readl(mcdi + 4 * 8);
		res.clus[0] = readl(mcdi + 4 * 11);
		res.clus[1] = readl(spm + 0x180);
		res.top[0] = readl(spm + 0x200);
		res.top[1] = readl(spm + 0x214);
		res.top[2] = readl(spm + 0x184);
		res.top[3] = readl(spm + 0x218);
		if (mask || deep < 3)
			gic_back();
	}
	res.t1 = read_sysreg(cntvct_el0);
	res.wdt = readl(wdt + WDT_MODE);
	if (net)
		feed();
	step(11);
	smp_store_release(&release, 1);
	/* A call can get lost while a core is just going down, so it is repeated. */
	for (i = 0; i < 200 && atomic_read(&parked); i++) {
		for (cpu = 1; cpu < 8; cpu++)
			if (atomic_read(&parked) & BIT(cpu))
				kick(cpu);
		udelay(1000);
	}
	res.calls = i;
	res.stuck = atomic_read(&parked);
	step(12);
	res.end[0] = readl(mcdi + 4 * 8);
	res.end[1] = readl(gicr + 0x20000 + 0x14);
	res.end[2] = readl(gicr + 0x20000 + 0x10200);
	res.end[3] = readl(gicr + 0x20000 + 0x10100);
	write_sysreg(cval, cntv_cval_el0);
	write_sysreg(pval, cntp_cval_el0);
	write_sysreg(ctl, cntv_ctl_el0);
	write_sysreg(pctl, cntp_ctl_el0);
	isb();
	local_irq_restore(flags);
}

static int go_deep(void)
{
	int ret = 0;

	/* Without the cores named to the power controller (a9-idle does that), none of them comes back. */
	if (readl(mcdi + 4 * 7) != 0xff || readl(mcdi + 4 * 12)) {
		pr_err("a9-sleep: a9-idle is not running, not sleeping\n");
		return -EPERM;
	}
	if ((!spm_ready && deep != 3) || num_online_cpus() != 8 || (net && wake_s > 27))
		return -EPERM;
	/* Short tries get a short watchdog. */
	if (net && wake_s <= 6) {
		writel(0x5000 | 8, wdt + 4);
		feed();
	}
	/* Longer ones the longest it can count, 32 s. */
	if (net && wake_s > 15) {
		writel(0xffe0 | 8, wdt + 4);
		feed();
	}
	atomic_set(&parked, 0);
	release = 0;
	core0_down = core0_back = false;
	seen_n = 0;
	memset(loops, 0, sizeof(loops));
	memset(&res, 0, sizeof(res));
	if (observe) {
		int i;

		show_settings();
		for (i = 0; i < ARRAY_SIZE(full_regs); i++)
			full_then[i] = !look ? readl(spm + full_regs[i]) : i < ARRAY_SIZE(near_regs) ? near_read(i, near_at[i]) : 0;
		for (i = 0; i < ARRAY_SIZE(full_regs); i += 8)
			pr_info("a9-sleep: full %d: %*ph\n", i, (int)min(32, 4 * ((int)ARRAY_SIZE(full_regs) - i)), full_then + i);
		msleep(800);
	}
	preempt_disable();
	if (smp_processor_id())
		ret = -EXDEV;
	else
		all_down();
	preempt_enable();
	step(13);
	if (net && (wake_s <= 6 || wake_s > 15)) {
		writel(0xc800 | 8, wdt + 4);
		feed();
	}
	if (quiet_stall)
		quiet_stall();
	last_ms = (u32)((res.t1 - res.t0) / (read_sysreg(cntfrq_el0) / 1000));
	wake_why = res.regs[1];
	pr_info("a9-sleep: deep %d: result %d/%d, %u ms, message in %d out %d, pause %d/%d\n", deep, ret, res.ret,
		last_ms, res.ipi_in, res.ipi_out, res.pause, res.unpause);
	pr_info("a9-sleep: assert 0x%x why 0x%x ext 0x%x raw 0x%x misc 0x%x timer %u r13 0x%x idle 0x%x req 0x%x event 0x%x debug 0x%x 0x%x\n",
		res.regs[0], res.regs[1], res.regs[2], res.regs[3], res.regs[4], res.regs[5], res.regs[6],
		res.regs[7], res.regs[8], res.regs[9], res.regs[10], res.regs[11]);
	pr_info("a9-sleep: blocks on 0x%x, cores 0x%x, called back in %d ms, stuck 0x%x, serial %d, wake-ups while parked %u %u %u %u %u %u %u\n",
		res.power[0] & res.power[1], res.cores, res.calls, res.stuck, res.uart, loops[1], loops[2], loops[3],
		loops[4], loops[5], loops[6], loops[7]);
	pr_info("a9-sleep: big cluster went off %u times, blocks then 0x%x 0x%x, clusters 0x%x 0x%x, core 4 0x%x\n", res.clus[0], res.clus[1], res.top[2], res.top[0], res.top[1], res.top[3]);
	if (res.stuck) {
		pr_err("a9-sleep: cores 0x%x now; core 1: waker 0x%x pending 0x%x enabled 0x%x; restarting\n",
			res.end[0], res.end[1], res.end[2], res.end[3]);
		show_controller("stuck");
		writel(0xff, mcdi + 4 * 7);
		writel(0, mcdi + 4 * 12);
		msleep(200);
		pr_err("a9-sleep: still stuck after naming the cores again: 0x%x\n", atomic_read(&parked));
		msleep(1500);
		emergency_restart();
	}
	for (ret = 1; ret < 8; ret++)
		flush_work(&park_work[ret]);
	ret = 0;
	return ret ?: res.ret;
}

/* Runs one of the tests without the rest of the sleep; has to be written from the first core. */
static int try_set(const char *val, const struct kernel_param *kp)
{
	int ret = -EINVAL;

	if (spm && (deep >= 3 || observe))
		ret = go_deep();
	return ret;
}
static const struct kernel_param_ops try_ops = { .set = try_set };
module_param_cb(try, &try_ops, NULL, 0200);

static struct device *ufs;
static int marked;

static int leave_out(struct device *dev, void *on)
{
	pm_runtime_get_sync(dev);
	dev_pm_syscore_device(dev, true);
	marked++;
	device_for_each_child(dev, on, leave_out);
	return 0;
}

static int still_marked(struct device *dev, void *data)
{
	int *bad = data;

	if (!dev->power.syscore || pm_runtime_suspended(dev))
		(*bad)++;
	device_for_each_child(dev, data, still_marked);
	return 0;
}

/*
 * The storage stays awake, but its interrupt does not arrive while the phone sleeps. A write that is still under way then
 * never seems to end, and after 30 seconds Linux resets the storage in the middle of a sleep, which it does not survive.
 * So everything under way has to finish first, and new requests wait until the interrupts are back.
 */
static bool gate_closed;

static void storage_gate_open(void)
{
	struct ufs_hba *hba = dev_get_drvdata(ufs);
	struct scsi_device *sdev;

	if (!gate_closed)
		return;
	gate_closed = false;
	shost_for_each_device(sdev, hba->host)
		blk_mq_unfreeze_queue_non_owner(sdev->request_queue);
}

static int storage_gate_close(void)
{
	struct ufs_hba *hba = dev_get_drvdata(ufs);
	struct scsi_device *sdev;
	bool late = false;

	shost_for_each_device(sdev, hba->host)
		blk_freeze_queue_start_non_owner(sdev->request_queue);
	gate_closed = true;
	shost_for_each_device(sdev, hba->host)
		if (!late && !blk_mq_freeze_queue_wait_timeout(sdev->request_queue, 5 * HZ))
			late = true;
	if (!late && !hba->outstanding_reqs && !hba->outstanding_tasks)
		return 0;
	pr_err("a9-sleep: the storage is still busy (0x%lx, 0x%lx), not sleeping\n", hba->outstanding_reqs, hba->outstanding_tasks);
	storage_gate_open();
	return -EBUSY;
}

/* Refuses to sleep when any storage device would be asked to. */
static int sleep_begin(void)
{
	int bad = 0;

	still_marked(ufs, &bad);
	if (bad) {
		pr_err("a9-sleep: %d storage devices are not protected, not sleeping\n", bad);
		return -EPERM;
	}
	bad = storage_gate_close();
	if (bad)
		return bad;
	if (net)
		feed();
	return 0;
}

static bool was_deep;
static uint gap_ms = 20;	/* between two sleeps in a row */
module_param(gap_ms, uint, 0644);
static uint slices, max_slices = 1;	/* 0 = until something else wakes the phone */
module_param(max_slices, uint, 0644);
module_param(slices, uint, 0444);

/*
 * Linux switches the display's power off in the last step of putting devices to sleep, and its blocks lose their registers,
 * which only the bootloader ever sets up. They are read before that step and written back once the power is on again. The link to the panel is idle at that time, so nothing has to be started again.
 */
static const struct display_block {
	const char *name;
	u32 base, from, to;
	u32 skip[4];	/* status and trigger registers; 0 ends the list, register 0 of the link is left out by "from" */
	u32 last;	/* the register that switches the block on, written after the others; 0 = none */
} display_blocks[] = {
	{ "routing",	0x14000000, 0xf00, 0x1000 },
	{ "bus",	0x14019000, 0x100, 0x104 },
	{ "bus",	0x14019000, 0x220, 0x240 },
	{ "bus",	0x14019000, 0x300, 0x304 },
	{ "bus",	0x14019000, 0x444, 0x448 },
	{ "port",	0x14017000, 0x010, 0x044 },
	{ "port",	0x14017000, 0x200, 0x228 },
	{ "port",	0x14017000, 0x380, 0x3a8 },
	{ "ovl0",	0x14008000, 0x004, 0xfc0, { 0x008, 0x014 }, 0x00c },
	{ "ovl2l",	0x14009000, 0x004, 0xfc0, { 0x008, 0x014 }, 0x00c },
	{ "rdma0",	0x1400b000, 0x000, 0x100, { 0x004 }, 0x010 },
	{ "color",	0x1400e000, 0x000, 0xd00 },
	{ "ccorr",	0x1400f000, 0x000, 0x100, { 0x004, 0x00c } },
	{ "aal",	0x14010000, 0x000, 0x500, { 0x004, 0x00c } },
	{ "gamma",	0x14011000, 0x000, 0x1000, { 0x004, 0x00c } },
	{ "dither",	0x14012000, 0x000, 0x200, { 0x004, 0x00c } },
	{ "link",	0x14014000, 0x008, 0x200, { 0x00c } },
	{ "mutex",	0x14016000, 0x000, 0x100, { 0x004, 0x024 }, 0x020 },
};
static void __iomem *display_at[ARRAY_SIZE(display_blocks)], *mmsys;
static u32 *display_kept[ARRAY_SIZE(display_blocks)], mm_gates[2];
static bool display = true;
module_param(display, bool, 0644);
static uint display_say;	/* how many of those to name in the log */
module_param(display_say, uint, 0644);
static uint display_left;	/* registers that differed after the last restore */
module_param(display_left, uint, 0444);

static int display_init(void)
{
	int i;

	mmsys = ioremap(0x14000000, 0x1000);
	if (!mmsys)
		return -ENOMEM;
	for (i = 0; i < ARRAY_SIZE(display_blocks); i++) {
		const struct display_block *b = &display_blocks[i];

		display_at[i] = ioremap(b->base, 0x1000);
		display_kept[i] = kzalloc(b->to - b->from, GFP_KERNEL);
		if (!display_at[i] || !display_kept[i])
			return -ENOMEM;
	}
	return 0;
}

static bool display_skips(const struct display_block *b, u32 reg)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(b->skip) && b->skip[i]; i++)
		if (b->skip[i] == reg)
			return true;
	return false;
}

static void display_save(void)
{
	int i;
	u32 r;

	mm_gates[0] = readl(mmsys + 0x100);
	mm_gates[1] = readl(mmsys + 0x110);
	for (i = 0; i < ARRAY_SIZE(display_blocks); i++)
		for (r = display_blocks[i].from; r < display_blocks[i].to; r += 4)
			display_kept[i][(r - display_blocks[i].from) / 4] = readl(display_at[i] + r);
}

static void display_restore(void)
{
	int i, lost = 0;
	u32 r;

	/* Clocks first: a set bit means stopped, and each has a register that only starts */
	writel(~mm_gates[0], mmsys + 0x108);
	writel(~mm_gates[1], mmsys + 0x118);
	udelay(10);
	for (i = 0; i < ARRAY_SIZE(display_blocks); i++) {
		const struct display_block *b = &display_blocks[i];
		u32 *kept = display_kept[i];

		for (r = b->from; r < b->to; r += 4) {
			u32 want = kept[(r - b->from) / 4];

			if (display_skips(b, r) || (b->last && r == b->last) || readl(display_at[i] + r) == want)
				continue;
			writel(want, display_at[i] + r);
			lost++;
		}
		if (b->last)
			writel(kept[(b->last - b->from) / 4], display_at[i] + b->last);
	}
	udelay(100);
	display_left = 0;
	for (i = 0; i < ARRAY_SIZE(display_blocks); i++) {
		const struct display_block *b = &display_blocks[i];

		for (r = b->from; r < b->to; r += 4) {
			u32 want = display_kept[i][(r - b->from) / 4], now = readl(display_at[i] + r);

			if (display_skips(b, r) || now == want)
				continue;
			if (display_left++ < display_say)
				pr_info("a9-sleep: %s 0x%03x is 0x%x, was 0x%x\n", b->name, r, now, want);
		}
	}
	pr_info("a9-sleep: display: %d registers written back, %u still differ, clocks 0x%x 0x%x\n", lost, display_left,
		readl(mmsys + 0x100) ^ mm_gates[0], readl(mmsys + 0x110) ^ mm_gates[1]);
}

static bool display_saved;

/*
 * The first stream of pictures after the power was off gets stuck, and only a reset of the link frees it. So streams are
 * tried here, while the panel sleeps and shows nothing, until one runs and ends as it should.
 */
static void display_first_stream(void)
{
	void __iomem *link = ioremap(0x14014000, 0x200), *ovl = ioremap(0x14008000, 0x300);
	u32 mode, status = 0, places = 0, last = 0, now;
	int try, i;

	if (!link || !ovl)
		goto out;
	mode = readl(link + 0x14);
	for (try = 1; try <= 5; try++) {
		writel((mode & ~3) | 1, link + 0x14);
		writel(0, link);
		writel(1, link);
		msleep(40);
		for (i = places = 0; i < 20; i++) {
			now = readl(ovl + 0x244);	/* the place in the picture it is at */
			places += now != last;
			last = now;
			udelay(200);
		}
		writel(0, link + 0x0c);
		writel(0, link);
		writel(mode & ~3, link + 0x14);
		msleep(40);
		status = readl(link + 0x0c);
		if (places > 5 && !(status & BIT(31)) && (status & BIT(3)))
			break;
		writel(readl(link + 0x10) | 1, link + 0x10);
		udelay(20);
		writel(readl(link + 0x10) & ~1, link + 0x10);
	}
	pr_info("a9-sleep: first stream ran at try %d, link status 0x%x, %u places\n", try, status, places);
	if (mode & 3) {
		writel(mode, link + 0x14);
		writel(1, link);
	}
out:
	if (link)
		iounmap(link);
	if (ovl)
		iounmap(ovl);
}

static void sleep_devices_back(void)
{
	storage_gate_open();
	if (display_saved) {
		display_restore();
		display_first_stream();
	}
	display_saved = false;
}

static int sleep_devices_done(void)
{
	if (display) {
		display_save();
		display_saved = true;
	}
	pr_info("a9-sleep: devices asleep\n");
	return stage < 2 ? -EAGAIN : 0;
}

static int sleep_late(void)
{
	int i;

	if (stage < 3) {
		pr_info("a9-sleep: interrupts off, turning back\n");
		return -EAGAIN;
	}
	pr_info("a9-sleep: all devices asleep, watchdog mode 0x%x length 0x%x\n",
		readl(wdt + WDT_MODE), readl(wdt + WDT_LENGTH));
	if (net)
		feed();
	was_deep = false;
	slices = 0;
	writel(0, notes + 0x28);
	/*
	 * One sleep after the other for as long as only the chip's own clock ends them, with all devices left asleep. The
	 * watchdog cannot be switched off for long: past its 25 s the firmware restarts the phone on waking, even if the
	 * driver had stopped it. So it stays on, and also catches a sleep that does not end.
	 */
	while (deep && !pm_wakeup_pending()) {
		int ret = go_deep();

		if (ret)
			return ret < 0 ? ret : -EIO;
		was_deep = true;
		slices++;
		writel(slices, notes + 0x28);
		if (deep != 1 || res.regs[1] != 1 || (max_slices && slices >= max_slices))
			break;
		/* The power manager has to be back at its waiting place first. */
		for (i = 0; i < 100 && (readl(spm + 0x13c) & 0xffff) != 0xb79; i++)
			mdelay(1);
		if (i || slices == 1)
			pr_info("a9-sleep: ready again after %d ms, place 0x%x\n", i, readl(spm + 0x13c) & 0xffff);
		mdelay(gap_ms);
	}
	pr_info("a9-sleep: %u sleeps in a row, ended by 0x%x\n", slices, res.regs[1]);
	return 0;
}

static bool sleep_wake(void)
{
	return was_deep || pm_wakeup_pending();
}

static void sleep_early(void)
{
	pr_info("a9-sleep: awake, watchdog mode on return 0x%x, now 0x%x\n", res.wdt, readl(wdt + WDT_MODE));
	feed();
}

static const struct platform_s2idle_ops sleep_ops = {
	.begin = sleep_begin, .prepare = sleep_devices_done, .prepare_late = sleep_late, .wake = sleep_wake, .restore_early = sleep_early, .restore = sleep_devices_back,
	.end = storage_gate_open,	/* for a sleep that was given up early */
};

static int __init a9_sleep_init(void)
{
	struct kprobe find = { .symbol_name = "kallsyms_lookup_name" };
	unsigned long (*lookup)(const char *name);
	int ret, i;

	if (!of_machine_is_compatible("mediatek,mt6771"))
		return -ENODEV;
	ret = register_kprobe(&find);
	if (ret)
		return ret;
	lookup = (void *)find.addr;
	unregister_kprobe(&find);
	set_ops = (void *)lookup("s2idle_set_ops");
	if (!set_ops)
		return -ENOENT;
	ufs = bus_find_device_by_name(&platform_bus_type, NULL, "11270000.ufs");
	if (!ufs)
		return -ENODEV;
	notes = ioremap(0x11d000, 0x1000);
	if (!notes)
		return -ENOMEM;
	notes += 0x380;
	ret = display_init();
	if (ret)
		return ret;
	wdt = ioremap(WDT_BASE, 0x100);
	if (!wdt)
		return -ENOMEM;
	core_suspend = (void *)lookup("psci_cpu_suspend_enter");
	suspend_core = (void *)lookup("cpu_suspend");
	dcache_clean = (void *)lookup("dcache_clean_inval_poc");
	if (!suspend_core || !dcache_clean || first_init(lookup("cpu_resume") - kimage_voffset))
		return -ENOENT;
	kick = (void *)lookup("arch_smp_send_reschedule");
	quiet_stall = (void *)lookup("rcu_cpu_stall_reset");
	spm = ioremap(0x10006000, 0x1000);
	gicd = ioremap(0x0c000000, 0x1000);
	ipi = ioremap(0x10460000, 0x100);
	ipi_ctl = ioremap(0x10461000, 8);
	mcdi = ioremap(0x10480000, 0x100);
	gicr = ioremap(0x0c100000, 0x100000);
	uart = ioremap(0x11002000, 0x100);
	axi = ioremap(0x10001000, 0x400);
	if (!axi)
		return -ENOMEM;
	alarm = ioremap(0x10017040, 8);
	debug0 = ioremap(0x0d410000, 0x1000);
	if (!debug0)
		return -ENOMEM;
	if (dbgclk) {
		void __iomem *gate = ioremap(0x1000108c, 4);

		if (!gate)
			return -ENOMEM;
		writel(BIT(24), gate);	/* the debug block's clock on, until the next restart */
		iounmap(gate);
	}
	for (i = 0; i < ARRAY_SIZE(near_regs); i++) {
		near_at[i] = ioremap(near_regs[i], 4);
		if (!near_at[i])
			return -ENOMEM;
	}
	if (!core_suspend || !kick || !spm || !gicd || !ipi || !ipi_ctl || !mcdi || !gicr || !uart || !alarm)
		return -ENOMEM;
	gic_regs = min_t(int, (readl(gicd + 4) & 0x1f) + 1, 32);
	ret = register_kprobe(&wdt_probe);
	if (ret) {
		iounmap(wdt);
		return ret;
	}
	leave_out(ufs, NULL);
	set_ops(&sleep_ops);
	pr_info("a9-sleep: ready, %d storage devices left out\n", marked);
	return 0;
}
module_init(a9_sleep_init);

/* No exit: without the marks a sleep would cost the storage */
MODULE_DESCRIPTION("UMIDIGI A9 Pro: sleep");
MODULE_LICENSE("GPL");
