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

#endif /* __RTW_BR_FRAME_H__ */
