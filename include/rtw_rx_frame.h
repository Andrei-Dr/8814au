/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What a received 802.11 frame of a given length can be asked for.
 *
 * The frame control field decides which header fields exist; the length
 * decides which of them are really there. Both come from the air. This file
 * turns the two into answers the RX path can rely on: the header length, the
 * minimum length of the frame's type and subtype, and address accessors that
 * return NULL instead of a pointer past the frame.
 *
 * Like rtl8814a_rxparse.h it uses no driver or kernel API, so that
 * tools/rx-parser-test can compile and exercise it in user space.
 */
#ifndef __RTW_RX_FRAME_H__
#define __RTW_RX_FRAME_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

/* frame control, first byte: version, type, subtype (in place) */
#define RTW_RX_FC_VERSION(f)	((f)[0] & 0x03)
#define RTW_RX_FC_TYPE(f)	((f)[0] & 0x0c)
#define RTW_RX_FC_STYPE(f)	((f)[0] & 0xf0)
#define RTW_RX_FTYPE_MGMT	0x00
#define RTW_RX_FTYPE_CTRL	0x04
#define RTW_RX_FTYPE_DATA	0x08
#define RTW_RX_STYPE_CTRL_WRAPPER	0x70
#define RTW_RX_STYPE_BAR	0x80
#define RTW_RX_STYPE_CTS	0xc0
#define RTW_RX_STYPE_ACK	0xd0
#define RTW_RX_STYPE_QOS	0x80	/* data: QoS subtypes */
/* frame control, second byte */
#define RTW_RX_FC1_TODS		0x01
#define RTW_RX_FC1_FROMDS	0x02
#define RTW_RX_FC1_PROTECTED	0x40
#define RTW_RX_FC1_ORDER	0x80

#define RTW_RX_HDR_MIN		10	/* frame control, duration, RA: ACK and CTS */
#define RTW_RX_HDR_A2		16	/* ... and a transmitter address */
#define RTW_RX_HDR_A3		24	/* management and data header */
#define RTW_RX_HTC_LEN		4	/* HT Control, behind the header of a frame that has it */

enum rtw_rx_hdr_res {
	RTW_RX_HDR_OK = 0,
	RTW_RX_HDR_VERSION,	/* protocol version not 0 */
	RTW_RX_HDR_TYPE,	/* extension frame: not handled */
	RTW_RX_HDR_SHORT,	/* shorter than the header of its type */
	RTW_RX_HDR_MGMT_SHORT,	/* management frame shorter than its subtype's fixed fields */
	RTW_RX_HDR_DATA_SHORT,	/* data frame shorter than its own header says */
	RTW_RX_HDR_GROUP_TA,	/* management or data frame from a group address */
};

struct rtw_rx_hdr {
	u8 type;	/* RTW_RX_FTYPE_* */
	u8 stype;	/* subtype bits in place */
	/*
	 * Management and data: the MAC header, with address 4, QoS control
	 * and HT control where the frame has them. Control: the fields every
	 * frame of the subtype has (10 for one without a transmitter address).
	 */
	u8 hdrlen;
	u8 to_ds;
	u8 from_ds;
	u8 qos;		/* data frame with a QoS control field */
	u8 order;
	u8 prot;		/* Protected Frame bit */
};

/* bytes of fixed fields after the header, per management subtype */
static inline u8 rtw_rx_mgmt_fixed_len(u8 stype)
{
	static const u8 fixed[16] = {
		4,	/* association request: capability, listen interval */
		6,	/* association response: capability, status, AID */
		10,	/* reassociation request: capability, listen interval, current AP */
		6,	/* reassociation response */
		0,	/* probe request */
		12,	/* probe response: timestamp, beacon interval, capability */
		10,	/* timing advertisement: timestamp, capability */
		0,	/* reserved */
		12,	/* beacon */
		0,	/* ATIM */
		2,	/* disassociation: reason */
		6,	/* authentication: algorithm, transaction, status */
		2,	/* deauthentication: reason */
		1,	/* action: category */
		1,	/* action no ack: category */
		0,	/* reserved */
	};

	return fixed[stype >> 4];
}

/*
 * The body an action frame must have for the driver's handler of its
 * category and action code to read it: the category and the action code,
 * then the fixed fields that handler takes without looking at the length.
 * A shorter frame cannot be a valid one of its kind and is not dispatched.
 * action is the second byte of the body; it is not looked at for a body of
 * one byte (the answer is at least 2 either way).
 */
