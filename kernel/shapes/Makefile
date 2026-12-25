# SPDX-License-Identifier: GPL-2.0
# What the phone can pretend to be on the cable. f_hid.c and f_midi.c are the kernel's own files, copied here by build.sh
obj-m += usb_f_hid.o usb_f_midi.o
usb_f_hid-y := f_hid.o
usb_f_midi-y := f_midi.o
ccflags-y += -I$(srctree)/drivers/usb/gadget -I$(srctree)/drivers/usb/gadget/function
