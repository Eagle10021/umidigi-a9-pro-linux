// SPDX-License-Identifier: GPL-2.0
/*
 * Battery level, fast charging and charge limit of the UMIDIGI A9 Pro. With both switched off the charging settings stay as
 * the bootloader left them (500 mA in, 500 mA into the battery, 4.35 V), except that no charging happens outside 0 to 50
 * degrees, as in the phone's Android.
 * Voltages come from the MT6370 charger, the battery current from the meter in the MT6358, which the bootloader starts.
 */
#include <linux/iio/consumer.h>
#include <linux/iio/iio.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/usb/gadget.h>
#include <linux/workqueue.h>

#define FG_CON0		0xd08	/* bit 0: meter is running */
#define FG_CON1		0xd0a	/* bits 0-3: hold and release the reading; bit 15: reading is held */
#define FG_CURRENT	0xd8a
#define FG_CHARGE_LOW	0xd14	/* charge that went through the meter, 32 bits with sign */
#define FG_CHARGE_HIGH	0xd16
#define ADC_REQUEST	0x1108	/* bit 3: battery thermometer */
#define ADC_BAT_TEMP	0x108e	/* bit 15: ready, 12 bits of 3.6 V */
#define CHG_CTRL2	0x112	/* bit 0: charge the battery; off, the phone still runs from the cable */
#define CHG_CTRL3	0x113	/* bits 2-7: current from the cable, 100 mA + 50 mA steps */
#define CHG_CTRL7	0x117	/* bits 2-7: current into the battery, 100 mA + 100 mA steps */
#define CHG_STAT1	0x150	/* bit 6: the voltage of the cable gives way */
#define SLOW_MA		500
#define FAST_MA		2000	/* what the phone's Android allows for a wall charger */
#define STEP_MA		250
#define LOW_VBUS	4600	/* mV */
#define CHG_STAT	0x14a	/* bits 6-7: ready, charging, full, fault */
#define UDC_NAME	"11201000.usb"
#define FULL_UAH	4150000
#define FULL_OCV	43300	/* 0.1 mV; charging ends at 4.35 V */
#define EMPTY_OCV	34500

/* Used charge (0.1 mAh), resting voltage (0.1 mV) and inner resistance (0.1 mOhm) at 25 degrees, from the phone's own data */
static const struct { int used, ocv, res; } curve[] = {
	{0, 44342, 1030}, {533, 44221, 1310}, {1066, 44109, 1303}, {1599, 44007, 1302},
	{2132, 43908, 1310}, {2665, 43802, 1303}, {3198, 43700, 1310}, {3731, 43594, 1307},
	{4264, 43483, 1303}, {4797, 43368, 1310}, {5330, 43250, 1300}, {5863, 43133, 1318},
	{6396, 43005, 1318}, {6929, 42878, 1310}, {7462, 42751, 1318}, {7995, 42621, 1318},
	{8528, 42494, 1325}, {9061, 42361, 1328}, {9594, 42230, 1325}, {10127, 42097, 1325},
	{10660, 41973, 1333}, {11193, 41843, 1340}, {11726, 41719, 1340}, {12259, 41589, 1350},
	{12792, 41465, 1350}, {13325, 41341, 1350}, {13858, 41220, 1365}, {14391, 41099, 1365},
	{14924, 40981, 1372}, {15457, 40863, 1373}, {15990, 40749, 1398}, {16523, 40637, 1410},
	{17056, 40525, 1410}, {17589, 40417, 1428}, {18122, 40308, 1440}, {18655, 40203, 1457},
	{19188, 40097, 1472}, {19721, 39992, 1488}, {20254, 39887, 1513}, {20787, 39769, 1520},
	{21320, 39620, 1473}, {21853, 39453, 1388}, {22386, 39310, 1333}, {22919, 39192, 1310},
	{23452, 39096, 1295}, {23985, 39012, 1293}, {24518, 38935, 1295}, {25051, 38857, 1285},
	{25584, 38786, 1287}, {26117, 38721, 1295}, {26650, 38653, 1280}, {27183, 38591, 1288},
	{27716, 38535, 1303}, {28249, 38476, 1303}, {28782, 38420, 1293}, {29315, 38374, 1318},
	{29848, 38333, 1230}, {30381, 38275, 1335}, {30914, 38228, 1340}, {31447, 38182, 1357},
	{31980, 38141, 1363}, {32513, 38098, 1373}, {33046, 38058, 1373}, {33579, 38017, 1380},
	{34112, 37977, 1388}, {34645, 37934, 1380}, {35178, 37884, 1373}, {35711, 37828, 1347},
	{36244, 37769, 1333}, {36777, 37713, 1325}, {37310, 37664, 1325}, {37843, 37605, 1318},
	{38376, 37549, 1310}, {38909, 37496, 1300}, {39442, 37450, 1303}, {39975, 37406, 1300},
	{40508, 37363, 1318}, {41041, 37307, 1325}, {41574, 37239, 1318}, {42107, 37171, 1325},
	{42640, 37106, 1325}, {43173, 37025, 1340}, {43706, 36935, 1310}, {44239, 36901, 1318},
	{44772, 36889, 1342}, {45305, 36873, 1363}, {45838, 36858, 1403}, {46371, 36830, 1465},
	{46904, 36765, 1528}, {47437, 36520, 1450}, {47970, 36033, 1432}, {48503, 35373, 1465},
	{49036, 34430, 1535},
};

