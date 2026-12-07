/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The lengths the client bridge (core/rtw_br_ext.c) needs before it reads
 * or rewrites a frame another host built: every length and offset a frame
 * states is its sender's. Everything here works on bytes and lengths, with
 * no kernel structure, so tools/rx-parser-test builds this file in user
 * space.
 */
#ifndef __RTW_BR_FRAME_H__
#define __RTW_BR_FRAME_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

/* an ARP packet for IPv4 on Ethernet: 8 fixed bytes, two (MAC, IP) pairs */
#define RTW_ARP_ETH_IPV4_LEN	28

/*
 * Whether the n bytes at arp are an ARP packet for IPv4 on Ethernet with
 * its four addresses: the address lengths it states are 6 and 4, so the
 * sender and the target stand at fixed offsets, and all of them are there.
 */
static inline int rtw_arp_eth_ipv4_ok(const u8 *arp, u32 n)
{
	return n >= RTW_ARP_ETH_IPV4_LEN &&
	       arp[2] == 0x08 && arp[3] == 0x00 &&	/* protocol: IPv4 */
	       arp[4] == 6 && arp[5] == 4;
}

#define RTW_IPV4_HDR_MIN_LEN	20

/*
 * The length of the IPv4 header at iph when the n bytes there hold it
 * whole; else -1. The header length is the sender's nibble: the addresses
 * are read from the first 20 bytes and whatever follows the header is
 * found by this length.
 */
static inline int rtw_ipv4_hdr_len(const u8 *iph, u32 n)
{
	u32 len;

	if (n < RTW_IPV4_HDR_MIN_LEN)
		return -1;
	len = (u32)(iph[0] & 0x0f) * 4;
	if (len < RTW_IPV4_HDR_MIN_LEN || len > n)
		return -1;
	return (int)len;
}

#define RTW_UDP_HDR_LEN		8
#define RTW_BOOTP_FIXED_LEN	240	/* the fixed fields, through the magic cookie */

/*
 * The offset of the UDP header in the n bytes at iph when they are an IPv4
 * datagram from the DHCP client port to the server port that holds the
 * BOOTP fields through the magic cookie; else -1. The bridge sets a flag
 * in those fields and adjusts the UDP checksum, so all of them have to be
 * there. Only a first fragment starts with the UDP header; in a later one
 * the same bytes are payload.
 */
static inline int rtw_dhcp_request_udp_off(const u8 *iph, u32 n)
{
	const u8 *udp;
	int ihl = rtw_ipv4_hdr_len(iph, n);

	if (ihl < 0 || iph[9] != 17)
		return -1;
	if ((iph[6] & 0x1f) || iph[7])
		return -1;
	if (n - ihl < RTW_UDP_HDR_LEN + RTW_BOOTP_FIXED_LEN)
		return -1;
	udp = iph + ihl;
	if (udp[0] != 0 || udp[1] != 68 || udp[2] != 0 || udp[3] != 67)
		return -1;
	return ihl;
}

#define RTW_IPV6_HDR_LEN		40

/*
 * The payload length an IPv6 header states, when the n bytes that start
 * with that header hold the header and that much payload; else -1. The
 * length is the sender's, in network byte order: what is walked and
 * summed by it has to be inside the frame. A frame may be longer than
 * header and payload (padding), never shorter.
 */
static inline int rtw_ipv6_payload_len(const u8 *ip6, u32 n)
{
	u32 len;

	if (n < RTW_IPV6_HDR_LEN)
		return -1;
	len = ((u32)ip6[4] << 8) | ip6[5];
	if (len > n - RTW_IPV6_HDR_LEN)
		return -1;
	return (int)len;
}

#define RTW_ND_OPT_UNIT	8	/* a neighbor discovery option's length counts units of 8 bytes */

/*
 * The first neighbor discovery option of this type and length (in units)
 * among len bytes of options: its offset, or -1. Only an option that lies
 * inside the len bytes is found. The walk ends at an option that states
 * more than is left, and at one of length 0, which no walk gets past
 * (RFC 4861 4.6: such a message is discarded).
 */
static inline int rtw_nd_opt_find(const u8 *opts, u32 len, u8 type, u8 units)
{
	u32 off = 0, opt_len;

	while (len - off >= RTW_ND_OPT_UNIT) {
		opt_len = (u32)opts[off + 1] * RTW_ND_OPT_UNIT;
		if (opt_len == 0 || opt_len > len - off)
			break;
		if (opts[off] == type && opts[off + 1] == units)
			return (int)off;
		off += opt_len;
	}
	return -1;
}

/*
 * The offset, in the len bytes of an ICMPv6 message, of the 6-byte
 * link-layer address that a neighbor discovery message carries for the
 * node the client bridge stands in for: the source address option of a
 * router solicitation, router advertisement or neighbor solicitation, the
 * target address option of a neighbor advertisement or redirect. -1 when
 * the message is of another type, does not hold its fixed part, or has no
 * such option inside the len bytes.
 */
static inline int rtw_nd_lladdr_off(const u8 *icmp6, u32 len)
{
	u32 fixed;
	u8 opt;
	int off;

	if (len < 1)
		return -1;
	switch (icmp6[0]) {
	case 133:	/* router solicitation */
		fixed = 8;
		opt = 1;
		break;
	case 134:	/* router advertisement */
		fixed = 16;
		opt = 1;
		break;
	case 135:	/* neighbor solicitation */
		fixed = 24;
		opt = 1;
		break;
	case 136:	/* neighbor advertisement */
		fixed = 24;
		opt = 2;
		break;
	case 137:	/* redirect */
		fixed = 40;
		opt = 2;
		break;
	default:
		return -1;
	}
	if (len < fixed)
		return -1;
	off = rtw_nd_opt_find(icmp6 + fixed, len - fixed, opt, 1);
	return off < 0 ? -1 : (int)fixed + off + 2;
}

#endif /* __RTW_BR_FRAME_H__ */
