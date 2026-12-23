// SPDX-License-Identifier: GPL-2.0
/*
 * The fixed part of a BSS Transition Management Request, as
 * include/rtw_wnm_btm.h reads it: case by case, then every length and
 * request mode against a model, each frame in a buffer of exactly its
 * length so that the sanitizer sees a read behind it.
 */
#include <stdio.h>
#include <stdlib.h>

#include "rtw_wnm_btm.h"

static int failed;

#define CHECK(c, ...) do { \
	if (!(c)) { \
		failed++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* a frame of exactly len bytes on the heap: a read behind it is reported */
static u8 *frame(const u8 *src, u32 len)
{
	u8 *p = malloc(len ? len : 1);

	if (!p)
		abort();
	if (len)
		memcpy(p, src, len);
	return p;
}

static int parse(const u8 *src, u32 len, struct rtw_wnm_btm_req *req)
{
	u8 *p = frame(src, len);
	int r;

	/* whatever was there before must not show through a refusal */
	memset(req, 0xa5, sizeof(*req));
	r = rtw_wnm_btm_req_parse(p, len, req);
	free(p);
	return r;
}

static int all_zero(const struct rtw_wnm_btm_req *req)
{
	return !req->dialog_token && !req->req_mode && !req->validity_interval && !req->term_included && !req->disassoc_timer &&
	       !req->term_duration && !req->term_tsf && !req->cand_off;
}

static void test_fixed(void)
{
	static const u8 f[] = { 10, 7, 0x42, 0x04, 0x34, 0x12, 0x99, 0x34, 13 };
	struct rtw_wnm_btm_req req;
	u32 n;

	for (n = 0; n < RTW_WNM_BTM_REQ_FIXED_LEN; n++)
		CHECK(parse(f, n, &req) == -1 && all_zero(&req), "%u bytes of a request are taken for one", n);
	CHECK(parse(f, 7, &req) == 0, "a request of its fixed part alone is refused");
	CHECK(req.req_mode == 0x04 && req.disassoc_timer == 0x1234 && req.validity_interval == 0x99,
	      "fixed fields: mode %#x timer %#x interval %#x", req.req_mode, req.disassoc_timer, req.validity_interval);
	CHECK(req.dialog_token == 0x42, "the dialog token of the request is read as %#x", req.dialog_token);
	CHECK(req.cand_off == 7 && !req.term_included && !req.term_tsf && !req.term_duration,
	      "a request without optional fields: candidates at %u, termination %u", req.cand_off, req.term_included);
	CHECK(parse(f, sizeof(f), &req) == 0 && req.cand_off == 7, "the candidate list does not start behind the fixed part");
}

static void test_term(void)
{
	/* mode: termination included; subelement 4, length 10, TSF, duration */
	static const u8 f[] = { 10, 7, 1, 0x08, 0, 0, 0,
				4, 10, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0xcd, 0xab,
				0x34, 13 };
	struct rtw_wnm_btm_req req;
	u32 n;

	for (n = 7; n < 19; n++)
		CHECK(parse(f, n, &req) == -1 && all_zero(&req), "a termination duration cut at %u bytes of frame is read", n);
	CHECK(parse(f, 19, &req) == 0 && req.cand_off == 19, "a termination duration at the end of the frame is refused");
	CHECK(req.term_included && req.term_tsf == 0x0807060504030201ull && req.term_duration == 0xabcd,
	      "termination: included %u tsf %#llx duration %#x", req.term_included, (unsigned long long)req.term_tsf, req.term_duration);
	/* the candidate list is right behind the 12 bytes, not 7 + 19 bytes in */
	CHECK(parse(f, sizeof(f), &req) == 0 && req.cand_off == 19, "candidates behind a termination duration are placed at %u", req.cand_off);
}

static void test_url(void)
{
	static const u8 f[] = { 10, 7, 1, 0x10, 0, 0, 0, 3, 'a', 'b', 'c', 0x34, 13 };
	static const u8 empty[] = { 10, 7, 1, 0x10, 0, 0, 0, 0, 0x34 };
	struct rtw_wnm_btm_req req;
	u32 n;

	CHECK(parse(f, 7, &req) == -1 && all_zero(&req), "a URL announced by a frame that ends before its length byte is read");
	for (n = 8; n < 11; n++)
		CHECK(parse(f, n, &req) == -1 && all_zero(&req), "a URL of 3 bytes in a frame of %u is taken whole", n);
	CHECK(parse(f, 11, &req) == 0 && req.cand_off == 11, "a URL that ends the frame is refused");
	CHECK(parse(f, sizeof(f), &req) == 0 && req.cand_off == 11, "candidates behind a URL are placed at %u", req.cand_off);
	CHECK(parse(empty, 8, &req) == 0 && req.cand_off == 8, "an empty URL is refused");
	CHECK(parse(empty, sizeof(empty), &req) == 0 && req.cand_off == 8, "candidates behind an empty URL are placed at %u", req.cand_off);
}

static void test_both(void)
{
	static const u8 f[] = { 10, 7, 1, 0x18, 0x02, 0x01, 5,
				4, 10, 0, 0, 0, 0, 0, 0, 0, 0x80, 0x10, 0x00,
				2, 'x', 'y',
				0x34, 13 };
	struct rtw_wnm_btm_req req;
	u32 n;

	for (n = 0; n < 22; n++)
		CHECK(parse(f, n, &req) == -1 && all_zero(&req), "a request with both optional fields, cut at %u, is taken", n);
	CHECK(parse(f, 22, &req) == 0 && req.cand_off == 22 && req.term_included && req.term_tsf == 0x8000000000000000ull &&
	      req.term_duration == 0x10 && req.req_mode == 0x18 && req.disassoc_timer == 0x0102 && req.validity_interval == 5,
	      "both optional fields: candidates at %u", req.cand_off);
	CHECK(parse(f, sizeof(f), &req) == 0 && req.cand_off == 22, "candidates behind both are placed at %u", req.cand_off);
}

/* the layout once more, written the plain way */
static int model(const u8 *b, u32 len, u32 *off)
{
	u32 o = 7;

	if (len < 7)
		return -1;
	if (b[3] & 0x08) {
		if (len < o + 12)
			return -1;
		o += 12;
	}
	if (b[3] & 0x10) {
		if (len < o + 1)
			return -1;
		if (len < o + 1 + b[o])
			return -1;
		o += 1 + b[o];
	}
	*off = o;
	return 0;
}

static void test_sweep(void)
{
	static const u8 modes[] = { 0x00, 0x08, 0x10, 0x18, 0xe7, 0xef, 0xf7, 0xff };
	static const u8 urls[] = { 0, 1, 2, 7, 20, 21, 22, 40, 41, 0x7f, 0x80, 0xff };
	struct rtw_wnm_btm_req req;
	u8 b[64];
	u32 len, m, u, i, off;
	int want, got;

	for (m = 0; m < ARRAY_SIZE(modes); m++) {
		for (u = 0; u < ARRAY_SIZE(urls); u++) {
			for (len = 0; len <= sizeof(b); len++) {
				for (i = 0; i < sizeof(b); i++)
					b[i] = urls[u];	/* wherever the length byte lands */
				b[3] = modes[m];
				off = 0;
				want = model(b, len, &off);
				got = parse(b, len, &req);
				CHECK(got == want, "mode %#x url %u len %u: %d, the layout says %d", modes[m], urls[u], len, got, want);
				if (got == 0)
					CHECK(req.cand_off == off && req.cand_off <= len && req.req_mode == modes[m] &&
					      req.term_included == !!(modes[m] & 0x08),
					      "mode %#x url %u len %u: candidates at %u, the layout says %u", modes[m], urls[u], len, req.cand_off, off);
				else
					CHECK(all_zero(&req), "mode %#x url %u len %u: a refused request left fields behind", modes[m], urls[u], len);
			}
		}
	}
}

int main(void)
{
	test_fixed();
	test_term();
	test_url();
	test_both();
	test_sweep();
	if (failed) {
		printf("%d checks failed\n", failed);
		return 1;
	}
	printf("wnm-btm-test: ok\n");
	return 0;
}
