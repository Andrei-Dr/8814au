/* SPDX-License-Identifier: GPL-2.0 */
/*
 * RTL8814A USB RX aggregate parser.
 *
 * A bulk-in transfer carries one or more packets, each a 24-byte RX
 * descriptor, an optional driver-info block (the PHY status), an optional
 * shift and the payload: a received 802.11 frame or a firmware report (C2H).
 * Packets are padded to 8 bytes. Every length in there comes from the device,
 * so this file is the one place that turns the buffer into spans: whatever it
 * hands out lies inside the buffer, and nothing after it does arithmetic on a
 * descriptor length again.
 *
 * It uses no driver or kernel API on purpose: tools/rx-parser-test compiles
 * this same file in user space and feeds it crafted and random aggregates
 * under the address and undefined-behavior sanitizers.
 */
#ifndef __RTL8814A_RXPARSE_H__
#define __RTL8814A_RXPARSE_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

#define RTL8814A_RXD_SIZE		24	/* RX descriptor */
#define RTL8814A_RX_PHYST_SIZE		32	/* driver info when present: the PHY status */
#define RTL8814A_RX_MAX_PKT_LEN		11454	/* the largest MPDU 802.11 carries (VHT) */
/*
 * The largest bulk packet of the buses the chip is on: 1024 bytes on USB 3,
 * 512 on USB 2 at high speed. The RX buffer is a whole number of them, so a
 * transfer that fills it ends on a bus packet's end.
 */
#define RTL8814A_RX_BULK_MAX		1024
#define RTL8814A_RX_RATE_MAX		0x53	/* VHT 4SS MCS9, the last rate code */
#define RTL8814A_RX_FCS_LEN		4
/* the shortest 802.11 frame: ACK or CTS, frame control + duration + RA */
#define RTL8814A_RX_MIN_FRAME_LEN	10

enum rtl8814a_rx_res {
	RTL8814A_RX_END = 0,	/* nothing (more) to parse */

	/* a packet to hand on: every span of it is valid */
	RTL8814A_RX_FRAME,	/* received 802.11 frame */
	RTL8814A_RX_C2H,	/* firmware report */

	/* this packet is skipped; the walk goes on behind it */
	RTL8814A_RX_BAD_DRVINFO,	/* driver info neither absent nor a PHY status */
	RTL8814A_RX_BAD_LEN,	/* longer than any MPDU */
	RTL8814A_RX_BAD_RATE,	/* rate code past the last one */
	RTL8814A_RX_BAD_PHYST,	/* PHY status flagged, no driver info to hold it */
	RTL8814A_RX_CRC_ERR,	/* FCS error, not asked for */
	RTL8814A_RX_ICV_ERR,	/* ICV error, not asked for */
	RTL8814A_RX_RUNT,	/* shorter than an ACK with its FCS */

	/* the lengths do not add up: the walk ends here, the rest is lost */
	RTL8814A_RX_BAD_CHAIN,
};

/* one packet of the aggregate; spans are only set for FRAME and C2H */
struct rtl8814a_rx_pkt {
	const u8 *desc;		/* RTL8814A_RXD_SIZE bytes, set for every result but END */
	const u8 *phy_status;	/* RTL8814A_RX_PHYST_SIZE bytes, or NULL */
	const u8 *data;		/* len bytes: the frame or the report */
	u16 len;		/* a frame's FCS is included only if kept */
	u8 is_c2h;		/* the descriptor announces a firmware report */
	u8 rate;		/* at most RTL8814A_RX_RATE_MAX for a frame */
	u8 crc_err;
	u8 icv_err;
	u8 drvinfo_sz;		/* bytes */
	u8 shift_sz;		/* bytes */
	/*
	 * The walk was one for a monitor interface (keep_fcs): it hands on
	 * what the walk for any other interface drops, and fcs_kept bytes of
	 * FCS stay at the end of a frame's data (rtw_rx_mon_walk.h).
	 */
	u8 for_monitor;
	u8 fcs_kept;
};

