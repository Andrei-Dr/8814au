// SPDX-License-Identifier: GPL-2.0
/*
 * Where the TCP header of a received Ethernet frame starts
 * (include/rtw_rx_body.h, rtw_rx_ipv4_tcp_off()), for the session tracker:
 * only in a frame that holds the IP header its IHL gives and the TCP header
 * behind it, of IP version 4 and not a later fragment of a datagram, whose
 * total length covers both headers and ends inside the frame; run on
 * buffers of exactly the frame's length.
 */
#include "t.h"
#include "rtw_rx_body.h"

/*
 * Ethernet, IPv4 with ihl words of header, TCP with 20 bytes of header and
 * pay bytes of payload; an unfragmented datagram (Don't Fragment set) whose
 * total length is all of it
 */
static u32 tcp_frame(u8 *f, u16 ethertype, u8 proto, u8 ihl, u32 pay)
{
	u32 iplen = ihl * 4u, len = 14 + iplen + 20 + pay, i;

	for (i = 0; i < len; i++)
		f[i] = (u8)(0x30 + i);
	f[12] = (u8)(ethertype >> 8);
	f[13] = (u8)ethertype;
	f[14] = (u8)(0x40 | ihl);
	f[14 + 2] = (u8)((iplen + 20 + pay) >> 8);
	f[14 + 3] = (u8)(iplen + 20 + pay);
	f[14 + 6] = 0x40;
	f[14 + 7] = 0;
	f[14 + 9] = proto;
	return len;
}

static u32 off_of(const u8 *f, u32 len)
{
	u8 *b = t_exact(f, len);
	u32 off = rtw_rx_ipv4_tcp_off(b, len);

	/* what the session tracker reads: the IP addresses and the TCP ports and flags */
	if (off) {
		t_touch(b + 14 + 12, 8);
		t_touch(b + off, RTW_BODY_TCP_HLEN);
	}
	t_exact_free(b, len);
	return off;
}

static void test_tcp_fixed(void)
{
	u8 f[14 + 60 + 20 + 8];
	u32 len, cut, v;
	u8 ihl;

	/*
	 * every header length, cut to every length: a datagram is found only in
	 * a frame that holds all of it; one whose total length is just the two
	 * headers (the rest of the frame is padding) from the length that holds
	 * both on
	 */
	for (ihl = 5; ihl <= 15; ihl++) {
		len = tcp_frame(f, 0x0800, 6, ihl, 8);
		for (cut = 0; cut <= len; cut++) {
			u32 off = off_of(f, cut);

			CHECK(off == (cut == len ? 14 + ihl * 4u : 0), "IHL %u, datagram cut to %u of %u bytes: TCP header at %u",
			      ihl, cut, len, off);
		}
		f[14 + 2] = 0;
		f[14 + 3] = (u8)(ihl * 4u + 20);
		for (cut = 0; cut <= len; cut++) {
			u32 off = off_of(f, cut);

			CHECK(off == (cut >= 14 + ihl * 4u + 20 ? 14 + ihl * 4u : 0),
			      "IHL %u, headers alone in a frame of %u bytes: TCP header at %u", ihl, cut, off);
		}
	}

	/*
	 * every total length against a frame of a 20-byte IP header, a TCP
	 * header and 8 bytes: found from the two headers up to the frame's end
	 * (a tiny first fragment, RFC 1858, has no TCP header to read; bytes
	 * behind the datagram are not its own)
	 */
	for (v = 0; v < 0x10000; v++) {
		len = tcp_frame(f, 0x0800, 6, 5, 8);
		f[14 + 2] = (u8)(v >> 8);
		f[14 + 3] = (u8)v;
		CHECK(off_of(f, len) == (v >= 20 + 20 && 14 + v <= len ? 14 + 20u : 0),
		      "total length %u in a frame of %u bytes: TCP header found wrong", v, len);
	}
	len = tcp_frame(f, 0x0800, 6, 6, 8);
	f[14 + 2] = 0;
	f[14 + 3] = 24 + 19;
	CHECK(off_of(f, len) == 0, "a datagram one byte short of its TCP header read as TCP");
	f[14 + 3] = 24 + 20;
	CHECK(off_of(f, len) == 14 + 24, "a datagram of exactly its two headers refused");
	f[14 + 3] = (u8)(len - 14 + 1);
	CHECK(off_of(f, len) == 0, "a datagram longer than its frame read as TCP");
	f[14 + 3] = (u8)(len - 14);
	CHECK(off_of(f, len) == 14 + 24, "a datagram that ends with its frame refused");

	/* not IPv4, not TCP: nothing, at any length */
	len = tcp_frame(f, 0x86dd, 6, 5, 8);
	CHECK(off_of(f, len) == 0, "an IPv6 frame read as IPv4");
	len = tcp_frame(f, 0x0806, 6, 5, 8);
	CHECK(off_of(f, len) == 0, "an ARP frame read as IPv4");
	len = tcp_frame(f, 0x0008, 6, 5, 8);
	CHECK(off_of(f, len) == 0, "the EtherType read in the wrong byte order");
	len = tcp_frame(f, 0x0800, 17, 5, 8);
	CHECK(off_of(f, len) == 0, "a UDP packet read as TCP");
	len = tcp_frame(f, 0x0800, 1, 5, 8);
	CHECK(off_of(f, len) == 0, "an ICMP packet read as TCP");

	/* an IHL below 5 is no IPv4 header: its "TCP header" would be the IP header itself */
	for (ihl = 0; ihl < 5; ihl++) {
		len = tcp_frame(f, 0x0800, 6, 5, 8);
		f[14] = (u8)(0x40 | ihl);
		CHECK(off_of(f, len) == 0, "IHL %u taken for an IP header", ihl);
	}

	/* an IHL of 15 in a frame that only holds a header of 20: not read past */
	len = tcp_frame(f, 0x0800, 6, 5, 0);
	f[14] = 0x4f;
	CHECK(off_of(f, len) == 0, "IHL 15 taken in a frame with a 20-byte IP header and no room for it");

	/* an IP version other than 4 behind the IPv4 EtherType: not IPv4 */
	for (v = 0; v < 16; v++) {
		len = tcp_frame(f, 0x0800, 6, 5, 8);
		f[14] = (u8)(v << 4 | 5);
		CHECK(off_of(f, len) == (v == 4 ? 14 + 20u : 0), "IP version %u: TCP header found wrong", v);
	}

	/*
	 * every value of the flags and fragment offset: only the first fragment
	 * (offset 0) holds the TCP header, whatever DF, MF and the reserved bit say
	 */
	for (v = 0; v < 0x10000; v++) {
		len = tcp_frame(f, 0x0800, 6, 5, 8);
		f[14 + 6] = (u8)(v >> 8);
		f[14 + 7] = (u8)v;
		CHECK(off_of(f, len) == ((v & 0x1fff) == 0 ? 14 + 20u : 0),
		      "flags and fragment offset 0x%04x: TCP header found wrong", v);
	}
	len = tcp_frame(f, 0x0800, 6, 5, 8);
	f[14 + 6] = 0x20;
	CHECK(off_of(f, len) == 14 + 20, "the first fragment (MF set, offset 0) refused");
	f[14 + 6] = 0x00;
	CHECK(off_of(f, len) == 14 + 20, "a datagram without DF refused");
	f[14 + 7] = 0x01;
	CHECK(off_of(f, len) == 0, "a fragment at offset 8 (low byte) read as TCP");
	f[14 + 6] = 0x10;
	f[14 + 7] = 0x00;
	CHECK(off_of(f, len) == 0, "a fragment with the highest offset bit read as TCP");
	f[14 + 6] = 0x01;
	CHECK(off_of(f, len) == 0, "a fragment at offset 2048 read as TCP");
}

