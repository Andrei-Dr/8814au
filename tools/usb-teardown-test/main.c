// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of rtw_usb_teardown_ours(): the five teardowns the header names, then
 * every input combination against the rule stated there.
 */
#include <stdbool.h>
#include <stdio.h>

#include "rtw_usb_teardown.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

int main(void)
{
	int i;

	/* module unload: usb_deregister() unbinds, the device stays */
	CHECK(rtw_usb_teardown_ours(true, true, false, false));
	/* a URB that fails after module exit began, before the unbind */
	CHECK(rtw_usb_teardown_ours(true, false, false, false));
	/* sysfs unbind, usbfs release, a reset that rebinds: the device stays */
	CHECK(rtw_usb_teardown_ours(false, true, false, false));
	/* de-authorization or a new configuration: the core removes the interface */
	CHECK(!rtw_usb_teardown_ours(false, true, true, false));
	/* unplug */
	CHECK(!rtw_usb_teardown_ours(false, true, true, true));
	/* unplug while the module unloads: a device that is gone is never ours */
	CHECK(!rtw_usb_teardown_ours(true, true, true, true));
	CHECK(!rtw_usb_teardown_ours(true, true, false, true));
	/* a failure with no teardown going on: an error, logged */
	CHECK(!rtw_usb_teardown_ours(false, false, false, false));

	for (i = 0; i < 16; i++) {
		bool unloading = i & 1, unbinding = i & 2, unregistering = i & 4, notattached = i & 8;
		bool want = !notattached && !unregistering && (unloading || unbinding);

		CHECK(rtw_usb_teardown_ours(unloading, unbinding, unregistering, notattached) == want);
	}

	printf("usb_teardown_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
