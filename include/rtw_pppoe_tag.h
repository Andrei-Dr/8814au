/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The length and the tags of a PPPoE frame (RFC 2516), as the client bridge
 * (core/rtw_br_ext.c) reads them from frames other hosts send. Everything
 * here works on bytes and lengths, with no kernel structure, so
 * tools/rx-parser-test builds this file in user space.
 */
#ifndef __RTW_PPPOE_TAG_H__
#define __RTW_PPPOE_TAG_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

#define RTW_PPPOE_HDR_LEN	6	/* version and type, code, session ID, length */
#define RTW_PPPOE_TAG_HDR_LEN	4	/* type, length */

/*
 * The payload length a PPPoE header states, when the n bytes that start
 * with that header hold the header and that much payload; else -1. The
 * stated length is the sender's: every walk, move and copy that goes by it
 * needs this answer first. A frame may be longer than header and payload
 * (padding), never shorter.
 */
static inline int rtw_pppoe_payload_len(const u8 *ph, u32 n)
{
	u32 len;

	if (n < RTW_PPPOE_HDR_LEN)
		return -1;
	len = ((u32)ph[4] << 8) | ph[5];
	if (len > n - RTW_PPPOE_HDR_LEN)
		return -1;
	return (int)len;
}

/*
 * The first tag of this type among len bytes of tags: its offset, or -1.
 * Only a tag that lies inside the len bytes with its header and the data
 * its length states is found, and the walk ends at one that does not.
 */
static inline int rtw_pppoe_tag_find(const u8 *tags, u32 len, u16 type)
{
	u32 off = 0, tag_len;

	while (len - off >= RTW_PPPOE_TAG_HDR_LEN) {
		tag_len = ((u32)tags[off + 2] << 8) | tags[off + 3];
		if (tag_len > len - off - RTW_PPPOE_TAG_HDR_LEN)
			break;
		if ((((u32)tags[off] << 8) | tags[off + 1]) == type)
			return (int)off;
		off += RTW_PPPOE_TAG_HDR_LEN + tag_len;
	}
	return -1;
}

#endif /* __RTW_PPPOE_TAG_H__ */
