/*
 * GNOME Software lists the shared parts store apps run on (GNOME platform, graphics, codecs) under Add-ons, each with a
 * remove button. This makes it treat them like parts of the system, which have no such button. Apps and their own
 * add-ons stay as they are. Loaded for GNOME Software alone.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>

#define COMPULSORY (1 << 1)	/* GS_APP_QUIRK_COMPULSORY */

int gs_app_has_quirk(void *app, unsigned long quirk)
{
	static int (*real)(void *, unsigned long);
	static int (*kind)(void *);
	static const char *(*word)(int);
	const char *w;

	if (!real) {
		real = dlsym(RTLD_NEXT, "gs_app_has_quirk");
		kind = dlsym(RTLD_DEFAULT, "gs_app_get_kind");
		word = dlsym(RTLD_DEFAULT, "as_component_kind_to_string");
	}
	if (quirk == COMPULSORY && app && kind && word) {
		w = word(kind(app));
		if (w && !strcmp(w, "runtime"))
			return 1;
	}
	return real ? real(app, quirk) : 0;
}
