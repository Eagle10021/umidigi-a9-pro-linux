// SPDX-License-Identifier: GPL-2.0
/*
 * Sound card of the UMIDIGI A9 Pro: MT6771's sound block, the MT6358's converters, and an AW87339 speaker amplifier.
 * The amplifier's settings are the ones Android loads from aw87339_kspk.bin.
 * The FM radio is a sound input of its own: it sends 32 kHz inside the chip, and a converter there makes 48 kHz of it.
 */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <sound/jack.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>

#define AMP_ID_REG 0x00
#define AMP_ID 0x39

static struct i2c_client *amp;
static struct gpio_desc *amp_reset;
static DEFINE_MUTEX(amp_lock);

static const u8 amp_speaker[][2] = {
	{ 0x01, 0x06 }, { 0x02, 0xa3 }, { 0x03, 0x06 }, { 0x04, 0x05 },
	{ 0x05, 0x10 }, { 0x06, 0x07 }, { 0x07, 0x56 }, { 0x08, 0x09 },
	{ 0x09, 0x08 }, { 0x0a, 0x97 }, { 0x62, 0x01 }, { 0x63, 0x00 },
	{ 0x64, 0x00 }, { 0x01, 0x0e },
};

static int amp_switch(bool on)
{
	int i, ret = 0;

	mutex_lock(&amp_lock);
	if (!amp) {
		ret = -ENODEV;
	} else if (on) {
		gpiod_set_value_cansleep(amp_reset, 0);
		usleep_range(2000, 3000);
		for (i = 0; i < ARRAY_SIZE(amp_speaker) && !ret; i++)
			ret = i2c_smbus_write_byte_data(amp, amp_speaker[i][0], amp_speaker[i][1]);
	} else {
		i2c_smbus_write_byte_data(amp, 0x01, 0x00);
		gpiod_set_value_cansleep(amp_reset, 1);
	}
	mutex_unlock(&amp_lock);
	return ret;
}

static int amp_probe(struct i2c_client *client)
{
	int id;

	amp_reset = devm_gpiod_get(&client->dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(amp_reset))
		return PTR_ERR(amp_reset);
	usleep_range(2000, 3000);
	gpiod_set_value_cansleep(amp_reset, 0);
	usleep_range(2000, 3000);
	id = i2c_smbus_read_byte_data(client, AMP_ID_REG);
	gpiod_set_value_cansleep(amp_reset, 1);
	if (id < 0)
		return dev_err_probe(&client->dev, id, "no answer\n");
	dev_info(&client->dev, "chip id 0x%02x%s\n", id, id == AMP_ID ? "" : ", not the expected 0x39");
	if (id != AMP_ID)
		return -ENODEV;
	mutex_lock(&amp_lock);
	amp = client;
	mutex_unlock(&amp_lock);
	return 0;
}

static void amp_remove(struct i2c_client *client)
{
	amp_switch(false);
	mutex_lock(&amp_lock);
	amp = NULL;
	mutex_unlock(&amp_lock);
}

static const struct of_device_id amp_match[] = {
	{ .compatible = "awinic,aw87339" },
	{ }
};
MODULE_DEVICE_TABLE(of, amp_match);

static struct i2c_driver amp_driver = {
	.driver = { .name = "a9-speaker-amp", .of_match_table = amp_match },
	.probe = amp_probe,
	.remove = amp_remove,
};

/* The FM radio's way into the sound block. Settings as in MediaTek's setConnsysI2SAsrc(). */
#define CONN5_1 0x0914		/* what the second recording path takes: left */
#define CONN6_1 0x0918		/* and right; the radio is input 34 and 35 */
#define FM_I2S 0x0c78
#define FM_CONVERT(n) (0x0c80 + 4 * (n))

static struct regmap *afe;

