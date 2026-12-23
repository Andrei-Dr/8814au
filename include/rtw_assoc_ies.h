/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_ASSOC_IES_H__
#define __RTW_ASSOC_IES_H__

/*
 * The elements of a stored association frame.
 *
 * A station keeps a copy of the association request it built and of the
 * response it took (mlme_priv.assoc_req, assoc_rsp) and reports, with the
 * link, the elements of both: what follows the header and the fixed fields.
 * Either copy can be missing when the link is reported, and a length that
 * has the header and the fixed fields taken off without a look is then far
 * above anything stored.
 *
 * Like the receive parser's headers this one uses no driver or kernel API,
 * so that tools/assoc-ies-test can compile and exercise it in user space.
 */

/* a management frame's header: three addresses, no HT Control field */
#define RTW_STORED_HDR_LEN		24

/*
 * What a report steps over behind the header. The response's fixed fields
 * are its capability, status and association ID. The request's elements
 * have always been reported from the listen interval on, two bytes ahead of
 * the first element: user space reads those two bytes as an element without
 * a body.
 */
#define RTW_STORED_ASSOC_REQ_SKIP	2
#define RTW_STORED_ASSOC_RSP_SKIP	6

/*
 * The elements of the stored frame of len bytes, behind its header and skip
 * more bytes, and how many bytes they are (*ies_len). A frame that is not
 * there, or that is shorter than its header and those bytes, has none: NULL
 * and a length of 0, never a length with the header taken off below zero.
 */
static inline const u8 *rtw_stored_frame_ies(const u8 *frame, u32 len, u32 skip, u32 *ies_len)
{
	*ies_len = 0;
	if (!frame || len < RTW_STORED_HDR_LEN + skip)
		return NULL;

	*ies_len = len - RTW_STORED_HDR_LEN - skip;
	return frame + RTW_STORED_HDR_LEN + skip;
}

/*
 * Whether an association request is kept: the response to a request that was
 * not built is not taken (OnAssocRsp()). A kept request is one the link's
 * report has elements of, or the place for them.
 */
static inline int rtw_assoc_req_stored(const u8 *frame, u32 len)
{
	u32 ies_len;

	return rtw_stored_frame_ies(frame, len, RTW_STORED_ASSOC_REQ_SKIP, &ies_len) != NULL;
}

/*
 * Whether a management frame comes from the BSS a join is to: its transmitter
 * (the second address) and its BSSID (the third) are both the join's target,
 * the address the join's own requests went to.
 */
static inline int rtw_mgmt_from_bss(const u8 *frame, const u8 *bssid)
{
	int i;

	for (i = 0; i < 6; i++) {
		if (frame[10 + i] != bssid[i] || frame[16 + i] != bssid[i])
			return 0;
	}
	return 1;
}

#endif /* __RTW_ASSOC_IES_H__ */
