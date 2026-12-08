/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The lengths behind the parser: what the RX path reads in the body of a
 * frame once it is decrypted and reassembled, and how much of it there has
 * to be first.
 *
 * Each rule here is the length test of one reader in the driver, apart from
 * the frame and station structures it reads them out of, so that a
 * user-space test (tools/rx-body-test) can run it on buffers of exactly the
 * length it allows. The readers call these and nothing else for the test.
 *
 * Like the other RX parser headers this one uses no driver or kernel API.
 */
#ifndef __RTW_RX_BODY_H__
#define __RTW_RX_BODY_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include "rxparse_host.h"
#endif

/* --- EAPOL (parsing_eapol_packet()) --- */

#define RTW_EAPOL_HDR_LEN		4	/* version, type, body length */
#define RTW_EAPOL_KEY_END		99	/* 802.1X header and key descriptor, to the key data length */
#define RTW_EAPOL_KEY_INFO_OFF		5	/* key information, big endian */
#define RTW_EAPOL_KEY_DATA_LEN_OFF	97	/* key data length, big endian */
#define RTW_EAPOL_KEY_INFO_KEY_TYPE	0x0008	/* pairwise */
#define RTW_EAPOL_KEY_INFO_ACK		0x0080
#define RTW_EAPOL_KEY_INFO_MIC		0x0100

enum rtw_eapol_kind {
	RTW_EAPOL_SHORT = 0,	/* too short for what its type says it is */
	RTW_EAPOL_START,	/* EAPOL-Start without a body */
	RTW_EAPOL_EAP,		/* an EAP packet */
	RTW_EAPOL_GROUP_1,	/* WPA group key handshake */
	RTW_EAPOL_GROUP_2,
	RTW_EAPOL_4WAY_1,	/* 4-way handshake */
	RTW_EAPOL_4WAY_2,
	RTW_EAPOL_4WAY_3,
	RTW_EAPOL_4WAY_4,
};

/*
 * Which message an EAPOL packet of len bytes at p is, read as the driver
 * logs it: every packet that is neither an EAPOL-Start without a body nor
 * an EAP packet is taken for a key frame, whose descriptor has to be there
 * up to its key data length. Nothing past len is read.
 */
static inline enum rtw_eapol_kind rtw_eapol_kind(const u8 *p, u32 len)
{
	u16 info, data_len;

	if (len < RTW_EAPOL_HDR_LEN)
		return RTW_EAPOL_SHORT;
	if (p[1] == 1 && p[2] == 0 && p[3] == 0)
		return RTW_EAPOL_START;
	if (p[1] == 0)
		return RTW_EAPOL_EAP;
	if (len < RTW_EAPOL_KEY_END)
		return RTW_EAPOL_SHORT;

	info = ((u16)p[RTW_EAPOL_KEY_INFO_OFF] << 8) | p[RTW_EAPOL_KEY_INFO_OFF + 1];
	data_len = ((u16)p[RTW_EAPOL_KEY_DATA_LEN_OFF] << 8) | p[RTW_EAPOL_KEY_DATA_LEN_OFF + 1];

	if (!(info & RTW_EAPOL_KEY_INFO_KEY_TYPE))
		return info & RTW_EAPOL_KEY_INFO_ACK ? RTW_EAPOL_GROUP_1 : RTW_EAPOL_GROUP_2;
	if (info & RTW_EAPOL_KEY_INFO_MIC) {
		if (data_len == 0)
			return RTW_EAPOL_4WAY_4;
		return info & RTW_EAPOL_KEY_INFO_ACK ? RTW_EAPOL_4WAY_3 : RTW_EAPOL_4WAY_2;
	}
	return RTW_EAPOL_4WAY_1;
}

/* --- IPv4 and TCP headers of an Ethernet frame (rtw_st_ctl_rx()) --- */

#define RTW_BODY_ETH_HLEN	14
#define RTW_BODY_IPV4_HLEN	20	/* without options */
#define RTW_BODY_TCP_HLEN	20	/* without options */

/*
 * Where the TCP header of the Ethernet frame of len bytes at eth starts:
 * the frame carries IPv4 and TCP, and holds the IP header as long as its
 * IHL says and the fixed TCP header behind that. 0 when it is not such a
 * frame or does not hold both headers. An IHL below 5 (20 bytes) is no
 * IPv4 header: what it would put the TCP header on is the IP header.
 */
static inline u32 rtw_rx_ipv4_tcp_off(const u8 *eth, u32 len)
{
	const u8 *ip = eth + RTW_BODY_ETH_HLEN;
	u32 ihl;

	if (len < RTW_BODY_ETH_HLEN + RTW_BODY_IPV4_HLEN || eth[12] != 0x08 || eth[13] != 0x00)
		return 0;
	if (ip[9] != 6)
		return 0;
	ihl = (u32)(ip[0] & 0x0f) * 4;
	if (ihl < RTW_BODY_IPV4_HLEN)
		return 0;
	if (len < RTW_BODY_ETH_HLEN + ihl + RTW_BODY_TCP_HLEN)
		return 0;
	return RTW_BODY_ETH_HLEN + ihl;
}

/* --- TKIP: the Michael MIC (recvframe_chkmic()) --- */

#define RTW_BODY_TKIP_MIC_LEN	8

/*
 * The bytes the Michael MIC of a decrypted TKIP frame of len bytes covers:
 * the body behind the header (hdrlen) and IV, up to the MIC, which takes
 * the 8 bytes before the ICV. 0 when the frame is too short to hold the
 * MIC; else 1, with *data_len set, and the MIC at body + *data_len.
 */
static inline int rtw_rx_tkip_mic_body(u32 len, u32 hdrlen, u32 iv_len, u32 icv_len, u32 *data_len)
{
	if (len < hdrlen + iv_len + icv_len + RTW_BODY_TKIP_MIC_LEN)
		return 0;
	*data_len = len - hdrlen - iv_len - icv_len - RTW_BODY_TKIP_MIC_LEN;
	return 1;
}

#endif /* __RTW_RX_BODY_H__ */
