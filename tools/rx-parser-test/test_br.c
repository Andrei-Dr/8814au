// SPDX-License-Identifier: GPL-2.0
/*
 * The frame lengths of the client bridge (include/rtw_br_frame.h). A frame
 * is taken only when it holds what the bridge reads or rewrites in it, and
 * no byte behind the buffer is read. Every buffer is a heap block of its
 * exact size, so ASan ends the run on such a read.
 */
#include "t.h"
#include "rtw_br_frame.h"

/* rtw_arp_eth_ipv4_ok() on the first n bytes of an ARP packet, in a block of exactly n bytes */
static int arp_ok(const u8 *pkt, u32 n)
{
	u8 *b = t_exact(pkt, n);
	int r = rtw_arp_eth_ipv4_ok(b, n);

	t_exact_free(b, n);
	return r;
}

static void test_arp(void)
{
	/* a request: Ethernet, IPv4, address lengths 6 and 4, then the four addresses */
	static const u8 req[46] = {
		0x00, 0x01, 0x08, 0x00, 6, 4, 0x00, 0x01,
		2, 0, 0, 0, 0, 1, 192, 0, 2, 1,
		0, 0, 0, 0, 0, 0, 192, 0, 2, 2,
	};
	u8 pkt[46];
	u32 i;

	CHECK(arp_ok(req, 28), "arp: a packet that ends with its addresses");
	CHECK(arp_ok(req, 46), "arp: padding behind the addresses");
	for (i = 0; i < 28; i++)
		CHECK(!arp_ok(req, i), "arp: %u bytes do not hold the addresses", i);

	/* address lengths other than 6 and 4 put the addresses elsewhere */
	for (i = 0; i < 256; i++) {
		memcpy(pkt, req, sizeof(pkt));
		pkt[4] = (u8)i;
		CHECK(arp_ok(pkt, 46) == (i == 6), "arp: a hardware address of %u bytes", i);
		memcpy(pkt, req, sizeof(pkt));
		pkt[5] = (u8)i;
		CHECK(arp_ok(pkt, 46) == (i == 4), "arp: a protocol address of %u bytes", i);
	}

	/* another protocol's addresses are not IPv4 addresses */
	memcpy(pkt, req, sizeof(pkt));
	pkt[2] = 0x86;
	pkt[3] = 0xdd;
	CHECK(!arp_ok(pkt, 46), "arp: a protocol that is not IPv4");
}

void test_br(unsigned long iters, u64 seed)
{
	(void)iters;
	(void)seed;
	test_arp();
}