struct rtl8814a_rx_agg {
	const u8 *pos;
	u32 remain;
	u8 fcs_len;	/* FCS bytes the MAC appends to a frame: 4 or 0 */
	u8 keep_fcs;	/* hand the FCS on with the frame (monitor mode) */
	u8 pass_errors;	/* hand on CRC/ICV-error frames (monitor mode) */
};

static inline u32 rtl8814a_rxd_dword(const u8 *desc, unsigned int n)
{
	const u8 *p = desc + 4 * n;

	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void rtl8814a_rx_agg_init(struct rtl8814a_rx_agg *agg,
	const u8 *buf, u32 len, u8 fcs_len, u8 keep_fcs, u8 pass_errors)
{
	agg->pos = buf;
	agg->remain = len;
	agg->fcs_len = fcs_len;
	agg->keep_fcs = keep_fcs;
	agg->pass_errors = pass_errors;
}

/*
 * The next packet of the aggregate. Returns END once the remainder cannot
 * hold a descriptor and a payload byte (the padding behind the last packet
 * is not a packet), and after BAD_CHAIN.
 */
static inline enum rtl8814a_rx_res
rtl8814a_rx_agg_next(struct rtl8814a_rx_agg *agg, struct rtl8814a_rx_pkt *pkt)
{
	const u8 *desc = agg->pos;
	u32 dw0, pkt_len, drvinfo_sz, shift_sz, pkt_offset, step, min_len;
	enum rtl8814a_rx_res res;

	if (agg->remain <= RTL8814A_RXD_SIZE) {
		agg->remain = 0;
		return RTL8814A_RX_END;
	}

	dw0 = rtl8814a_rxd_dword(desc, 0);
	pkt_len = dw0 & 0x3fff;
	drvinfo_sz = ((dw0 >> 16) & 0xf) * 8;
	shift_sz = (dw0 >> 24) & 0x3;

	pkt->desc = desc;
	pkt->phy_status = NULL;
	pkt->data = NULL;
	pkt->len = 0;
	pkt->is_c2h = (rtl8814a_rxd_dword(desc, 2) >> 28) & 0x1;
	pkt->rate = rtl8814a_rxd_dword(desc, 3) & 0x7f;
	pkt->crc_err = (dw0 >> 14) & 0x1;
	pkt->icv_err = (dw0 >> 15) & 0x1;
	pkt->drvinfo_sz = drvinfo_sz;
	pkt->shift_sz = shift_sz;
	pkt->for_monitor = agg->keep_fcs;
	pkt->fcs_kept = 0;

	/* at most 24 + 120 + 3 + 16383: no overflow */
	pkt_offset = RTL8814A_RXD_SIZE + drvinfo_sz + shift_sz + pkt_len;

	if (pkt_len == 0 || pkt_offset > agg->remain) {
		agg->remain = 0;
		return RTL8814A_RX_BAD_CHAIN;
	}

	/*
	 * From here the packet is inside the buffer and its length locates
	 * the next one, whatever else is wrong with it. Packets are padded
	 * to 8 bytes; the last one may end the transfer unpadded.
	 */
	step = (pkt_offset + 7) & ~7u;
	if (step >= agg->remain) {
		agg->remain = 0;
	} else {
		agg->pos += step;
		agg->remain -= step;
	}

	if (drvinfo_sz != 0 && drvinfo_sz != RTL8814A_RX_PHYST_SIZE)
		return RTL8814A_RX_BAD_DRVINFO;
	if (pkt_len > RTL8814A_RX_MAX_PKT_LEN)
		return RTL8814A_RX_BAD_LEN;

	/* nothing reads the rate or the PHY status of a report */
	if (!pkt->is_c2h) {
		if (pkt->rate > RTL8814A_RX_RATE_MAX)
			return RTL8814A_RX_BAD_RATE;
		if ((dw0 & (1u << 26)) && drvinfo_sz == 0)
			return RTL8814A_RX_BAD_PHYST;
	}

	min_len = RTL8814A_RX_MIN_FRAME_LEN + agg->fcs_len;

	/*
	 * An error frame is handed on only when asked for, flagged, and
	 * never when it is too short to be a frame at all. Nobody asks for a
	 * firmware report the MAC flagged as corrupt.
	 */
	if (pkt->crc_err || pkt->icv_err) {
		if (!agg->pass_errors || pkt->is_c2h || pkt_len < min_len)
			return pkt->crc_err ? RTL8814A_RX_CRC_ERR : RTL8814A_RX_ICV_ERR;
	}

	if (pkt->is_c2h) {
		res = RTL8814A_RX_C2H;
	} else {
		/*
		 * Less than an ACK (with its FCS, if the MAC appends one) is
		 * not a frame: the receiver address is read from every frame,
		 * and stripping the FCS from less would wrap the length.
		 */
		if (pkt_len < min_len)
			return RTL8814A_RX_RUNT;
		if (!agg->keep_fcs)
			pkt_len -= agg->fcs_len;
		else
			pkt->fcs_kept = agg->fcs_len;
		if (dw0 & (1u << 26))
			pkt->phy_status = desc + RTL8814A_RXD_SIZE;
		res = RTL8814A_RX_FRAME;
	}

	pkt->data = desc + RTL8814A_RXD_SIZE + drvinfo_sz + shift_sz;
	pkt->len = (u16)pkt_len;
	return res;
}

/*
 * Frames by PHY status and shift.
 *
 * The PHY status is read right behind the descriptor, whatever the shift
 * (phy_status above); mainline rtw88 reads it behind the shift. Both places
 * lie inside the packet. Which one this chip uses when it shifts a frame
 * that has a PHY status is not known. On the 8814AU a nonzero shift was not
 * observed on any of 454768 received frames across a download, an upload and
 * a monitor capture (33974 of them with a PHY status), so the position with
 * a shift is unexercised on this chip. A build with CONFIG_PROC_DEBUG counts
 * every frame handed on here (ethtool -S: rx_physt, rx_shift,
 * rx_physt_shift); the default build does not, so its RX walk pays nothing
 * for it.
 */
struct rtl8814a_rx_physt_stat {
	u32 physt;		/* frames with a PHY status */
	u32 shift;		/* frames with a nonzero shift */
	u32 physt_shift;	/* frames with both */
};

/* pkt: a packet rtl8814a_rx_agg_next() returned as RTL8814A_RX_FRAME */
static inline void rtl8814a_rx_physt_count(struct rtl8814a_rx_physt_stat *st,
	const struct rtl8814a_rx_pkt *pkt)
{
	if (pkt->phy_status)
		st->physt++;
	if (pkt->shift_sz) {
		st->shift++;
		if (pkt->phy_status)
			st->physt_shift++;
	}
}

/*
 * A result that says the 24 bytes read were not an RX descriptor of this
 * parser's format: its lengths do not fit the transfer, or it has a field
 * value no descriptor carries. For the first packet of a transfer that
 * means the transfer does not start with a packet.
 *
 * It is a sign, not a test: the middle of a packet can hold bytes that pass
 * for a descriptor. The one cause that is known beforehand is therefore not
 * left to it (rtl8814a_rx_xfer_goes_on()).
 */
static inline int rtl8814a_rx_res_not_desc(enum rtl8814a_rx_res res)
{
	return res == RTL8814A_RX_BAD_CHAIN || res == RTL8814A_RX_BAD_DRVINFO ||
		res == RTL8814A_RX_BAD_LEN || res == RTL8814A_RX_BAD_RATE ||
		res == RTL8814A_RX_BAD_PHYST;
}

/*
 * rtl8814a_rx_xfer_goes_on - does this bulk-in transfer go on from the one before?
 * @prev_full: the pipe's state (below); zero before the first transfer
 * @len: bytes this transfer delivered
 * @buf_len: bytes its buffer holds, a multiple of the bus packet size
 *
 * A transfer the chip makes longer than the RX buffer fills the buffer, the
 * host reports no error, and the rest comes as the next transfer of the
 * pipe. That one starts in the middle of a packet, and nothing in it says
 * where the next packet begins: its bytes are the payload of a frame, which
 * its sender chose. It is not walked. Neither is a transfer of which only
 * "full" is known: one that fits the buffer exactly is ended by a transfer
 * of no bytes, which is the one skipped then; where the chip sends none, the
 * transfer skipped is a whole one, and its frames are lost rather than
 * guessed at. A transfer of frames no longer than RTL8814A_RX_MAX_PKT_LEN
 * ends short of the buffer (rtw_rx_agg.h), so none of this costs a frame of
 * a sender that keeps to the standard.
 *
 * The pipe's state is RTL8814A_RX_XFER_FULL behind a transfer that filled
 * its buffer and RTL8814A_RX_XFER_CUT behind one that ended in an error
 * mid-stream (rtl8814a_rx_xfer_cut()); either way the transfer that
 * completes next is not walked, and the value returned says which.
 *
 * Every completion of the pipe moves the state, in the order they complete
 * and before anything is done with the transfer, a transfer that is then
 * dropped included: this function for one without an error,
 * rtl8814a_rx_xfer_cut() for one with an error.
 *
 * RTL8814A_RX_XFER_FULL is 1: this function stores the comparison itself,
 * and the RX self-test passes 1 to rtl8814a_rx_xfer_lost().
 */
#define RTL8814A_RX_XFER_FULL		1
#define RTL8814A_RX_XFER_CUT		2

static inline int rtl8814a_rx_xfer_goes_on(u8 *prev_full, u32 len, u32 buf_len)
{
	int goes_on = *prev_full;

	*prev_full = len >= buf_len;
	return goes_on;
}

/*
 * rtl8814a_rx_xfer_restart - the chip was initialized again
 *
 * Nothing is left of a transfer from before: what the chip still had to send
 * went with its power. The state would otherwise cost the whole first
 * transfer after a suspend or a power save that began just behind a transfer
 * which filled the buffer. A stop of the pipe with the chip up keeps the
 * state: the rest may come first when the pipe starts again.
 */
static inline void rtl8814a_rx_xfer_restart(u8 *prev_full)
{
	*prev_full = 0;
}

/*
 * rtl8814a_rx_xfer_cut - a bulk-in transfer completed with an error
 * @prev_full: the pipe's state (rtl8814a_rx_xfer_goes_on())
 * @len: bytes it delivered
 * @overran: its status says the host dropped bytes it received
 *
 * An error can end a transfer after some of its packets came, and then the
 * chip's next bytes may be the rest of an aggregate, from inside a packet:
 * bytes of a frame, which its sender chose, and nothing in them says where
 * the next packet begins. The same holds whatever the length when the host
 * received bytes it did not keep. So the transfer that completes next is
 * not walked. An error with nothing delivered and nothing dropped (an
 * unlink of a transfer still waiting, a stall or a bus error on its first
 * packet) leaves the state as it was: no byte of the chip's stream reached
 * this transfer. A cut is never cleared by a failed transfer behind it.
 */
static inline void rtl8814a_rx_xfer_cut(u8 *prev_full, u32 len, int overran)
{
	if (len || overran)
		*prev_full = RTL8814A_RX_XFER_CUT;
}

/*
 * rtl8814a_rx_xfer_lost - did a transfer that is not walked hold anything?
 * @goes_on: rtl8814a_rx_xfer_goes_on() of it
 * @len: bytes it delivered
 *
 * The transfer that only ends one which fitted the buffer exactly holds
 * nothing: no bytes, and never as many as a descriptor. Skipping it costs no
 * frame. Any other transfer behind a full one is the rest of a longer
 * transfer, or a whole transfer where the chip sent no such end, and what it
 * held is lost. The count of these is the count of the times frames were
 * given up for this cause; a count of all skipped transfers would move
 * without a loss and say nothing. A transfer skipped behind a cut is not
 * one of them: the error before it is counted where it is handled.
 */
static inline int rtl8814a_rx_xfer_lost(int goes_on, u32 len)
{
	return goes_on == RTL8814A_RX_XFER_FULL && len >= RTL8814A_RXD_SIZE;
}

/*
 * Firmware reports (C2H): a byte of ID, a byte of sequence number, then the
 * payload. The handlers read fixed offsets of the payload, so each ID has a
 * least payload length; a report shorter than that is not handed to them.
 * Handlers that walk a variable part bound it themselves.
 */
#define RTL8814A_C2H_HDR_SIZE	2
#define RTL8814A_C2H_MAX_LEN	256

#define RTL8814A_C2H_ID_AP_REQ_TXRPT	0x04
#define RTL8814A_C2H_ID_RA_RPT		0x0c
#define RTL8814A_C2H_ID_SPC_STAT	0x0d
#define RTL8814A_C2H_ID_DBG_CODE	0xfe

enum rtl8814a_c2h_res {
	RTL8814A_C2H_OK = 0,
	RTL8814A_C2H_BAD_LEN,	/* no payload, or longer than any report */
	RTL8814A_C2H_SHORT,	/* shorter than the fields its ID carries */
};

struct rtl8814a_c2h {
	const u8 *payload;	/* plen bytes */
	u8 id;
	u8 seq;
	u8 plen;
};

static inline u8 rtl8814a_c2h_min_plen(u8 id)
{
	switch (id) {
	case RTL8814A_C2H_ID_AP_REQ_TXRPT:
		return 6;	/* MAC ID, TX ok, TX fail, initial rate */
	case RTL8814A_C2H_ID_RA_RPT:
		return 4;	/* rate, MAC ID, -, state */
	case RTL8814A_C2H_ID_SPC_STAT:
		return 5;	/* index, packets, retries */
	case RTL8814A_C2H_ID_DBG_CODE:
		return 12;	/* function, number, five 16-bit values */
	default:
		return 1;
	}
}

static inline enum rtl8814a_c2h_res
rtl8814a_c2h_parse(const u8 *data, u32 len, struct rtl8814a_c2h *c2h)
{
	if (len <= RTL8814A_C2H_HDR_SIZE || len > RTL8814A_C2H_MAX_LEN)
		return RTL8814A_C2H_BAD_LEN;

	c2h->id = data[0];
	c2h->seq = data[1];
	c2h->payload = data + RTL8814A_C2H_HDR_SIZE;
	c2h->plen = (u8)(len - RTL8814A_C2H_HDR_SIZE);

	if (c2h->plen < rtl8814a_c2h_min_plen(c2h->id))
		return RTL8814A_C2H_SHORT;
	return RTL8814A_C2H_OK;
}

/*
 * The next message of a firmware trace report (C2H ID 0xff, sub-ID 0). Each
 * message is a sub-ID, a length and a sequence byte followed by text that
 * ends at a NUL, after a newline or with the report; behind a newline, two
 * bytes further on, the next message starts. Copies the text into out (room
 * bytes, always NUL-terminated, cut if it does not fit) and advances *off,
 * which starts at 0. Returns 0 when there is no further message.
 */
static inline int rtl8814a_c2h_trace_next(const u8 *buf, unsigned int len,
	unsigned int *off, u8 *out, unsigned int room)
{
	const u8 *text;
	unsigned int left, n = 0;

	if (room == 0 || *off >= len || len - *off <= 3)
		return 0;

	text = buf + *off + 3;
	left = len - *off - 3;
	while (n < left && n < room - 1) {
		if (text[n] == '\0')
			break;
		out[n] = text[n];
		n++;
		if (out[n - 1] == '\n')
			break;
	}
	out[n] = '\0';

	/* another message only behind a newline that text follows */
	if (n != 0 && out[n - 1] == '\n' && left - n >= 2 && text[n] != '\0')
		*off += 3 + n + 2;
	else
		*off = len;
	return 1;
}

#endif /* __RTL8814A_RXPARSE_H__ */
