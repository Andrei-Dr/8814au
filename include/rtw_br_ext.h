/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#ifndef _RTW_BR_EXT_H_
#define _RTW_BR_EXT_H_

#if 1	/* rtw_wifi_driver */
#define CL_IPV6_PASS	1
#define MACADDRLEN		6
#define _DEBUG_ERR		RTW_INFO
#define _DEBUG_INFO		/* RTW_INFO */
#define DEBUG_WARN		RTW_INFO
#define DEBUG_INFO		/* RTW_INFO */
#define DEBUG_ERR		RTW_INFO
/* #define GET_MY_HWADDR		((GET_MIB(priv))->dot11OperationEntry.hwaddr) */
#define GET_MY_HWADDR(padapter)		(adapter_mac_addr(padapter))
#endif /* rtw_wifi_driver */

#define NAT25_HASH_BITS		4
#define NAT25_HASH_SIZE		(1 << NAT25_HASH_BITS)
#define NAT25_AGEING_TIME	300
/*
 * The most entries the database holds. Every source address a bridged host
 * sends from adds one, and a frame's lookup walks the entries of its hash
 * row under br_ext_lock: without a bound, the hosts behind the bridge
 * decide how much memory the table takes and how long that walk is. An
 * entry lives NAT25_AGEING_TIME seconds after its last use; a new address
 * that finds the table full is not recorded until one has aged out (its
 * frames are still sent).
 */
#define NAT25_DB_MAX		1024

#ifdef CL_IPV6_PASS
	#define MAX_NETWORK_ADDR_LEN	17
#else
	#define MAX_NETWORK_ADDR_LEN	11
#endif

struct nat25_network_db_entry {
	struct nat25_network_db_entry	*next_hash;
	struct nat25_network_db_entry	**pprev_hash;
	atomic_t						use_count;
	unsigned char					macAddr[6];
	unsigned long					ageing_timer;
	unsigned char				networkAddr[MAX_NETWORK_ADDR_LEN];
};

enum NAT25_METHOD {
	NAT25_MIN,
	NAT25_CHECK,
	NAT25_INSERT,
	NAT25_LOOKUP,
	NAT25_PARSE,
	NAT25_MAX
};

struct br_ext_info {
	unsigned int	nat25_disable;
	unsigned int	macclone_enable;
	unsigned int	dhcp_bcst_disable;
	int		addPPPoETag;		/* 1: Add PPPoE relay-SID, 0: disable */
	unsigned char	nat25_dmzMac[MACADDRLEN];
	unsigned int	nat25sc_disable;
};

#include <rtw_br_frame.h>

/*
 * Whether skb->data holds an Ethernet header and n more bytes behind it.
 * The client bridge reads and rewrites frames of other hosts at fixed
 * offsets (a VLAN tag, the addresses of an IPv4 or ARP packet): each such
 * place is asked for here first. skb_headlen() counts only what skb->data
 * points at, so the answer also holds for a frame that is not linear.
 */
#define rtw_br_frame_has(skb, n)	(skb_headlen(skb) >= ETH_HLEN + (n))
#define RTW_BR_VLAN_TAG_LEN	4

void nat25_db_cleanup(_adapter *priv);

#endif /* _RTW_BR_EXT_H_ */
