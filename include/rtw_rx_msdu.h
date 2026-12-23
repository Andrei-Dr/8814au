/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What may be handed to the stack.
 *
 * An MSDU is an Ethernet frame by the time it is delivered, whether it came
 * alone in a data frame or as one of the subframes of an A-MSDU. Three things
 * are decided on it here, as mac80211 decides them:
 *
 * - the gate (rtw_rx_msdu_gate): a link with a key takes nothing that was
 *   not protected with it, and nothing at all before the 802.1X port of the
 *   peer is open. The one exception is the key handshake itself (EAPOL),
 *   which has to work before there is a key, and which is taken only when
 *   addressed to this station or to the PAE group address;
 *
 * - what an access point sends back to the air (rtw_rx_ap_may_forward): a
 *   frame for another station of its BSS or for a group address, and never
 *   the key handshake, which the gate took without asking for a key;
 *
 * - the walk over an A-MSDU (rtw_rx_amsdu_next): the bit that makes a
 *   frame an A-MSDU is not covered by the frame's integrity check, so an
 *   attacker can set it on a recorded frame and have an ordinary packet
 *   read as subframes of their own making. An ordinary packet starts with
 *   an LLC/SNAP header, which then stands where a subframe's destination
 *   address would: an A-MSDU with such a subframe is refused as a whole.
 *
 * Like the other RX parser headers this one uses no driver or kernel API,
 * so that tools/rx-parser-test can compile and exercise it in user space.
 */
#ifndef __RTW_RX_MSDU_H__
#define __RTW_RX_MSDU_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include "rxparse_host.h"
#endif

#define RTW_RX_ETH_ALEN		6
#define RTW_RX_ETH_HLEN		14
#define RTW_RX_ETH_P_PAE	0x888e	/* EAPOL */

static inline int rtw_rx_addr_equal(const u8 *a, const u8 *b)
{
	return memcmp(a, b, RTW_RX_ETH_ALEN) == 0;
}

static inline int rtw_rx_addr_is_group(const u8 *a)
{
	return a[0] & 1;
}

enum rtw_rx_gate {
	RTW_RX_GATE_PASS = 0,
	RTW_RX_GATE_EAPOL_DA,	/* EAPOL, but not addressed to this station */
	RTW_RX_GATE_PORT,	/* the 802.1X port of the transmitter is not open */
	RTW_RX_GATE_PLAIN,	/* not protected, on a link that has a key */
};

/*
 * Whether the MSDU with Ethernet header eth (14 bytes) may be delivered.
 * own: this interface's address. port_open: the transmitter passed 802.1X
 * (or the link uses none). is_protected: the frame it came in was protected
 * and passed decryption. key_set: there is a key for this kind of frame
 * (pairwise for a unicast receiver address, group otherwise).
 *
 * EAPOL is taken, protected or not, when addressed to this station or to
 * the PAE group address, and never otherwise: an access point must not
 * forward it, and a station has no use for someone else's handshake. What
 * is taken here an access point does not forward either: the PAE group
 * address is a group address (rtw_rx_ap_may_forward()).
 */
static inline enum rtw_rx_gate rtw_rx_msdu_gate(const u8 *eth, const u8 *own, int port_open,
						int is_protected, int key_set)
{
	static const u8 pae_group[RTW_RX_ETH_ALEN] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x03 };

	if (eth[12] == (RTW_RX_ETH_P_PAE >> 8) && eth[13] == (RTW_RX_ETH_P_PAE & 0xff)) {
		if (rtw_rx_addr_equal(eth, own) || rtw_rx_addr_equal(eth, pae_group))
			return RTW_RX_GATE_PASS;
		return RTW_RX_GATE_EAPOL_DA;
	}
	if (!port_open)
		return RTW_RX_GATE_PORT;
	if (!is_protected && key_set)
		return RTW_RX_GATE_PLAIN;
	return RTW_RX_GATE_PASS;
}