/* the rule written out once more */
static u32 ref_off(const u8 *f, u32 len)
{
	u32 ihl, tot;

	if (len < 34 || ((f[12] << 8) | f[13]) != 0x0800 || f[23] != 6)
		return 0;
	if (f[14] >> 4 != 4 || (((f[20] << 8) | f[21]) & 0x1fff) != 0)
		return 0;
	ihl = (f[14] & 15) * 4u;
	tot = (f[16] << 8) | f[17];
	return ihl >= 20 && tot >= ihl + 20 && 14 + tot <= len ? 14 + ihl : 0;
}

static void test_tcp_random(unsigned long iters, struct t_rng *r)
{
	u8 f[160];
	unsigned long it;
	u32 len, i;

	for (it = 0; it < iters; it++) {
		len = t_below(r, sizeof(f) + 1);
		for (i = 0; i < len; i++)
			f[i] = (u8)t_rand(r);
		if (len > 23 && t_below(r, 4)) {
			f[12] = 0x08;
			f[13] = 0x00;
			f[23] = 6;
			if (t_below(r, 2))
				f[14] = (u8)(0x40 | (5 + t_below(r, 11)));
			/* mostly not a later fragment, so that the rest of the rule is reached */
			if (t_below(r, 4)) {
				f[20] &= 0xe0;
				if (t_below(r, 4))
					f[21] = 0;
			}
			if (t_below(r, 4)) {
				/* the frame's own length, a few bytes less (padding), or one more */
				u32 tot = len - 14 - t_below(r, 4) + (t_below(r, 8) == 0);

				f[16] = (u8)(tot >> 8);
				f[17] = (u8)tot;
			}
		}
		CHECK(off_of(f, len) == ref_off(f, len), "random frame of %u bytes: TCP header found wrong", len);
	}
}

void test_tcp(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed ^ 0x7cb0 : 0x9e3779b97f4a7c15ULL };

	test_tcp_fixed();
	test_tcp_random(iters, &r);
}