static struct {
	struct platform_device *pdev;
	struct iio_dev *adc;
	struct regmap *pmic, *charger;
	struct power_supply *bat, *usb;
	struct delayed_work work;
	int uv, ua, vbus, ocv, percent, status, online;
} a9;

static int adc_mv(int number, int *mv)
{
	for (int i = 0; i < a9.adc->num_channels; i++) {
		struct iio_channel c = { .indio_dev = a9.adc, .channel = &a9.adc->channels[i] };

		if (c.channel->channel == number && c.channel->type == IIO_VOLTAGE)
			return iio_read_channel_processed(&c, mv);
	}
	return -ENODEV;
}

static DEFINE_MUTEX(meter);	/* one held reading at a time */

/*
 * Positive while charging. One step is 0.7477 mA with this phone's 5 mOhm resistor, one step of the
 * charge 0.000104 mAh. The charge counts from an arbitrary point; only differences mean something.
 */
static int read_meter(int *ua, int *uah)
{
	unsigned int v, low, high;
	int ret, end;

	mutex_lock(&meter);
	ret = regmap_read(a9.pmic, FG_CON0, &v);
	if (!ret && !(v & 1))
		ret = -ENODATA;
	if (ret)
		goto out;
	regmap_update_bits(a9.pmic, FG_CON1, 0xf, 0x1);
	ret = regmap_read_poll_timeout(a9.pmic, FG_CON1, v, v & BIT(15), 50, 20000);
	if (!ret)
		ret = regmap_read(a9.pmic, FG_CURRENT, &v);
	if (!ret && ua)
		*ua = (s16)v * 7477 / 10;
	if (!ret && uah) {
		ret = regmap_read(a9.pmic, FG_CHARGE_LOW, &low);
		if (!ret)
			ret = regmap_read(a9.pmic, FG_CHARGE_HIGH, &high);
		if (!ret)
			*uah = div_s64((s64)(s32)(high << 16 | low) * 103845, 1000000);
	}
	regmap_update_bits(a9.pmic, FG_CON1, 0xf, 0x8);
	end = regmap_read_poll_timeout(a9.pmic, FG_CON1, v, !(v & BIT(15)), 50, 20000);
	regmap_update_bits(a9.pmic, FG_CON1, 0xf, 0x0);
	ret = ret ?: end;
out:
	mutex_unlock(&meter);
	return ret;
}

static int between(int x, int x0, int x1, int y0, int y1)
{
	return x1 == x0 ? y0 : y0 + (x - x0) * (y1 - y0) / (x1 - x0);
}

static int used_at(int ocv, int *res)
{
	int i;

	for (i = 1; i < ARRAY_SIZE(curve) - 1 && curve[i].ocv > ocv; i++)
		;
	ocv = clamp(ocv, curve[i].ocv, curve[i - 1].ocv);
	if (res)
		*res = curve[i].res;
	return between(ocv, curve[i - 1].ocv, curve[i].ocv, curve[i - 1].used, curve[i].used);
}

