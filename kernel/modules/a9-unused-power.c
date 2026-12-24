// SPDX-License-Identifier: GPL-2.0-only
/*
 * Switches off the power domains the bootloader leaves on and nothing uses:
 * camera, image, video and AI blocks. The domain core turns a domain off when
 * its last user lets go, so each one is taken and released once. The display
 * domain is taken and kept, as the picture is shown without a display driver.
 * Afterwards the controller's state_synced file can be set to 1.
 */
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>

static struct platform_device *pdev, *screen;
static struct device *screen_domain;

static int a9_keep_screen(void)
{
	struct device_node *np = of_find_node_by_path("/soc/ovl@14008000");
	int ret;

	if (!np)
		return -ENODEV;
	screen = platform_device_register_simple("a9-screen-power", PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(screen)) {
		of_node_put(np);
		return PTR_ERR(screen);
	}
	/* Set late, so that no display driver binds to this helper */
	screen->dev.of_node = np;
	screen_domain = dev_pm_domain_attach_by_id(&screen->dev, 0);
	ret = IS_ERR_OR_NULL(screen_domain) ? -ENODEV : pm_runtime_resume_and_get(screen_domain);
	dev_info(&screen->dev, "display domain kept: %d\n", ret);
	return ret;
}

static int __init a9_unused_power_init(void)
{
	struct device_node *np = of_find_node_by_path("/unused-power");
	int i, n, ret;

	if (!np)
		return -ENODEV;
	ret = a9_keep_screen();
	if (ret) {
		of_node_put(np);
		return ret;
	}
	pdev = platform_device_alloc("a9-unused-power", PLATFORM_DEVID_NONE);
	if (!pdev) {
		of_node_put(np);
		return -ENOMEM;
	}
	pdev->dev.of_node = np;
	ret = platform_device_add(pdev);
	if (ret) {
		platform_device_put(pdev);
		return ret;
	}

	n = of_count_phandle_with_args(np, "power-domains", "#power-domain-cells");
	for (i = 0; i < n; i++) {
		struct device *d = dev_pm_domain_attach_by_id(&pdev->dev, i);
		const char *name = "?";

		of_property_read_string_index(np, "power-domain-names", i, &name);
		if (IS_ERR_OR_NULL(d)) {
			dev_warn(&pdev->dev, "%s: %ld\n", name, PTR_ERR(d));
			continue;
		}
		ret = pm_runtime_resume_and_get(d);
		if (!ret)
			ret = pm_runtime_put_sync_suspend(d);
		dev_info(&pdev->dev, "%s released: %d\n", name, ret);
		dev_pm_domain_detach(d, true);
	}
	return 0;
}

module_init(a9_unused_power_init);
MODULE_DESCRIPTION("Switches off unused power domains on the UMIDIGI A9 Pro");
MODULE_LICENSE("GPL");
