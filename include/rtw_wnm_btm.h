/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The fixed part of a BSS Transition Management Request (IEEE 802.11-2016,
 * 9.6.14.9), read with the length of the frame in hand.
 *
 * The body of the action frame, from its category byte:
 *
 *   0  category        1  action          2  dialog token
 *   3  request mode    4  disassociation timer (2, little endian)
 *   6  validity interval
 *   then, if the request mode says so, a BSS Termination Duration (12 bytes:
 *   subelement id, length, TSF (8), duration (2)),
 *   then, if the request mode says so, a Session Information URL (a length
 *   byte and that many bytes),
 *   then the candidate list: neighbor report elements, to the end.
 *
 * The frame comes from whoever claims to be the AP, so every field is read
 * only once the frame is known to hold it. A frame shorter than the fields
 * its request mode announces is refused whole: its candidate list cannot be
 * placed, and nothing of it is used.
 *
 * Like the RX parser headers this one uses no driver or kernel API, so that
 * tools/wnm-btm-test compiles and runs what the module is built from.
 */
#ifndef __RTW_WNM_BTM_H__
#define __RTW_WNM_BTM_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

/* category, action, dialog token, request mode, disassociation timer (2), validity interval */
#define RTW_WNM_BTM_REQ_FIXED_LEN	7
/* subelement id, length, BSS termination TSF (8), duration (2) */
#define RTW_WNM_BTM_TERM_DUR_LEN	12

/* request mode bits that say what follows the fixed part */
#define RTW_WNM_BTM_MODE_TERM_INCLUDED	0x08
#define RTW_WNM_BTM_MODE_ESS_DISASSOC	0x10

/*
 * A neighbor report element up to its optional subelements: id, length,
 * BSSID (6), BSSID information (4), operating class, channel, PHY type.
 * struct nb_rpt_hdr holds these at the same offsets and is one byte longer
 * (padding), so an element is copied and compared by this length, never by
 * the size of the structure: the 16th byte is the first byte behind an
 * element without subelements, and behind the frame when it is the last.
 */
#define RTW_NB_RPT_FIXED_LEN		15

struct rtw_wnm_btm_req {
	u8 dialog_token;	/* the request's; its response carries it back */
	u8 req_mode;
	u8 validity_interval;
	u8 term_included;	/* term_tsf and term_duration are the frame's */
	u16 disassoc_timer;
	u16 term_duration;
	u64 term_tsf;
	u32 cand_off;		/* where the candidate list starts; the frame's length when it has none */
};

static inline void rtw_wnm_btm_req_clear(struct rtw_wnm_btm_req *req)
{
	req->dialog_token = 0;
	req->req_mode = 0;
	req->validity_interval = 0;
	req->term_included = 0;
	req->disassoc_timer = 0;
	req->term_duration = 0;
	req->term_tsf = 0;
	req->cand_off = 0;
}

/*
 * rtw_wnm_btm_req_parse - read the fixed part of a BTM request
 * @body: the action frame's body, from its category byte
 * @len: the bytes @body holds
 * @req: gets the fields
 *
 * Returns 0 and fills @req, with @req->cand_off <= @len, or -1 when the
 * frame is shorter than the fields its request mode announces (@req is all
 * zero then).
 */
static inline int rtw_wnm_btm_req_parse(const u8 *body, u32 len, struct rtw_wnm_btm_req *req)
{
	u32 off = RTW_WNM_BTM_REQ_FIXED_LEN;
	unsigned int i;

	rtw_wnm_btm_req_clear(req);
	if (len < RTW_WNM_BTM_REQ_FIXED_LEN)
		return -1;

	if (body[3] & RTW_WNM_BTM_MODE_TERM_INCLUDED) {
		if (len - off < RTW_WNM_BTM_TERM_DUR_LEN)
			return -1;
		for (i = 0; i < 8; i++)
			req->term_tsf |= (u64)body[off + 2 + i] << (8 * i);
		req->term_duration = (u16)(body[off + 10] | (body[off + 11] << 8));
		req->term_included = 1;
		off += RTW_WNM_BTM_TERM_DUR_LEN;
	}

	if (body[3] & RTW_WNM_BTM_MODE_ESS_DISASSOC) {
		/* the length byte, then the URL it counts */
		if (len - off < 1 || len - off - 1 < body[off]) {
			rtw_wnm_btm_req_clear(req);
			return -1;
		}
		off += 1 + (u32)body[off];
	}

	req->dialog_token = body[2];
	req->req_mode = body[3];
	req->disassoc_timer = (u16)(body[4] | (body[5] << 8));
	req->validity_interval = body[6];
	req->cand_off = off;
	return 0;
}

#endif /* __RTW_WNM_BTM_H__ */