static bool fast;
module_param(fast, bool, 0644);
MODULE_PARM_DESC(fast, "Take up to 2 A from a wall charger");
static int limit;
module_param(limit, int, 0644);
MODULE_PARM_DESC(limit, "Stop charging at this level in percent, 0 = off");
static int input_ma = SLOW_MA, temperature = INT_MIN;
module_param(input_ma, int, 0444);
module_param(temperature, int, 0444);

/* Resistance of the thermometer in the battery (10 kOhm, 3435 K), from -20 degrees in steps of 5 */
static const int ntc[] = {
	77523, 59606, 46290, 36290, 28704, 22897, 18410, 14916, 12171, 10000, 8269, 6881, 5759, 4847, 4101, 3488, 2981, 2559, 2207
};

static int read_temperature(int *celsius)
{
	unsigned int v;
	int mv, ohm, i, ret;

	ret = regmap_write(a9.pmic, ADC_REQUEST, BIT(3));
	if (!ret)
		ret = regmap_read_poll_timeout(a9.pmic, ADC_BAT_TEMP, v, v & BIT(15), 100, 20000);
	if (ret)
		return ret;
	mv = (v & 0xfff) * 3600 / 4096;
	/* The thermometer sits below 24 kOhm at 2.8 V. Close to either end it is missing or shorted. */
	if (mv < 50 || mv > 2600)
		return -ENODEV;
	ohm = mv * 24000 / (2800 - mv);
	for (i = 1; i < ARRAY_SIZE(ntc) - 1 && ntc[i] > ohm; i++)
		;
	ohm = clamp(ohm, ntc[i], ntc[i - 1]);
	*celsius = -20 + 5 * i - 5 * (ohm - ntc[i]) / (ntc[i - 1] - ntc[i]);
	return 0;
}

/* A computer has given the phone an address. Its port is only good for 500 mA. */
static bool at_computer(void)
{
	struct device *d = bus_find_device_by_name(&platform_bus_type, NULL, UDC_NAME), *g;
	bool yes = true;

	if (!d)
		return true;
	g = device_find_child_by_name(d, "gadget.0");
	if (g) {
		yes = dev_to_usb_gadget(g)->state >= USB_STATE_ADDRESS;
		put_device(g);
	}
	put_device(d);
	return yes;
}

static void set_current(int in, int into)
{
	/* The new values only take effect as limits, so the order does not matter */
	regmap_update_bits(a9.charger, CHG_CTRL3, 0xfc, (in - 100) / 50 << 2);
	regmap_update_bits(a9.charger, CHG_CTRL7, 0xfc, (into - 100) / 100 << 2);
	if (in != input_ma)
		pr_info("a9-battery: up to %d mA from the cable, %d mA into the battery\n", in, into);
	input_ma = in;
}

/* Returns how long until it should look again, in seconds. */
static int control(int vbus, int percent, bool online)
{
	static int most = FAST_MA, attached;
	static bool held, hot;
	unsigned int stat1 = 0;
	int t, room = FAST_MA, want;
	bool hold;

	if (!online) {
		most = FAST_MA;
		attached = 0;
		held = false;
	} else {
		attached++;
	}
	if (read_temperature(&t)) {
		temperature = INT_MIN;
		room = SLOW_MA;
	} else {
		temperature = t;
		/* A little apart, so it does not switch back and forth */
		hot = t < 0 || t >= 50 || (hot && (t < 3 || t >= 47));
		if (t < 10 || t >= 45)
			room = SLOW_MA;
		else if (t >= 42)
			room = 1000;
	}
	if (limit >= 50 && limit < 100)
		held = percent >= limit || (held && percent > limit - 3);
	else
		held = false;
	hold = online && (held || hot);
	regmap_update_bits(a9.charger, CHG_CTRL2, BIT(0), hold ? 0 : BIT(0));
	/* A computer needs a few seconds to say hello */
	if (!fast || !online || hold || attached < 4 || at_computer()) {
		if (input_ma != SLOW_MA)
			set_current(SLOW_MA, SLOW_MA);
		return online && attached < 5 ? 2 : 5;
	}
	regmap_read(a9.charger, CHG_STAT1, &stat1);
	if (input_ma > SLOW_MA && (vbus < LOW_VBUS || stat1 & BIT(6))) {
		most = max(input_ma - STEP_MA, SLOW_MA);
		pr_info("a9-battery: the charger gives way at %d mA (%d mV)\n", input_ma, vbus);
	}
	want = min3(input_ma + STEP_MA, most, room);
	if (want != input_ma)
		set_current(want, FAST_MA);
	return want < min(most, room) ? 1 : 5;
}