/*
 * key_set of rtw_rx_msdu_gate() and of rtw_rx_trust(): whether there is a key
 * that should have protected a frame of this kind. cipher_set: the
 * transmitter's entry has a cipher for it (or the interface, for an entry
 * that follows the interface's settings). ap_bss_keyed: this interface runs
 * the BSS, as an AP, and the BSS uses key management (WPA, WPA2, WPA3).
 *
 * In such a BSS every data frame is protected but the key handshake,
 * whatever the entry says. A station's entry gets its pairwise cipher there
 * with its key, so an entry without one has no key yet, lost it, or never
 * associated (one made by an authentication alone, the AP's own): asked
 * alone, it answered "no cipher" for all of them, which read as "an open
 * link", and with a port flag that an association had never closed the
 * frame went up and was forwarded.
 */
static inline int rtw_rx_key_expected(int cipher_set, int ap_bss_keyed)
{
	return cipher_set || ap_bss_keyed;
}

/*
 * Whether an access point sends an MSDU it received back to the air: to the
 * station it is addressed to, or to its BSS when the address is a group's.
 * eth: the MSDU as an Ethernet frame of len bytes. own: this interface's
 * address. isolate: the access point's owner asked that the stations of its
 * BSS not reach each other through it. The caller finds whom the frame is
 * for; this says whether it may go there at all.
 *
 * Never an 802.1X frame, whomever it is addressed to. 802.1X runs between
 * one station and the authenticator, and the gate above takes it from a
 * station that has no key yet, ahead of the port: forwarded, it is a frame
 * of that station's making which the access point sends on as traffic of
 * its BSS, to every station when it is addressed to the PAE group address,
 * which is a group address. mac80211 bridges no frame of the control port
 * protocol either.
 *
 * Nothing when the access point's owner asked for isolation (hostapd's
 * ap_isolate): a frame from one station for another, or for a group, is
 * then the stack's alone, where a bridge applies its own rules, as
 * mac80211 does for an interface that does not bridge packets.
 *
 * Not a frame for the access point itself, and not one too short to hold an
 * Ethernet header: neither its type nor its destination can be read. All
 * of these go to the stack and nowhere else.
 */
static inline int rtw_rx_ap_may_forward(const u8 *eth, u32 len, const u8 *own, int isolate)
{
	if (len < RTW_RX_ETH_HLEN)
		return 0;
	if (isolate)
		return 0;
	if (eth[12] == (RTW_RX_ETH_P_PAE >> 8) && eth[13] == (RTW_RX_ETH_P_PAE & 0xff))
		return 0;
	if (rtw_rx_addr_equal(eth, own))
		return 0;
	return 1;
}

/*
 * Whether the interface whose address is own hands the frame of len bytes
 * that starts with Ethernet header eth to the stack with own as destination:
 * an 802.1X frame (type 0x888e) for any other destination, as mainline does
 * before it delivers a control-port frame
 * (ieee80211_deliver_skb_to_local_stack(), for every interface type). 802.1X
 * over 802.11 addresses the peer's own address; a frame for the PAE group
 * address (01:80:c2:00:00:03) reaches the authenticator or supplicant all
 * the same once it carries the interface's address, and a bridge the
 * interface is a port of then has no group destination to pass on to its
 * other ports, for a peer that holds no key yet. No role is asked: an access
 * point, a P2P group owner and a station get the same answer.
 *
 * Every other frame is left as it is: every other type (the
 * pre-authentication type 0x88c7 among them), 802.1X for the interface's own
 * address, a frame too short to hold an Ethernet header. The gate takes
 * 802.1X only for the interface's own address or the PAE group address
 * (rtw_rx_msdu_gate()), so the PAE group address is the one destination this
 * changes on the receive path. That holds for every build that compiles:
 * rtw_rx_gate() passes over the gate for mesh, which the build refuses, and
 * for a frame without a station entry, which validate_recv_data_frame()
 * drops before.
 */