static inline u8 rtw_rx_action_min_body(u8 category, u8 action)
{
	switch (category) {
	case 3:		/* block ack */
		/* ADDBA request and response: dialog token, 2 + 2 + 2 bytes; DELBA: parameters, reason */
		return action <= 1 ? 9 : 6;
	case 4:		/* public */
		if (action == 0)
			return 5;	/* 20/40 coexistence: one element with a byte of body */
		if (action == 9)
			return 8;	/* vendor specific: OUI and type, subtype, dialog token */
		return 3;		/* dialog token */
	case 5:		/* radio measurement: dialog token, then per action */
		if (action == 0)
			return 10;	/* request: repetitions; a measurement request element's id, length, token, mode, type */
		if (action == 1)
			return 8;	/* report: a measurement report element's id, length, token, mode, type */
		if (action == 2)
			return 5;	/* link measurement request: transmit power used, max transmit power */
		if (action == 3)
			return 11;	/* link measurement report: TPC report element, antennas, RCPI, RSNI */
		return 3;		/* neighbor report request and response */
	case 7:		/* HT: one byte behind the action code */
	case 21:	/* VHT: the same */
		return 3;
	case 8:		/* SA query: transaction ID */
		return 4;
	case 0x7f:	/* vendor specific (Wi-Fi Direct): OUI and type, subtype, dialog token */
		return 7;
	default:	/* spectrum management and the rest: the action code */
		return 2;
	}
}

/*
 * 1 when the body of an action frame, body_len bytes behind the header,
 * holds what the handler of its category and action code reads, else 0.
 * Received frames are asked this once, in OnAction(); a frame that user
 * space hands over to be sent goes through some of the same parsers and
 * has to be asked too.
 */
static inline int rtw_rx_action_body_ok(const u8 *body, u32 body_len)
{
	return body_len >= 2 && body_len >= rtw_rx_action_min_body(body[0], body[1]);
}

/*
 * 1 when the driver's own Wi-Fi Direct handler answers a received presence
 * request, else 0.
 * @go: the interface's P2P role is group owner
 * @p2p_none: its P2P state is none
 * @sender_assoc: the frame's transmitter is a station associated to it
 *
 * A client asks its group owner about the owner's absence periods; nobody
 * else has one to answer. The request comes from anyone in range who knows
 * the adapter's address, so only a group owner answers it (role GO, P2P
 * running), and only to one of its associated stations; a station, an
 * access point without P2P and a P2P device send nothing.
 */
static inline int rtw_rx_p2p_presence_answered(int go, int p2p_none, int sender_assoc)
{
	return go && !p2p_none && sender_assoc;
}

/*
 * No station sends from a group address: the transmitter address of a
 * management or data frame is an individual address (802.11-2020 9.3.2.1,
 * 9.3.3.2). A frame with the group bit there is forged, and it is refused
 * before anything looks its sender up: the station table keeps the
 * broadcast entry under the group addresses (rtw_get_stainfo() finds it for
 * any of them, which the transmit side needs), so the lookup by address 2
 * of every receive handler took that entry for the sender. An
 * authentication frame from 01:00:00:00:00:00 made an AP free it, and the
 * entry has no management frame protection, so an unprotected robust frame
 * from a group address passed the protection rules on a protected link.
 * In a control frame the bit is bandwidth signaling, not a group address
 * (rtw_rx_ctrl_frame_peer()).
 */
static inline int rtw_rx_ta_is_group(const u8 *f)
{
	return f[RTW_RX_HDR_MIN] & 0x01;
}

/*
 * Classify a frame of len bytes (FCS not included). On RTW_RX_HDR_OK every
 * field of *h is set and the frame holds at least h->hdrlen bytes, a
 * management frame also the fixed fields of its subtype, and a protected
 * data frame 8 more bytes (the shortest IV + ICV of any cipher); the
 * transmitter address of a management or data frame is an individual one.
 */