static int fm_trigger(struct snd_pcm_substream *substream, int cmd, struct snd_soc_dai *dai)
{
	static const struct reg_sequence start[] = {
		{ FM_CONVERT(3), 0x001e0000 }, { FM_CONVERT(4), 0x00140000 },
		{ FM_CONVERT(5), 0x00ff5987 }, { FM_CONVERT(6), 0x00007ef4 },
		{ FM_CONVERT(5), 0x00ff5986 }, { FM_CONVERT(5), 0x00ff5987 },
		{ FM_CONVERT(9), 0x00036000 }, { FM_CONVERT(10), 0x0002fc00 },
	};

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		/* the radio gives the clock; I2S, 16 bits; converted to rate 10, which is 48 kHz */
		regmap_update_bits(afe, FM_I2S, 0xfffffffe, 10 << 8 | BIT(3) | BIT(2));
		regmap_multi_reg_write_bypassed(afe, start, ARRAY_SIZE(start));
		regmap_update_bits(afe, FM_CONVERT(2), BIT(16), 0);
		regmap_write_bits(afe, FM_CONVERT(0), BIT(6) | BIT(4) | BIT(0), BIT(6) | BIT(4) | BIT(0));
		regmap_update_bits(afe, CONN5_1, BIT(2), BIT(2));
		regmap_update_bits(afe, CONN6_1, BIT(3), BIT(3));
		return regmap_update_bits(afe, FM_I2S, BIT(0), BIT(0));
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		regmap_update_bits(afe, CONN5_1, BIT(2), 0);
		regmap_update_bits(afe, CONN6_1, BIT(3), 0);
		regmap_update_bits(afe, FM_I2S, BIT(0), 0);
		regmap_write_bits(afe, FM_CONVERT(0), BIT(6) | BIT(4) | BIT(0), 0);
		return regmap_update_bits(afe, FM_I2S, BIT(6), BIT(6));
	}
	return 0;
}

static const struct snd_soc_dai_ops fm_ops = { .trigger = fm_trigger };
static struct snd_soc_dai_driver fm_dai = {
	.name = "a9-fm",
	.capture = {
		.stream_name = "FM Radio",
		.channels_min = 2,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_48000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE,
	},
	.ops = &fm_ops,
};
static const struct snd_soc_component_driver fm_component = { .name = "a9-fm" };

static int speaker_event(struct snd_soc_dapm_widget *w, struct snd_kcontrol *k, int event)
{
	return amp_switch(SND_SOC_DAPM_EVENT_ON(event));
}

static const struct snd_soc_dapm_widget a9_widgets[] = {
	SND_SOC_DAPM_SPK("Speaker", speaker_event),
	SND_SOC_DAPM_SPK("Earpiece", NULL),
	SND_SOC_DAPM_HP("Headphones", NULL),
	SND_SOC_DAPM_MIC("Main Mic", NULL),
	SND_SOC_DAPM_MIC("Headset Mic", NULL),
	SND_SOC_DAPM_MIC("Second Mic", NULL),
	SND_SOC_DAPM_MIC("FM Antenna", NULL),
};

static const struct snd_kcontrol_new a9_controls[] = {
	SOC_DAPM_PIN_SWITCH("Speaker"),
	SOC_DAPM_PIN_SWITCH("Earpiece"),
	SOC_DAPM_PIN_SWITCH("Headphones"),
};

static const struct snd_soc_dapm_route a9_routes[] = {
	{ "Speaker", NULL, "Headphone L Ext Spk Amp" },
	{ "Speaker", NULL, "Headphone R Ext Spk Amp" },
	{ "Earpiece", NULL, "Receiver" },
	{ "Headphones", NULL, "Headphone L" },
	{ "Headphones", NULL, "Headphone R" },
	{ "AIN0", NULL, "Main Mic" },
	{ "AIN1", NULL, "Headset Mic" },
	{ "AIN2", NULL, "Second Mic" },
	{ "FM Radio", NULL, "FM Antenna" },
	{ "UL2", NULL, "FM Radio" },
};