static inline int rtw_rx_pae_to_own(const u8 *eth, u32 len, const u8 *own)
{
	if (len < RTW_RX_ETH_HLEN)
		return 0;
	if (eth[12] != (RTW_RX_ETH_P_PAE >> 8) || eth[13] != (RTW_RX_ETH_P_PAE & 0xff))
		return 0;
	return !rtw_rx_addr_equal(eth, own);
}

/* an A-MSDU: the body of a data frame, behind the 802.11 header and IV, without the ICV */
struct rtw_rx_amsdu {
	const u8 *pos;
	u32 remain;
};

struct rtw_rx_subframe {
	const u8 *da;	/* destination, source: 6 bytes each */
	const u8 *sa;
	const u8 *data;	/* the MSDU: LLC/SNAP header and payload */
	u16 len;
};

enum rtw_rx_amsdu_res {
	RTW_RX_AMSDU_OK = 0,	/* *sf is the next subframe */
	RTW_RX_AMSDU_END,	/* no more subframes */
	RTW_RX_AMSDU_BAD,	/* not an A-MSDU: nothing of it may be delivered */
};

static inline void rtw_rx_amsdu_start(struct rtw_rx_amsdu *it, const u8 *body, u32 len)
{
	it->pos = body;
	it->remain = len;
}

/*
 * The next subframe: a 14-byte header (destination, source, length) and
 * that many bytes of MSDU, padded to a multiple of 4 except behind the last
 * one. RTW_RX_AMSDU_BAD when what is left is neither: a header or a length
 * that does not fit, or a destination that is an LLC/SNAP header (see the
 * top of this file). The subframes handed out before must then not be
 * delivered either, and the walk stays where it is: asked again, it gives
 * the same answer. Every span handed out lies inside the A-MSDU.
 */
static inline enum rtw_rx_amsdu_res rtw_rx_amsdu_next(struct rtw_rx_amsdu *it, struct rtw_rx_subframe *sf)
{
	static const u8 llc_snap[RTW_RX_ETH_ALEN] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };
	u32 len, step, pad;

	if (it->remain == 0)
		return RTW_RX_AMSDU_END;

	if (it->remain < RTW_RX_ETH_HLEN)
		return RTW_RX_AMSDU_BAD;
	len = ((u32)it->pos[12] << 8) | it->pos[13];
	if (len > it->remain - RTW_RX_ETH_HLEN)
		return RTW_RX_AMSDU_BAD;
	if (rtw_rx_addr_equal(it->pos, llc_snap))
		return RTW_RX_AMSDU_BAD;

	sf->da = it->pos;
	sf->sa = it->pos + RTW_RX_ETH_ALEN;
	sf->data = it->pos + RTW_RX_ETH_HLEN;
	sf->len = (u16)len;

	step = RTW_RX_ETH_HLEN + len;
	pad = (4 - step) & 3;
	if (it->remain - step <= pad) {
		/* the last subframe, with or without (all of) its padding */
		it->remain = 0;
	} else {
		it->pos += step + pad;
		it->remain -= step + pad;
	}
	return RTW_RX_AMSDU_OK;
}

/*
 * Whether a subframe is addressed as its A-MSDU allows. check_da: the
 * destination of the frame that carried the A-MSDU; a subframe must be for
 * it or for a group (a station takes nothing an AP did not send to it).
 * check_sa: the source of that frame; a subframe must come from it (an AP
 * takes nothing a station sends in another's name). NULL: not checked.
 */
static inline int rtw_rx_subframe_addr_ok(const struct rtw_rx_subframe *sf, const u8 *check_da, const u8 *check_sa)
{
	if (check_da && !rtw_rx_addr_is_group(sf->da) && !rtw_rx_addr_equal(sf->da, check_da))
		return 0;
	if (check_sa && !rtw_rx_addr_equal(sf->sa, check_sa))
		return 0;
	return 1;
}

#endif /* __RTW_RX_MSDU_H__ */