static inline enum rtw_rx_hdr_res rtw_rx_hdr_parse(const u8 *f, u32 len, struct rtw_rx_hdr *h)
{
	if (len < RTW_RX_HDR_MIN)
		return RTW_RX_HDR_SHORT;
	if (RTW_RX_FC_VERSION(f) != 0)
		return RTW_RX_HDR_VERSION;

	h->type = RTW_RX_FC_TYPE(f);
	h->stype = RTW_RX_FC_STYPE(f);
	h->to_ds = !!(f[1] & RTW_RX_FC1_TODS);
	h->from_ds = !!(f[1] & RTW_RX_FC1_FROMDS);
	h->order = !!(f[1] & RTW_RX_FC1_ORDER);
	h->prot = !!(f[1] & RTW_RX_FC1_PROTECTED);
	h->qos = 0;

	switch (h->type) {
	case RTW_RX_FTYPE_CTRL:
		if (h->stype == RTW_RX_STYPE_ACK || h->stype == RTW_RX_STYPE_CTS
			|| h->stype == RTW_RX_STYPE_CTRL_WRAPPER)
			h->hdrlen = RTW_RX_HDR_MIN;
		else if (h->stype == RTW_RX_STYPE_BAR)
			h->hdrlen = RTW_RX_HDR_A2 + 4;	/* BAR control, starting sequence */
		else
			h->hdrlen = RTW_RX_HDR_A2;
		if (len < h->hdrlen)
			return RTW_RX_HDR_SHORT;
		return RTW_RX_HDR_OK;

	case RTW_RX_FTYPE_MGMT:
		h->hdrlen = RTW_RX_HDR_A3;
		/* HT Control: every management frame with the Order bit has it */
		if (h->order)
			h->hdrlen += RTW_RX_HTC_LEN;
		if (len < RTW_RX_HDR_A3)
			return RTW_RX_HDR_SHORT;
		if (len < (u32)h->hdrlen + rtw_rx_mgmt_fixed_len(h->stype))
			return RTW_RX_HDR_MGMT_SHORT;
		if (rtw_rx_ta_is_group(f))
			return RTW_RX_HDR_GROUP_TA;
		return RTW_RX_HDR_OK;

	case RTW_RX_FTYPE_DATA:
		h->qos = !!(h->stype & RTW_RX_STYPE_QOS);
		h->hdrlen = RTW_RX_HDR_A3;
		if (h->to_ds && h->from_ds)
			h->hdrlen += 6;		/* address 4 */
		if (h->qos) {
			h->hdrlen += 2;		/* QoS control */
			/* HT Control: QoS data only; in other data frames the Order bit adds nothing */
			if (h->order)
				h->hdrlen += 4;
		}
		if (len < RTW_RX_HDR_A3)
			return RTW_RX_HDR_SHORT;
		if (len < (u32)h->hdrlen + (h->prot ? 8 : 0))
			return RTW_RX_HDR_DATA_SHORT;
		if (rtw_rx_ta_is_group(f))
			return RTW_RX_HDR_GROUP_TA;
		return RTW_RX_HDR_OK;

	default:
		return RTW_RX_HDR_TYPE;
	}
}

/*
 * A management frame with the Order bit set carries 4 bytes of HT Control
 * between its header and its body (rtw_rx_hdr_parse() counted them: hdrlen
 * 28). No reader of a management frame knows that: the handlers, the
 * decryption and what is handed to cfg80211 all take the body at byte 24. So
 * the header is moved up over the field, and the frame then starts
 * RTW_RX_HTC_LEN bytes later and is that much shorter.
 *
 * The Order bit stays set until the frame is verified: frame control is part
 * of what CCMP and BIP authenticate, with that bit as it was sent (HT
 * Control itself is not). rtw_rx_mgmt_clear_order() then makes the frame say
 * what it holds.
 */
static inline void rtw_rx_mgmt_strip_htc(u8 *f)
{
	memmove(f + RTW_RX_HTC_LEN, f, RTW_RX_HDR_A3);
}

static inline void rtw_rx_mgmt_clear_order(u8 *f)
{
	f[1] &= (u8)~RTW_RX_FC1_ORDER;
}

/*
 * The transmitter address of a frame of len bytes, or NULL when a frame of
 * this type and length has none. Needs no prior rtw_rx_hdr_parse(): monitor
 * mode and the PHY statistics look at frames nothing has validated, FCS
 * errors included.
 */
static inline const u8 *rtw_rx_frame_ta(const u8 *f, u32 len)
{
	u8 stype;

	if (len < RTW_RX_HDR_A2)
		return NULL;
	if (RTW_RX_FC_TYPE(f) == RTW_RX_FTYPE_CTRL) {
		stype = RTW_RX_FC_STYPE(f);
		if (stype == RTW_RX_STYPE_ACK || stype == RTW_RX_STYPE_CTS
			|| stype == RTW_RX_STYPE_CTRL_WRAPPER)
			return NULL;
	}
	return f + 10;
}

/*
 * The station a control frame is from. A control frame sent as a non-HT
 * duplicate may set the group bit of its transmitter address to say that it
 * signals its bandwidth (a VHT access point does that on sounding
 * announcements, block ack requests and the like); no station has a group
 * address, so the bit is not part of who sent the frame. The frame must hold
 * a transmitter address: RTW_RX_HDR_A2 bytes, see rtw_rx_frame_ta().
 */
static inline void rtw_rx_ctrl_frame_peer(const u8 *f, u8 *peer)
{
	int i;

	for (i = 0; i < 6; i++)
		peer[i] = f[10 + i];
	peer[0] &= 0xfe;
}

/* the BSSID of a management or data frame of len bytes, or NULL */
static inline const u8 *rtw_rx_frame_bssid(const u8 *f, u32 len)
{
	u8 type;

	if (len < RTW_RX_HDR_A3)
		return NULL;
	type = RTW_RX_FC_TYPE(f);
	if (type != RTW_RX_FTYPE_MGMT && type != RTW_RX_FTYPE_DATA)
		return NULL;

	switch (f[1] & (RTW_RX_FC1_TODS | RTW_RX_FC1_FROMDS)) {
	case 0:
		return f + 16;	/* address 3 */
	case RTW_RX_FC1_FROMDS:
		return f + 10;	/* address 2 */
	default:
		return f + 4;	/* address 1 */
	}
}

#endif /* __RTW_RX_FRAME_H__ */