static void measure(struct work_struct *work)
{
	int mv, vbus, ua, res, ocv, full, empty, percent, status, online, again = 5;
	unsigned int stat;

	if (adc_mv(3, &mv) || adc_mv(0, &vbus) || read_meter(&ua, NULL) || regmap_read(a9.charger, CHG_STAT, &stat))
		goto next;
	used_at(a9.ocv ?: mv * 10, &res);
	ocv = mv * 10 - (ua / 1000) * res / 1000;
	a9.ocv = a9.ocv ? a9.ocv + (ocv - a9.ocv) / 8 : ocv;	/* short loads must not make the level jump */
	full = used_at(FULL_OCV, NULL);
	empty = used_at(EMPTY_OCV, NULL);
	percent = clamp((empty - used_at(a9.ocv, NULL)) * 100 / (empty - full), 0, 100);
	online = vbus > 4000;
	stat >>= 6;
	if (!online)
		status = POWER_SUPPLY_STATUS_DISCHARGING;
	else if (stat == 2)
		status = POWER_SUPPLY_STATUS_FULL;
	else
		status = ua > 0 ? POWER_SUPPLY_STATUS_CHARGING : POWER_SUPPLY_STATUS_NOT_CHARGING;
	if (status == POWER_SUPPLY_STATUS_FULL)
		percent = 100;
	again = control(vbus, percent, online);
	if (online && status == POWER_SUPPLY_STATUS_CHARGING && !regmap_test_bits(a9.charger, CHG_CTRL2, BIT(0)))
		status = POWER_SUPPLY_STATUS_NOT_CHARGING;	/* held at the limit, or too warm or cold */
	a9.uv = mv * 1000;
	a9.ua = ua;
	a9.vbus = vbus * 1000;
	if (percent != a9.percent || status != a9.status || online != a9.online) {
		a9.percent = percent;
		a9.status = status;
		a9.online = online;
		if (a9.bat)
			power_supply_changed(a9.bat);
		if (a9.usb)
			power_supply_changed(a9.usb);
	}
next:
	queue_delayed_work(system_freezable_power_efficient_wq, &a9.work, again * HZ);
}

static const enum power_supply_property bat_props[] = {
	POWER_SUPPLY_PROP_STATUS, POWER_SUPPLY_PROP_PRESENT, POWER_SUPPLY_PROP_TECHNOLOGY, POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW, POWER_SUPPLY_PROP_VOLTAGE_OCV, POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CHARGE_NOW, POWER_SUPPLY_PROP_CHARGE_FULL, POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_COUNTER, POWER_SUPPLY_PROP_SCOPE, POWER_SUPPLY_PROP_TEMP,
};

static const enum power_supply_property usb_props[] = { POWER_SUPPLY_PROP_ONLINE, POWER_SUPPLY_PROP_VOLTAGE_NOW };

