// SPDX-License-Identifier: GPL-2.0
/*
 * The PPPoE length and tag walk of the client bridge
 * (include/rtw_pppoe_tag.h). The header's length and every tag's length are
 * the sender's: a payload the frame does not hold is refused, a tag is found
 * only when it lies inside the tags with all its data, and no byte behind
 * the buffer is read. Every buffer is a heap block of its exact size, so
 * ASan ends the run on such a read.
 */
#include "t.h"
#include "rtw_pppoe_tag.h"

/* rtw_pppoe_payload_len() on a header that states len, in a block of exactly n bytes */
static int payload(u32 len, u32 n)
{
	u8 hdr[64] = { 0x11, 0x09, 0, 0 };
	u8 *b;
	int r;

	hdr[4] = (u8)(len >> 8);
	hdr[5] = (u8)len;
	b = t_exact(hdr, n);
	r = rtw_pppoe_payload_len(b, n);
	t_exact_free(b, n);
	return r;
}

/* rtw_pppoe_tag_find() on a block of exactly len bytes */
static int find(const u8 *tags, u32 len, u16 type)
{
	u8 *b = t_exact(tags, len);
	int r = rtw_pppoe_tag_find(b, len, type);

	t_exact_free(b, len);
	return r;
}

void test_pppoe(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x13198a2e03707344ULL };
	/* service name (empty), host-uniq (4 bytes), relay session ID (8 bytes) */
	static const u8 tags[] = {
		0x01, 0x01, 0x00, 0x00,
		0x01, 0x03, 0x00, 0x04, 1, 2, 3, 4,
		0x01, 0x10, 0x00, 0x08, 0x81, 0x86, 1, 2, 3, 4, 5, 6,
	};
	static const u8 twice[] = {
		0x01, 0x10, 0x00, 0x01, 7,
		0x01, 0x10, 0x00, 0x00,
	};
	unsigned long k;
	u32 i;

	/* the header alone, a payload that fills the frame, one with padding behind it */
	CHECK(payload(0, 6) == 0, "a header and no payload");
	CHECK(payload(24, 30) == 24, "a payload that ends with the frame");
	CHECK(payload(24, 46) == 24, "padding behind the payload");
	/* a frame that is shorter than its header says, or than a header */
	CHECK(payload(25, 30) == -1, "a payload one byte longer than the frame");
	CHECK(payload(0xffff, 46) == -1, "the longest payload a header can state");
	CHECK(payload(1, 6) == -1, "a payload behind a frame that ends with the header");
	for (i = 0; i < 6; i++)
		CHECK(payload(0, i) == -1, "%u bytes are no header", i);

	/* each tag where it stands; one that is not there */
	CHECK(find(tags, sizeof(tags), 0x0101) == 0, "the first tag");
	CHECK(find(tags, sizeof(tags), 0x0103) == 4, "a tag behind an empty one");
	CHECK(find(tags, sizeof(tags), 0x0110) == 12, "the last tag");
	CHECK(find(tags, sizeof(tags), 0x0102) == -1, "a type that is not there");
	CHECK(find(tags, 0, 0x0101) == -1, "no tags");
	CHECK(find(twice, sizeof(twice), 0x0110) == 0, "the first of two");
	CHECK(find(twice + 5, 4, 0x0110) == 0, "a tag with no data that ends the tags");

	/*
	 * the tags cut at every length: a tag is found only while all of it
	 * is left, and the ones in front of the cut are found as before
	 */
	for (i = 0; i < sizeof(tags); i++) {
		CHECK(find(tags, i, 0x0101) == (i >= 4 ? 0 : -1), "cut at %u: the first tag", i);
		CHECK(find(tags, i, 0x0103) == (i >= 12 ? 4 : -1), "cut at %u: the second tag", i);
		CHECK(find(tags, i, 0x0110) == -1, "cut at %u: the last tag is not whole", i);
		CHECK(find(tags, i, 0x0102) == -1, "cut at %u: a type that is not there", i);
	}

	/* random bytes: whatever is found lies inside the buffer with its data */
	for (k = 0; k < iters; k++) {
		u8 buf[48];
		u32 len = t_below(&r, sizeof(buf) + 1);
		u16 type = (u16)(t_below(&r, 4) << 8 | t_below(&r, 4));
		int off;

		for (i = 0; i < len; i++)
			buf[i] = (u8)(t_below(&r, 3) ? t_below(&r, 4) : t_rand(&r));
		off = find(buf, len, type);
		if (off < 0)
			continue;
		CHECK((u32)off + 4 <= len && (u32)off + 4 + ((u32)buf[off + 2] << 8 | buf[off + 3]) <= len,
		      "random: the tag at %d passes the end at %u", off, len);
		CHECK(((u32)buf[off] << 8 | buf[off + 1]) == type, "random: the tag at %d has another type", off);
	}
}
