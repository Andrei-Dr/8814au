// SPDX-License-Identifier: GPL-2.0
/*
 * Firmware report (C2H) parsing from include/rtl8814a_rxparse.h: the header
 * with its per-ID minimum payload, and the walk over a firmware trace report.
 *
 * Reports sit in heap buffers of their exact length. An accepted report is
 * read at the offsets its handler in the driver reads (fixed_reads), so a
 * minimum that is too small is a sanitizer report. The trace walk writes into
 * an output buffer of its exact size and is checked against a byte-wise
 * replay of the message format.
 */
#include "t.h"
#include "rtl8814a_rxparse.h"

/* the highest payload offset each handler reads without looking at the length, plus one */
static unsigned int fixed_reads(unsigned int id)
{
	switch (id) {
	case 0x04: return 6;	/* C2HTxRPTHandler_8814: MAC ID, TX ok, TX fail, initial rate */
	case 0x0c: return 4;	/* phydm_c2h_ra_report_handler: rate, MAC ID, state */
	case 0x0d: return 5;	/* C2HSPC_STAT_8814: retry count at 3..4 */
	case 0xfe: return 12;	/* phydm_fw_trace_handler_code */
	default: return 1;	/* ID-specific first byte at most */
	}
}

static void test_c2h_parse(struct t_rng *r)
{
	unsigned int id, len, i;
	u8 raw[320];

	for (id = 0; id < 256; id++) {
		for (len = 0; len <= 300; len++) {
			struct rtl8814a_c2h c;
			enum rtl8814a_c2h_res res, want;
			u8 *b;

			for (i = 0; i < len; i++)
				raw[i] = (u8)t_rand(r);
			raw[0] = (u8)id;
			b = t_exact(raw, len);
			memset(&c, 0x5a, sizeof(c));
			res = rtl8814a_c2h_parse(b, len, &c);
			want = (len < 3 || len > 256) ? RTL8814A_C2H_BAD_LEN
				: (len - 2 < fixed_reads(id)) ? RTL8814A_C2H_SHORT : RTL8814A_C2H_OK;
			CHECK(res == want, "C2H id 0x%02x len %u: result %d, want %d", id, len, res, want);
			if (res == RTL8814A_C2H_OK) {
				CHECK(c.id == id && c.seq == raw[1], "C2H id/seq");
				CHECK(c.payload == b + 2 && c.plen == len - 2, "C2H payload span");
				t_touch(c.payload, c.plen);
				t_touch(c.payload, fixed_reads(id));
			}
			t_exact_free(b, len);
		}
	}
}

/* what the messages of a trace report are, read one byte at a time */
struct msg {
	unsigned int n;
	u8 text[260];
};

static unsigned int want_trace(const u8 *buf, unsigned int len, unsigned int room, struct msg *m, unsigned int max)
{
	unsigned int off = 0, count = 0;

	if (room == 0)
		return 0;	/* nowhere to put a terminator */
	while (off < len && len - off > 3 && count < max) {
		unsigned int at = off + 3, n = 0;
		int newline = 0;

		while (at < len && n + 1 < room && buf[at] != 0) {
			m[count].text[n++] = buf[at];
			if (buf[at++] == '\n') {
				newline = 1;
				break;
			}
		}
		m[count].n = n;
		count++;
		/* next message: two bytes behind the newline, if text is there */
		if (!newline || at >= len || len - at < 2 || buf[at] == 0)
			break;
		off = at + 2;
	}
	return count;
}

static void trace_one(const u8 *raw, unsigned int len, unsigned int room)
{
	static struct msg want[90];
	u8 *b = t_exact(raw, len);
	u8 *out = malloc(room ? room : 1);
	unsigned int off = 0, got = 0, nwant;

	if (!out)
		abort();
	nwant = want_trace(raw, len, room, want, ARRAY_SIZE(want));
	while (rtl8814a_c2h_trace_next(b, len, &off, out, room)) {
		size_t n = strlen((char *)out);

		CHECK(got < nwant, "trace: message %u, want %u in all (len %u room %u)", got + 1, nwant, len, room);
		if (got >= nwant)
			break;
		CHECK(n < room, "trace: text not terminated inside the buffer");
		CHECK(n == want[got].n && !memcmp(out, want[got].text, n),
			"trace: message %u text (len %u room %u)", got, len, room);
		CHECK(off <= len, "trace: offset %u past the report (%u)", off, len);
		got++;
		CHECK(got <= len, "trace: no termination");
		if (got > len)
			break;
	}
	CHECK(got == nwant, "trace: %u messages, want %u (len %u room %u)", got, nwant, len, room);
	free(out);
	t_exact_free(b, len);
}

static void test_c2h_trace(struct t_rng *r, unsigned long iters)
{
	static const char *fixed[] = {
		"", "a", "abc", "abcd", "xyzhello", "xyzhello\n", "xyzone\n..XYZtwo\n..XYZthree",
		"xyz\n", "xyz\n\n\n\n\n\n", "xyzone\n.", "xyzone\n..", "xyzone\n..X", "xyzone\n..XYZ", "xyzone\n..XYZt",
	};
	u8 raw[260];
	unsigned long i;
	unsigned int len, room, k;

	for (i = 0; i < ARRAY_SIZE(fixed); i++) {
		len = (unsigned int)strlen(fixed[i]);
		for (room = 0; room <= 12; room++) {
			trace_one((const u8 *)fixed[i], len, room);
			/* the same text with its terminating NUL inside the report */
			trace_one((const u8 *)fixed[i], len + 1, room);
		}
		trace_one((const u8 *)fixed[i], len, 128);
	}

	for (i = 0; i < iters; i++) {
		static const u8 alphabet[] = { 'a', 'b', '\n', '\n', 0, 0xff, ' ', '%' };

		len = t_below(r, 20) ? t_below(r, 14) : t_below(r, 255);
		for (k = 0; k < len; k++)
			raw[k] = t_below(r, 3) ? alphabet[t_below(r, ARRAY_SIZE(alphabet))] : (u8)t_rand(r);
		room = t_below(r, 4) ? 128 : t_below(r, 20);
		trace_one(raw, len, room);
	}
}

void test_c2h(unsigned long fuzz_iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x13198a2e03707344ULL };

	test_c2h_parse(&r);
	test_c2h_trace(&r, fuzz_iters);
}
