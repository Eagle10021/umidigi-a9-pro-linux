/*
 * The few settings Android's GPS program asks for, answered from this list instead of Android's own store, which is not here.
 * Built without any library: clang --target=armv7a-linux-androideabi, see docs/gps.md
 */
typedef unsigned int size_t;

static const struct { const char *name, *value; } answers[] = {
	{ "persist.vendor.connsys.chipid", "0x6771" },
	{ "vendor.connsys.driver.ready", "yes" },
	{ "vendor.service.nvram_init", "Ready" },
	{ "ro.build.type", "user" },
	{ "ro.hardware", "mt6771" },
	{ "ro.product.first_api_level", "29" },
};

static int copy(char *to, const char *from)
{
	int n = 0;

	for (; from && from[n] && n < 91; n++)
		to[n] = from[n];
	to[n] = 0;
	return n;
}

static int same(const char *a, const char *b)
{
	for (; *a && *a == *b; a++, b++)
		;
	return *a == *b;
}

int property_get(const char *name, char *value, const char *otherwise)
{
	for (size_t i = 0; i < sizeof(answers) / sizeof(*answers); i++)
		if (same(name, answers[i].name))
			return copy(value, answers[i].value);
	return copy(value, otherwise);
}

int property_set(const char *name, const char *value)
{
	(void)name;
	(void)value;
	return 0;
}
