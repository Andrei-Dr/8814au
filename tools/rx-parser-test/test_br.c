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

/* rtw_ipv4_hdr_len() on a header that states ihl words, in a block of exactly n bytes */
static int ipv4_len(u32 ihl, u32 n)
{
	u8 hdr[80] = { 0 };
	u8 *b;
	int r;

	hdr[0] = (u8)(0x40 | ihl);
	b = t_exact(hdr, n);
	r = rtw_ipv4_hdr_len(b, n);
	t_exact_free(b, n);
	return r;
}

static void test_ipv4(void)
{
	u32 ihl, n;

	CHECK(ipv4_len(5, 20) == 20, "ipv4: a header that ends the frame");
	CHECK(ipv4_len(5, 60) == 20, "ipv4: a header and its payload");
	CHECK(ipv4_len(15, 60) == 60, "ipv4: the longest header");
	/* every header length against every frame length */
	for (ihl = 0; ihl < 16; ihl++)
		for (n = 0; n <= 64; n++)
			CHECK(ipv4_len(ihl, n) == (ihl >= 5 && n >= ihl * 4 ? (int)ihl * 4 : -1),
			      "ipv4: a header of %u words in %u bytes", ihl, n);
}

/* rtw_dhcp_request_udp_off() on the first n bytes of a datagram, in a block of exactly n bytes */
static int dhcp_off(const u8 *pkt, u32 n)
{
	u8 *b = t_exact(pkt, n);
	int r = rtw_dhcp_request_udp_off(b, n);

	t_exact_free(b, n);
	return r;
}

/* a DHCP request behind an IPv4 header of ihl words: UDP from port 68 to port 67 */
static void dhcp_request(u8 *pkt, u32 size, u32 ihl)
{
	memset(pkt, 0, size);
	pkt[0] = (u8)(0x40 | ihl);
	pkt[9] = 17;
	pkt[ihl * 4 + 1] = 68;
	pkt[ihl * 4 + 3] = 67;
}

static void test_dhcp(void)
{
	u8 pkt[400];
	u32 n, i;

	/* the fixed fields end the frame, or options follow them */
	dhcp_request(pkt, sizeof(pkt), 5);
	CHECK(dhcp_off(pkt, 268) == 20, "dhcp: a request that ends with the magic cookie");
	CHECK(dhcp_off(pkt, 400) == 20, "dhcp: a request with options");
	/* cut anywhere in front of that, the flags or the cookie are not there */
	for (n = 0; n < 268; n++)
		CHECK(dhcp_off(pkt, n) == -1, "dhcp: %u bytes do not hold the fixed fields", n);
	/* IP options move everything behind them */
	dhcp_request(pkt, sizeof(pkt), 15);
	CHECK(dhcp_off(pkt, 308) == 60, "dhcp: a request behind the longest IP header");
	CHECK(dhcp_off(pkt, 307) == -1, "dhcp: one byte short behind the longest IP header");

	/* a first fragment and a datagram that may not be fragmented start with the UDP header */
	dhcp_request(pkt, sizeof(pkt), 5);
	pkt[6] = 0x20;
	CHECK(dhcp_off(pkt, 268) == 20, "dhcp: a first fragment");
	pkt[6] = 0x40;
	CHECK(dhcp_off(pkt, 268) == 20, "dhcp: a datagram with the don't-fragment flag");
	/* a later fragment holds payload where the UDP header would be */
	for (i = 1; i < 0x2000; i += 61) {
		pkt[6] = (u8)(i >> 8);
		pkt[7] = (u8)i;
		CHECK(dhcp_off(pkt, 268) == -1, "dhcp: a fragment at offset %u", i);
	}

	/* another protocol, other ports */
	dhcp_request(pkt, sizeof(pkt), 5);
	pkt[9] = 6;
	CHECK(dhcp_off(pkt, 268) == -1, "dhcp: a datagram that is not UDP");
	for (i = 0; i < 4; i++) {
		dhcp_request(pkt, sizeof(pkt), 5);
		pkt[20 + i] ^= 0x01;
		CHECK(dhcp_off(pkt, 268) == -1, "dhcp: another port (byte %u)", i);
	}
	/* a header the frame does not hold is no header */
	dhcp_request(pkt, sizeof(pkt), 5);
	pkt[0] = 0x44;
	CHECK(dhcp_off(pkt, 268) == -1, "dhcp: an IP header shorter than 20 bytes");
}

void test_br(unsigned long iters, u64 seed)
{
	(void)iters;
	(void)seed;
	test_arp();
	test_ipv4();
	test_dhcp();
}
