// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of rtw_usb_tx_status_class(): the statuses a bulk-out completion
 * can carry, each against its class, then every errno value against the
 * rule that only a device or host controller that is gone may mark the
 * adapter removed.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>

#include "rtw_usb_tx_status.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

int main(void)
{
	int e;

	CHECK(rtw_usb_tx_status_class(0) == RTW_USB_TX_OK);

	/* the bus or the host controller failed one transfer: the device stays */
	CHECK(rtw_usb_tx_status_class(-EPROTO) == RTW_USB_TX_TRANSIENT);
	CHECK(rtw_usb_tx_status_class(-EILSEQ) == RTW_USB_TX_TRANSIENT);
	CHECK(rtw_usb_tx_status_class(-ETIME) == RTW_USB_TX_TRANSIENT);
	CHECK(rtw_usb_tx_status_class(-ETIMEDOUT) == RTW_USB_TX_TRANSIENT);
#ifdef ECOMM
	CHECK(rtw_usb_tx_status_class(-ECOMM) == RTW_USB_TX_TRANSIENT);
#endif
#ifdef ENOSR
	CHECK(rtw_usb_tx_status_class(-ENOSR) == RTW_USB_TX_TRANSIENT);
#endif
	CHECK(rtw_usb_tx_status_class(-EOVERFLOW) == RTW_USB_TX_TRANSIENT);
#ifdef EREMOTEIO
	CHECK(rtw_usb_tx_status_class(-EREMOTEIO) == RTW_USB_TX_TRANSIENT);
#endif
	CHECK(rtw_usb_tx_status_class(-EINVAL) == RTW_USB_TX_TRANSIENT);

	/* the endpoint is halted */
	CHECK(rtw_usb_tx_status_class(-EPIPE) == RTW_USB_TX_STALL);

	/* the driver's own unlink, or a URB not completed yet */
	CHECK(rtw_usb_tx_status_class(-ENOENT) == RTW_USB_TX_STOPPED);
	CHECK(rtw_usb_tx_status_class(-ECONNRESET) == RTW_USB_TX_STOPPED);
	CHECK(rtw_usb_tx_status_class(-EINPROGRESS) == RTW_USB_TX_STOPPED);

	/* the device or the host controller is gone */
	CHECK(rtw_usb_tx_status_class(-ENODEV) == RTW_USB_TX_GONE);
	CHECK(rtw_usb_tx_status_class(-ESHUTDOWN) == RTW_USB_TX_GONE);

	/* every other status, and any value that is no errno: the device stays */
	for (e = 1; e < 4096; e++) {
		enum rtw_usb_tx_class c = rtw_usb_tx_status_class(-e);
		bool gone = e == ENODEV || e == ESHUTDOWN;
		bool stopped = e == ENOENT || e == ECONNRESET || e == EINPROGRESS;

		CHECK((c == RTW_USB_TX_GONE) == gone);
		CHECK((c == RTW_USB_TX_STOPPED) == stopped);
		CHECK((c == RTW_USB_TX_STALL) == (e == EPIPE));
		CHECK(c != RTW_USB_TX_OK);
	}
	CHECK(rtw_usb_tx_status_class(1) == RTW_USB_TX_TRANSIENT);
	CHECK(rtw_usb_tx_status_class(-2147483647 - 1) == RTW_USB_TX_TRANSIENT);

	printf("usb_tx_status_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
