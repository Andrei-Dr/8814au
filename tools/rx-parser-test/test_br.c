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

/* rtw_nd_opt_find() on a block of exactly len bytes */
static int nd_find(const u8 *opts, u32 len, u8 type)
{
	u8 *b = t_exact(opts, len);
	int r = rtw_nd_opt_find(b, len, type, 1);

	t_exact_free(b, len);
	return r;
}

/* rtw_nd_lladdr_off() on a message of this type with one address option behind its fixed part, cut to n bytes */
static int nd_lladdr(u8 type, u32 fixed, u8 opt, u32 n)
{
	u8 msg[64] = { 0 };
	u8 *b;
	int r;

	msg[0] = type;
	msg[fixed] = opt;
	msg[fixed + 1] = 1;
	b = t_exact(msg, n);
	r = rtw_nd_lladdr_off(b, n);
	t_exact_free(b, n);
	return r;
}

static void test_nd(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x243f6a8885a308d3ULL };
	/* an MTU option, then a source link-layer address */
	static const u8 opts[] = {
		5, 1, 0, 0, 0, 0, 5, 220,
		1, 1, 2, 0, 0, 0, 0, 1,
	};
	/* an option of length 0 in front of an address option */
	static const u8 zero[] = {
		9, 0, 0, 0, 0, 0, 0, 0,
		1, 1, 2, 0, 0, 0, 0, 1,
	};
	/* a prefix option that states 16 bytes more than are there */
	static const u8 over[] = {
		3, 4, 0, 0, 0, 0, 0, 0,
		1, 1, 2, 0, 0, 0, 0, 1,
	};
	static const struct { u8 type; u32 fixed; u8 opt; } msgs[] = {
		{ 133, 8, 1 }, { 134, 16, 1 }, { 135, 24, 1 }, { 136, 24, 2 }, { 137, 40, 2 },
	};
	unsigned long k;
	u32 i, n;

	/* the walk ends at an option of length 0 and finds nothing behind it */
	CHECK(nd_find(zero, sizeof(zero), 1) == -1, "nd: an option of length 0 ends the walk");
	CHECK(nd_find(zero, sizeof(zero), 9) == -1, "nd: an option of length 0 is not found");
	CHECK(nd_find(over, sizeof(over), 1) == -1, "nd: an option that passes the end ends the walk");

	CHECK(nd_find(opts, sizeof(opts), 5) == 0, "nd: the first option");
	CHECK(nd_find(opts, sizeof(opts), 1) == 8, "nd: the second option");
	CHECK(nd_find(opts, sizeof(opts), 2) == -1, "nd: a type that is not there");
	CHECK(nd_find(opts, 0, 1) == -1, "nd: no options");
	/* cut at every length: an option is found only while all of it is left */
	for (i = 0; i < sizeof(opts); i++) {
		CHECK(nd_find(opts, i, 5) == (i >= 8 ? 0 : -1), "nd: cut at %u: the first option", i);
		CHECK(nd_find(opts, i, 1) == -1, "nd: cut at %u: the second option is not whole", i);
	}

	/* each message type: its fixed part, its option type, the address behind the option header */
	for (i = 0; i < sizeof(msgs) / sizeof(msgs[0]); i++) {
		u32 fixed = msgs[i].fixed;

		CHECK(nd_lladdr(msgs[i].type, fixed, msgs[i].opt, fixed + 8) == (int)fixed + 2,
		      "nd: type %u, the address of its option", msgs[i].type);
		CHECK(nd_lladdr(msgs[i].type, fixed, (u8)(3 - msgs[i].opt), fixed + 8) == -1,
		      "nd: type %u, the other address option", msgs[i].type);
		for (n = 0; n < fixed + 8; n++)
			CHECK(nd_lladdr(msgs[i].type, fixed, msgs[i].opt, n) == -1,
			      "nd: type %u cut at %u bytes", msgs[i].type, n);
	}
	CHECK(nd_lladdr(128, 8, 1, 16) == -1, "nd: an echo request has no address to replace");
	CHECK(nd_lladdr(132, 8, 1, 16) == -1 && nd_lladdr(138, 8, 1, 16) == -1, "nd: the types next to the five");

	/* random bytes: whatever is found lies inside the buffer, and the walk ends */
	for (k = 0; k < iters; k++) {
		u8 buf[48];
		u32 len = t_below(&r, sizeof(buf) + 1);
		u8 type = (u8)t_below(&r, 4);
		int off;

		for (i = 0; i < len; i++)
			buf[i] = (u8)t_below(&r, 4);
		off = nd_find(buf, len, type);
		if (off < 0)
			continue;
		CHECK((u32)off + 8 <= len && buf[off] == type && buf[off + 1] == 1,
		      "nd random: the option at %d of %u", off, len);
	}
}

/* rtw_ipv6_payload_len() on a header that states len, in a block of exactly n bytes */
static int ipv6_payload(u32 len, u32 n)
{
	u8 hdr[128] = { 0x60 };
	u8 *b;
	int r;

	hdr[4] = (u8)(len >> 8);
	hdr[5] = (u8)len;
	b = t_exact(hdr, n);
	r = rtw_ipv6_payload_len(b, n);
	t_exact_free(b, n);
	return r;
}

static void test_ipv6(void)
{
	u32 n;

	CHECK(ipv6_payload(0, 40) == 0, "ipv6: a header and no payload");
	CHECK(ipv6_payload(32, 72) == 32, "ipv6: a payload that ends with the frame");
	CHECK(ipv6_payload(32, 100) == 32, "ipv6: padding behind the payload");
	CHECK(ipv6_payload(33, 72) == -1, "ipv6: a payload one byte longer than the frame");
	/* the length is in network byte order: 0x2000 is not 0x0020 */
	CHECK(ipv6_payload(0x2000, 72) == -1, "ipv6: a payload of 8192 bytes in a frame of 72");
	CHECK(ipv6_payload(0xffff, 128) == -1, "ipv6: the longest payload a header can state");
	for (n = 0; n < 40; n++)
		CHECK(ipv6_payload(0, n) == -1, "ipv6: %u bytes are no header", n);
}

void test_br(unsigned long iters, u64 seed)
{
	test_arp();
	test_ipv4();
	test_dhcp();
	test_ipv6();
	test_nd(iters, seed);
}
