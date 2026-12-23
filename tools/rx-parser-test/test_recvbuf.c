// SPDX-License-Identifier: GPL-2.0
/*
 * The size of the USB RX buffer (MAX_RECVBUF_SZ, include/rtl8814a_recv.h)
 * in each USB build that sets it: by default, on the platform with its own
 * size, and with the option for minimal memory use.
 *
 * A transfer that fills its buffer is taken to go on in the next one
 * (rtl8814a_rx_xfer_goes_on()). That holds when the buffer is made of whole
 * bulk packets of the bus: a transfer then fills it exactly or ends short
 * of it. A buffer that is not cuts a long transfer inside a bus packet,
 * which the host reports as an overflow: every long transfer is then an
 * error and counts against the pipe's error budget.
 * The header is read once per build; it holds macros and prototypes only.
 */
#include "t.h"

/* what the header's prototypes name */
struct rx_pkt_attrib;
struct _ADAPTER;
typedef struct _ADAPTER *PADAPTER;

#define CONFIG_USB_HCI
#include "rtl8814a_recv.h"
static const unsigned int recvbuf_default = MAX_RECVBUF_SZ;

#undef __RTL8814A_RECV_H__
#undef MAX_RECVBUF_SZ
#define CONFIG_PLATFORM_MSTAR
#include "rtl8814a_recv.h"
static const unsigned int recvbuf_platform = MAX_RECVBUF_SZ;
#undef CONFIG_PLATFORM_MSTAR

#undef __RTL8814A_RECV_H__
#undef MAX_RECVBUF_SZ
#define CONFIG_MINIMAL_MEMORY_USAGE
#include "rtl8814a_recv.h"
static const unsigned int recvbuf_minimal = MAX_RECVBUF_SZ;
#undef CONFIG_MINIMAL_MEMORY_USAGE

void test_recvbuf(void)
{
	static const struct {
		const char *build;
		const unsigned int *size;
	} b[] = {
		{ "the default build", &recvbuf_default },
		{ "the platform with its own size", &recvbuf_platform },
		{ "the build for minimal memory use", &recvbuf_minimal },
	};
	size_t i;

	for (i = 0; i < ARRAY_SIZE(b); i++) {
		CHECK(*b[i].size % RTL8814A_RX_BULK_MAX == 0,
		      "%s: an RX buffer of %u bytes is no whole number of %u-byte bulk packets",
		      b[i].build, *b[i].size, RTL8814A_RX_BULK_MAX);
		CHECK(*b[i].size >= RTL8814A_RX_BULK_MAX, "%s: an RX buffer of %u bytes", b[i].build, *b[i].size);
	}
	/* the build for minimal memory use keeps every frame its buffer held before */
	CHECK(recvbuf_minimal >= 4000, "the build for minimal memory use: %u bytes, fewer than before", recvbuf_minimal);
}
