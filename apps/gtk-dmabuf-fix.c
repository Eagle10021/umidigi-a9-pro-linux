// SPDX-License-Identifier: GPL-2.0
/*
 * GTK 4.18 takes whatever version of zwp_linux_dmabuf_v1 the compositor offers, and crashes with version 6,
 * which no longer names a main device. Loaded with LD_PRELOAD, this lowers that one request to version 5,
 * and only in programs that use GTK 4. All others pass through unchanged.
 *
 * The wrapped function takes a variable number of arguments, so it passes its registers on untouched:
 * x0 proxy, x1 opcode, x2 interface, w3 version, w4 flags, then for wl_registry.bind x5 name, x6 interface name, w7 version.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <string.h>

void *a9_real_marshal;
__attribute__((constructor)) static void find(void) { a9_real_marshal = dlsym(RTLD_NEXT, "wl_proxy_marshal_flags"); }

static int is_gtk4(struct dl_phdr_info *info, size_t size, void *data)
{
	return info->dlpi_name && strstr(info->dlpi_name, "libgtk-4.so");
}

struct wl_interface { const char *name; };
__attribute__((used)) int a9_too_new(void *proxy, unsigned int opcode, const struct wl_interface *i, unsigned int version)
{
	if (!a9_real_marshal)
		find();
	if (!a9_real_marshal) {		/* the program loaded libwayland itself, out of sight */
		void *lib = dlopen("libwayland-client.so.0", RTLD_LAZY);

		a9_real_marshal = dlsym(lib, "wl_proxy_marshal_flags");
	}
	return opcode == 0 && i && version > 5 && !strcmp(i->name, "zwp_linux_dmabuf_v1") && dl_iterate_phdr(is_gtk4, 0);
}

__asm__(
"	.text\n	.global wl_proxy_marshal_flags\n	.type wl_proxy_marshal_flags, %function\n"
"wl_proxy_marshal_flags:\n"
"	stp x29, x30, [sp, #-208]!\n	mov x29, sp\n"
"	stp x0, x1, [sp, #16]\n	stp x2, x3, [sp, #32]\n	stp x4, x5, [sp, #48]\n	stp x6, x7, [sp, #64]\n"
"	stp q0, q1, [sp, #80]\n	stp q2, q3, [sp, #112]\n	stp q4, q5, [sp, #144]\n	stp q6, q7, [sp, #176]\n"
"	bl a9_too_new\n	mov w9, w0\n"
"	ldp x0, x1, [sp, #16]\n	ldp x2, x3, [sp, #32]\n	ldp x4, x5, [sp, #48]\n	ldp x6, x7, [sp, #64]\n"
"	ldp q0, q1, [sp, #80]\n	ldp q2, q3, [sp, #112]\n	ldp q4, q5, [sp, #144]\n	ldp q6, q7, [sp, #176]\n"
"	ldp x29, x30, [sp], #208\n"
"	cbz w9, 1f\n	mov w3, #5\n	mov w7, #5\n"
"1:	adrp x16, :got:a9_real_marshal\n	ldr x16, [x16, #:got_lo12:a9_real_marshal]\n	ldr x16, [x16]\n	br x16\n"
"	.size wl_proxy_marshal_flags, .-wl_proxy_marshal_flags\n");
