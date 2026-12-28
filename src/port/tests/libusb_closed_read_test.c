/* A read that finishes after its device was closed (an adapter unplugged or switched to another mode) must not crash
 * libusb: our change in third_party/libusb/libusb/io.c, handle_event_trigger. No device is opened; one is only listed.
 * From src/port, with a folder CFG holding a config.h that has these lines (libusb's own is for MSVC only):
 *   #define DEFAULT_VISIBILITY
 *   #define PRINTF_FORMAT(a, b)
 *   #define PLATFORM_WINDOWS 1
 *   #define _WIN32_WINNT 0x0A00
 * U=third_party/libusb/libusb; gcc -w -ICFG -I$U -I$U/os -o t.exe tests/libusb_closed_read_test.c \
 *   $U/{core,descriptor,hotplug,io,strerror,sync}.c $U/os/{events_windows,threads_windows,windows_common,windows_usbdk,windows_winusb}.c -lole32 -lsetupapi
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "libusbi.h"
#include <stdio.h>

static int called;
static void LIBUSB_CALL finished(struct libusb_transfer *t) { (void)t; ++called; }

int main(void)
{
	libusb_context *ctx = NULL;
	libusb_device **list = NULL;
	struct timeval tv = {0, 100 * 1000};
	if (libusb_init(&ctx) != 0 || libusb_get_device_list(ctx, &list) < 1) { puts("no USB device to list: not run"); return 2; }
	for (int i = 0; i < 2; ++i) {   /* two at once: the first must not keep the second from being taken off the list */
		struct libusb_transfer *t = libusb_alloc_transfer(0);
		struct usbi_transfer *it = LIBUSB_TRANSFER_TO_USBI_TRANSFER(t);
		t->callback = finished;
		t->type = LIBUSB_TRANSFER_TYPE_INTERRUPT;
		it->dev = libusb_ref_device(list[0]);
		t->dev_handle = NULL;   /* as do_close() leaves it */
		usbi_signal_transfer_completion(it);
	}
	const int rc = libusb_handle_events_timeout_completed(ctx, &tv, NULL);
	const int left = !list_empty(&ctx->completed_transfers);
	printf("rc %d, callbacks %d, left on the list %d: %s\n", rc, called, left, rc == 0 && !called && !left ? "ok" : "FAILED");
	return rc == 0 && !called && !left ? 0 : 1;
}