static int a9_startup(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;

	runtime->hw.formats = SNDRV_PCM_FMTBIT_S16_LE;
	snd_pcm_hw_constraint_single(runtime, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
	return snd_pcm_hw_constraint_single(runtime, SNDRV_PCM_HW_PARAM_RATE, 48000);
}

static const struct snd_soc_ops a9_ops = { .startup = a9_startup };

SND_SOC_DAILINK_DEFS(playback,
	DAILINK_COMP_ARRAY(COMP_CPU("DL1")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));
SND_SOC_DAILINK_DEFS(capture,
	DAILINK_COMP_ARRAY(COMP_CPU("UL1")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));
SND_SOC_DAILINK_DEFS(codec,
	DAILINK_COMP_ARRAY(COMP_CPU("ADDA")),
	DAILINK_COMP_ARRAY(COMP_CODEC("mt6358-sound", "mt6358-snd-codec-aif1")),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

SND_SOC_DAILINK_DEFS(radio,
	DAILINK_COMP_ARRAY(COMP_CPU("UL2")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));
SND_SOC_DAILINK_DEFS(tuner,
	DAILINK_COMP_ARRAY(COMP_CPU("a9-fm")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

static struct snd_soc_dai_link a9_links[] = {
	{
		.name = "Playback",
		.stream_name = "Playback",
		.trigger = { SND_SOC_DPCM_TRIGGER_PRE, SND_SOC_DPCM_TRIGGER_PRE },
		.dynamic = 1,
		.playback_only = 1,
		.ops = &a9_ops,
		SND_SOC_DAILINK_REG(playback),
	},
	{
		.name = "Capture",
		.stream_name = "Capture",
		.trigger = { SND_SOC_DPCM_TRIGGER_PRE, SND_SOC_DPCM_TRIGGER_PRE },
		.dynamic = 1,
		.capture_only = 1,
		.ops = &a9_ops,
		SND_SOC_DAILINK_REG(capture),
	},
	{
		.name = "Codec",
		.no_pcm = 1,
		.ignore_suspend = 1,
		SND_SOC_DAILINK_REG(codec),
	},
	{
		.name = "Radio",
		.stream_name = "Radio",
		.trigger = { SND_SOC_DPCM_TRIGGER_PRE, SND_SOC_DPCM_TRIGGER_PRE },
		.dynamic = 1,
		.capture_only = 1,
		.ops = &a9_ops,
		SND_SOC_DAILINK_REG(radio),
	},
	{
		.name = "Tuner",
		.no_pcm = 1,
		.capture_only = 1,
		SND_SOC_DAILINK_REG(tuner),
	},
};

static struct snd_soc_jack a9_jack;
static struct snd_soc_jack_pin a9_jack_pins[] = {
	{ .pin = "Headphones", .mask = SND_JACK_HEADPHONE },
};
static struct snd_soc_jack_gpio a9_jack_gpio = {
	.name = "headphone-detect",
	.report = SND_JACK_HEADPHONE,
	.debounce_time = 250,
};

static int a9_late_probe(struct snd_soc_card *card)
{
	int ret = snd_soc_card_jack_new_pins(card, "Headphone Jack", SND_JACK_HEADPHONE, &a9_jack,
					     a9_jack_pins, ARRAY_SIZE(a9_jack_pins));

	if (ret)
		return ret;
	a9_jack_gpio.gpiod_dev = card->dev;
	ret = snd_soc_jack_add_gpios(&a9_jack, 1, &a9_jack_gpio);
	if (ret)
		dev_warn(card->dev, "no headphone detection: %d\n", ret);
	return 0;
}

static struct snd_soc_card a9_card = {
	.name = "A9Pro",
	.long_name = "UMIDIGI A9 Pro",
	.owner = THIS_MODULE,
	.dai_link = a9_links,
	.num_links = ARRAY_SIZE(a9_links),
	.dapm_widgets = a9_widgets,
	.num_dapm_widgets = ARRAY_SIZE(a9_widgets),
	.dapm_routes = a9_routes,
	.num_dapm_routes = ARRAY_SIZE(a9_routes),
	.controls = a9_controls,
	.num_controls = ARRAY_SIZE(a9_controls),
	.late_probe = a9_late_probe,
};

static int card_probe(struct platform_device *pdev)
{
	struct device_node *platform = of_parse_phandle(pdev->dev.of_node, "mediatek,platform", 0);
	int i;

	if (!platform)
		return dev_err_probe(&pdev->dev, -EINVAL, "no mediatek,platform\n");
	for (i = 0; i < ARRAY_SIZE(a9_links); i++)
		a9_links[i].platforms->of_node = platform;
	afe = syscon_node_to_regmap(platform->parent);
	if (IS_ERR(afe)) {
		of_node_put(platform);
		return dev_err_probe(&pdev->dev, PTR_ERR(afe), "no registers for the radio's sound\n");
	}
	i = devm_snd_soc_register_component(&pdev->dev, &fm_component, &fm_dai, 1);
	if (i) {
		of_node_put(platform);
		return dev_err_probe(&pdev->dev, i, "radio input\n");
	}
	a9_card.dev = &pdev->dev;
	i = devm_snd_soc_register_card(&pdev->dev, &a9_card);
	of_node_put(platform);
	return i ? dev_err_probe(&pdev->dev, i, "sound card\n") : 0;
}

static const struct of_device_id card_match[] = {
	{ .compatible = "umidigi,a9-pro-sound" },
	{ }
};
MODULE_DEVICE_TABLE(of, card_match);

static struct platform_driver card_driver = {
	.driver = { .name = "a9-sound", .of_match_table = card_match, .pm = &snd_soc_pm_ops },
	.probe = card_probe,
};

static int __init a9_sound_init(void)
{
	int ret = i2c_add_driver(&amp_driver);

	if (ret)
		return ret;
	ret = platform_driver_register(&card_driver);
	if (ret)
		i2c_del_driver(&amp_driver);
	return ret;
}
module_init(a9_sound_init);

static void __exit a9_sound_exit(void)
{
	platform_driver_unregister(&card_driver);
	i2c_del_driver(&amp_driver);
}
module_exit(a9_sound_exit);

MODULE_DESCRIPTION("UMIDIGI A9 Pro sound card");
MODULE_LICENSE("GPL");
