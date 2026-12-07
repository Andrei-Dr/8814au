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

#endif /* __RTW_BR_FRAME_H__ */