static int bat_get(struct power_supply *psy, enum power_supply_property p, union power_supply_propval *v)
{
	switch (p) {
	case POWER_SUPPLY_PROP_STATUS: v->intval = a9.status; break;
	case POWER_SUPPLY_PROP_PRESENT: v->intval = 1; break;
	case POWER_SUPPLY_PROP_TECHNOLOGY: v->intval = POWER_SUPPLY_TECHNOLOGY_LIPO; break;
	case POWER_SUPPLY_PROP_CAPACITY: v->intval = a9.percent; break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW: v->intval = a9.uv; break;
	case POWER_SUPPLY_PROP_VOLTAGE_OCV: v->intval = a9.ocv * 100; break;
	case POWER_SUPPLY_PROP_CURRENT_NOW: v->intval = a9.ua; break;
	case POWER_SUPPLY_PROP_CHARGE_NOW: v->intval = FULL_UAH / 100 * a9.percent; break;
	case POWER_SUPPLY_PROP_CHARGE_FULL:
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN: v->intval = FULL_UAH; break;
	case POWER_SUPPLY_PROP_CHARGE_COUNTER: return read_meter(NULL, &v->intval);
	case POWER_SUPPLY_PROP_TEMP:
		if (temperature == INT_MIN)
			return -ENODATA;
		v->intval = temperature * 10;
		break;
	case POWER_SUPPLY_PROP_SCOPE: v->intval = POWER_SUPPLY_SCOPE_SYSTEM; break;
	default: return -EINVAL;
	}
	return 0;
}

static int usb_get(struct power_supply *psy, enum power_supply_property p, union power_supply_propval *v)
{
	v->intval = p == POWER_SUPPLY_PROP_ONLINE ? a9.online : a9.vbus;
	return 0;
}

static const struct power_supply_desc bat_desc = {
	.name = "battery", .type = POWER_SUPPLY_TYPE_BATTERY, .get_property = bat_get,
	.properties = bat_props, .num_properties = ARRAY_SIZE(bat_props),
};

static const struct power_supply_desc usb_desc = {
	.name = "usb", .type = POWER_SUPPLY_TYPE_USB, .get_property = usb_get,
	.properties = usb_props, .num_properties = ARRAY_SIZE(usb_props),
};

static int is_adc(struct device *dev, const void *unused)
{
	return strstarts(dev_name(dev), "iio:device") && dev_to_iio_dev(dev)->name && strstr(dev_to_iio_dev(dev)->name, "mt6370-adc");
}

static int __init a9_battery_init(void)
{
	struct device *d = bus_find_device_by_name(&platform_bus_type, NULL, "1000d000.pwrap");
	int ret = -ENODEV;

	if (d) {
		a9.pmic = dev_get_regmap(d, NULL);
		put_device(d);
	}
	d = bus_find_device(&iio_bus_type, NULL, NULL, is_adc);
	if (!d)
		return -ENODEV;
	a9.adc = dev_to_iio_dev(d);		/* the reference is kept until the module goes */
	a9.charger = dev_get_regmap(d->parent->parent, NULL);
	if (!a9.pmic || !a9.charger)
		goto put;
	a9.pdev = platform_device_register_simple("a9-battery", -1, NULL, 0);
	if (IS_ERR(a9.pdev)) {
		ret = PTR_ERR(a9.pdev);
		goto put;
	}
	a9.percent = -1;
	INIT_DELAYED_WORK(&a9.work, measure);
	measure(NULL);
	if (a9.percent < 0) {
		ret = -EIO;
		goto stop;
	}
	a9.bat = power_supply_register(&a9.pdev->dev, &bat_desc, NULL);
	if (IS_ERR(a9.bat)) {
		ret = PTR_ERR(a9.bat);
		a9.bat = NULL;
		goto stop;
	}
	a9.usb = power_supply_register(&a9.pdev->dev, &usb_desc, NULL);
	if (IS_ERR(a9.usb))
		a9.usb = NULL;
	return 0;
stop:
	cancel_delayed_work_sync(&a9.work);
	platform_device_unregister(a9.pdev);
put:
	put_device(&a9.adc->dev);
	return ret;
}

static void __exit a9_battery_exit(void)
{
	cancel_delayed_work_sync(&a9.work);
	set_current(SLOW_MA, SLOW_MA);
	regmap_update_bits(a9.charger, CHG_CTRL2, BIT(0), BIT(0));
	if (a9.usb)
		power_supply_unregister(a9.usb);
	power_supply_unregister(a9.bat);
	platform_device_unregister(a9.pdev);
	put_device(&a9.adc->dev);
}

module_init(a9_battery_init);
module_exit(a9_battery_exit);
MODULE_DESCRIPTION("Battery level of the UMIDIGI A9 Pro");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("IIO_CONSUMER");
