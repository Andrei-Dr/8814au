// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of include/rtw_phydm_hold.h: what a write to the module
 * parameter rtw_phydm_hold is taken to mean, and what a read of it prints.
 *
 * A write is `none`, or items joined by commas: NAME=VALUE holds a subsystem
 * of phydm at a value, NAME=auto releases it. A write is taken whole or not
 * at all, it changes only the subsystems it names, and a value is refused
 * when the register field cannot hold it. Every write here is also put to a
 * second reading of the grammar that shares nothing with the header, and the
 * whole corpus of corpus.h is put to the grammar define
 * RTW_PHYDM_HOLD_PATTERN compiled as a POSIX extended regex: that define is
 * what api/params.json carries and what the SDK checks a value against
 * before it writes, so a define that drifts from the parser fails here.
 */
#include <regex.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;

#include "rtw_phydm_hold.h"
#include "corpus.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define CHECK_S(cond, s) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s [%s]\n", __FILE__, __LINE__, #cond, s); \
		} \
	} while (0)

enum { EDCCA, IGI, CCKPD, CFO, DTP, RA, NUM };

/* The grammar as the test reads it, with nothing shared with the header. */
static const char *const m_name[NUM] = { "edcca", "igi", "cckpd", "cfo", "dtp", "ra" };
static const unsigned int m_max[NUM] = { 0xff, 0x7f, 0xff, 0x3f, 0, 0 };

static int m_hexval(const char *p, unsigned int *v)
{
	static const char digits[] = "0123456789abcdef0123456789ABCDEF";
	const char *a = p[0] ? strchr(digits, p[0]) : NULL;
	const char *b = p[1] ? strchr(digits, p[1]) : NULL;

	if (!a || !b)
		return 0;
	*v = (unsigned int)((a - digits) % 16) * 16 + (unsigned int)((b - digits) % 16);
	return 1;
}

static int model(const char *s, size_t len, const struct rtw_phydm_hold_set *cur,
		 struct rtw_phydm_hold_set *out, u8 *named)
{
	struct rtw_phydm_hold_set set = *cur;
	char buf[RTW_PHYDM_HOLD_MAX_LEN + 1];
	char *item, *next;
	u8 seen = 0;

	if (len == 0 || len > RTW_PHYDM_HOLD_MAX_LEN || memchr(s, '\0', len))
		return -1;
	memcpy(buf, s, len);
	buf[len] = '\0';

	if (!strcmp(buf, "none")) {
		memset(out, 0, sizeof(*out));
		*named = 0x3f;
		return 0;
	}

	for (item = buf; item; item = next) {
		char *eq, *val;
		unsigned int v0 = 0, v1 = 0;
		int id;

		next = strchr(item, ',');
		if (next)
			*next++ = '\0';
		eq = strchr(item, '=');
		if (!eq)
			return -1;
		*eq = '\0';
		val = eq + 1;
		for (id = 0; id < NUM; id++) {
			if (!strcmp(item, m_name[id]))
				break;
		}
		if (id == NUM || (seen & (1 << id)))
			return -1;
		seen |= (u8)(1 << id);

		if (!strcmp(val, "auto")) {
			set.held &= (u8)~(1 << id);
		} else if (id == DTP || id == RA) {
			if (strcmp(val, "hold"))
				return -1;
			set.held |= (u8)(1 << id);
		} else if (id == EDCCA) {
			if (strlen(val) != 5 || val[2] != ':' || !m_hexval(val, &v0) || !m_hexval(val + 3, &v1))
				return -1;
			set.held |= (u8)(1 << id);
		} else {
			if (strlen(val) != 2 || !m_hexval(val, &v0) || v0 > m_max[id])
				return -1;
			set.held |= (u8)(1 << id);
		}
		set.val[id][0] = (u8)v0;
		set.val[id][1] = (u8)v1;
	}
	*out = set;
	*named = seen;
	return 0;
}

static int same(const struct rtw_phydm_hold_set *a, const struct rtw_phydm_hold_set *b)
{
	return a->held == b->held && !memcmp(a->val, b->val, sizeof(a->val));
}

/* One write through the header and through the model: they must agree, and a
 * refused write must leave what it was handed as it was. The header's answer. */
static int write_n(const char *s, size_t len, struct rtw_phydm_hold_set *state, u8 *named)
{
	const struct rtw_phydm_hold_set before = *state;
	struct rtw_phydm_hold_set out, m_out;
	u8 nm = 0xa5, m_nm = 0xa5;
	int ret, m_ret;

	memset(&out, 0x5a, sizeof(out));
	m_out = out;
	ret = rtw_phydm_hold_parse(s, len, state, &out, &nm);
	m_ret = model(s, len, &before, &m_out, &m_nm);

	CHECK_S(ret == 0 || ret == -1, s);
	CHECK_S(ret == m_ret, s);
	CHECK_S(same(state, &before), s);	/* the holds in force are an input only */
	if (ret == 0) {
		CHECK_S(m_ret != 0 || same(&out, &m_out), s);
		CHECK_S(m_ret != 0 || nm == m_nm, s);
		*state = out;
		if (named)
			*named = nm;
	} else {
		struct rtw_phydm_hold_set untouched;

		memset(&untouched, 0x5a, sizeof(untouched));
		CHECK_S(!memcmp(&out, &untouched, sizeof(out)), s);
		CHECK_S(nm == 0xa5, s);
	}
	return ret;
}

static int write_s(const char *s, struct rtw_phydm_hold_set *state, u8 *named)
{
	return write_n(s, strlen(s), state, named);
}

static int held(const struct rtw_phydm_hold_set *st, int id, int v0, int v1)
{
	return (st->held & (1 << id)) && st->val[id][0] == v0 && st->val[id][1] == v1;
}

static void test_refused(void)
{
	struct rtw_phydm_hold_set none, st, prev;
	size_t i;

	memset(&none, 0, sizeof(none));
	prev = none;
	prev.held = (1 << EDCCA) | (1 << IGI) | (1 << RA);
	prev.val[EDCCA][0] = 0x7f;
	prev.val[EDCCA][1] = 0x7e;
	prev.val[IGI][0] = 0x30;

	for (i = 0; i < sizeof(grammar_cases) / sizeof(grammar_cases[0]); i++) {
		const char *s = grammar_cases[i].s;

		if (grammar_cases[i].parser_ok)
			continue;
		/* with nothing held, and with holds a refused write must leave alone */
		st = none;
		CHECK_S(write_s(s, &st, NULL) == -1, s);
		CHECK_S(same(&st, &none), s);
		st = prev;
		CHECK_S(write_s(s, &st, NULL) == -1, s);
		CHECK_S(same(&st, &prev), s);
	}

	/* a NUL inside the write is a byte outside the grammar like any other */
	st = prev;
	CHECK(write_n("igi=30\0", 7, &st, NULL) == -1);
	CHECK(write_n("\0", 1, &st, NULL) == -1);
	CHECK(write_n("none\0", 5, &st, NULL) == -1);
	CHECK(write_n("ig\0=30", 6, &st, NULL) == -1);
	CHECK(same(&st, &prev));
}

/* What the grammar define takes and the parser refuses: the syntax of a
 * regular expression says nothing about a name used twice or about the
 * length cap. These are expected, and nothing else may be. */
static const char *const pattern_only[] = {
	"igi=30,igi=31",
	"igi=30,igi=auto",
	"igi=auto,igi=auto",
	"edcca=00:ff,edcca=01:02",
	"dtp=hold,dtp=auto",
	"ra=auto,ra=hold",
	HOLD_LONG_132,
	HOLD_LONG_139,
};

static int in_pattern_only(const char *s)
{
	size_t i;

	for (i = 0; i < sizeof(pattern_only) / sizeof(pattern_only[0]); i++) {
		if (!strcmp(pattern_only[i], s))
			return 1;
	}
	return 0;
}

/* The grammar define and the parser read one language: every write the
 * parser takes matches the pattern, and every write the pattern rejects the
 * parser refuses too. The writes the pattern takes and the parser refuses
 * are exactly the named list above. */
static void test_grammar(void)
{
	regex_t preg;
	size_t i;
	int rc = regcomp(&preg, RTW_PHYDM_HOLD_PATTERN, REG_EXTENDED | REG_NOSUB);

	if (rc != 0) {
		char err[256];

		regerror(rc, &preg, err, sizeof(err));
		t_checks++;
		t_failures++;
		fprintf(stderr, "FAIL: RTW_PHYDM_HOLD_PATTERN is no POSIX ERE: %s\n", err);
		return;
	}

	for (i = 0; i < sizeof(grammar_cases) / sizeof(grammar_cases[0]); i++) {
		const struct grammar_case *c = &grammar_cases[i];
		struct rtw_phydm_hold_set st;
		int pat;

		/* the pattern never cuts a write the parser takes */
		CHECK_S(!c->parser_ok || c->pattern_ok, c->s);
		memset(&st, 0, sizeof(st));
		CHECK_S((write_s(c->s, &st, NULL) == 0) == (c->parser_ok != 0), c->s);
		pat = regexec(&preg, c->s, 0, NULL, 0) == 0;
		CHECK_S(pat == c->pattern_ok, c->s);
		if (pat && !c->parser_ok)
			CHECK_S(in_pattern_only(c->s), c->s);
	}
	/* and the named list is exactly that: taken by the pattern, refused by
	 * the parser, and a row of the corpus */
	for (i = 0; i < sizeof(pattern_only) / sizeof(pattern_only[0]); i++) {
		const char *s = pattern_only[i];
		struct rtw_phydm_hold_set st;
		size_t k;
		int found = 0;

		memset(&st, 0, sizeof(st));
		CHECK_S(write_s(s, &st, NULL) == -1, s);
		CHECK_S(regexec(&preg, s, 0, NULL, 0) == 0, s);
		for (k = 0; k < sizeof(grammar_cases) / sizeof(grammar_cases[0]); k++) {
			if (!strcmp(grammar_cases[k].s, s))
				found = grammar_cases[k].parser_ok == 0 && grammar_cases[k].pattern_ok;
		}
		CHECK_S(found, s);
	}
	regfree(&preg);
}

/* A write of more than 128 bytes is refused whatever it holds, and so is every
 * one of 128 or fewer that is not in the grammar. */
static void test_long(void)
{
	struct rtw_phydm_hold_set st, none;
	char buf[400];
	size_t n;

	memset(&none, 0, sizeof(none));
	for (n = 100; n < sizeof(buf); n++) {
		memset(buf, 'a', n);
		memcpy(buf, "igi=30,", 7);
		st = none;
		CHECK(rtw_phydm_hold_parse(buf, n, &st, &st, &(u8){ 0 }) == -1);
		CHECK(same(&st, &none));
	}
	/* a long run of a valid item, repeated: over the limit, and under it a duplicate */
	for (n = 0; n + 7 <= sizeof(buf); n += 7)
		memcpy(buf + n, "igi=30,", 7);
	st = none;
	CHECK(rtw_phydm_hold_parse(buf, 132, &st, &st, &(u8){ 0 }) == -1);
	CHECK(rtw_phydm_hold_parse(buf, 129, &st, &st, &(u8){ 0 }) == -1);
	CHECK(rtw_phydm_hold_parse(buf, 128, &st, &st, &(u8){ 0 }) == -1);
	CHECK(rtw_phydm_hold_parse(buf, 13, &st, &st, &(u8){ 0 }) == -1);
	CHECK(same(&st, &none));
	CHECK(RTW_PHYDM_HOLD_MAX_LEN == 128);
}

static void test_allowed(void)
{
	struct rtw_phydm_hold_set st;
	u8 named;

	memset(&st, 0, sizeof(st));
	named = 0;
	CHECK(write_s("none", &st, &named) == 0);
	CHECK(st.held == 0 && named == 0x3f);

	CHECK(write_s("edcca=7f:7f", &st, &named) == 0);
	CHECK(st.held == (1 << EDCCA) && held(&st, EDCCA, 0x7f, 0x7f) && named == (1 << EDCCA));

	/* the first byte is L2H and the second H2L */
	CHECK(write_s("edcca=12:ab", &st, &named) == 0);
	CHECK(held(&st, EDCCA, 0x12, 0xab));
	CHECK(st.val[RTW_PHYDM_HOLD_EDCCA][0] == 0x12 && st.val[RTW_PHYDM_HOLD_EDCCA][1] == 0xab);

	memset(&st, 0, sizeof(st));
	CHECK(write_s("edcca=7f:7f,igi=30", &st, &named) == 0);
	CHECK(st.held == ((1 << EDCCA) | (1 << IGI)) && named == ((1 << EDCCA) | (1 << IGI)));
	CHECK(held(&st, EDCCA, 0x7f, 0x7f) && held(&st, IGI, 0x30, 0));

	/* the order of the items is free */
	memset(&st, 0, sizeof(st));
	CHECK(write_s("igi=30,edcca=7f:7f", &st, &named) == 0);
	CHECK(held(&st, EDCCA, 0x7f, 0x7f) && held(&st, IGI, 0x30, 0));

	CHECK(write_s("igi=auto", &st, &named) == 0);
	CHECK(st.held == (1 << EDCCA) && named == (1 << IGI));
	CHECK(held(&st, EDCCA, 0x7f, 0x7f) && st.val[IGI][0] == 0);

	CHECK(write_s("ra=hold", &st, &named) == 0);
	CHECK(st.held == ((1 << EDCCA) | (1 << RA)) && named == (1 << RA));

	/* releasing what is not held is a write like any other */
	CHECK(write_s("cfo=auto", &st, &named) == 0);
	CHECK(st.held == ((1 << EDCCA) | (1 << RA)) && named == (1 << CFO));

	/* hex digits in either case; what is held is the number */
	CHECK(write_s("igi=3F,edcca=7F:Ab,cckpd=CD", &st, &named) == 0);
	CHECK(held(&st, IGI, 0x3f, 0) && held(&st, EDCCA, 0x7f, 0xab) && held(&st, CCKPD, 0xcd, 0));

	/* every subsystem in one write, and a release beside holds */
	memset(&st, 0, sizeof(st));
	CHECK(write_s("edcca=00:ff,igi=7f,cckpd=ff,cfo=3f,dtp=hold,ra=hold", &st, &named) == 0);
	CHECK(st.held == 0x3f && named == 0x3f);
	CHECK(held(&st, EDCCA, 0x00, 0xff) && held(&st, IGI, 0x7f, 0) && held(&st, CCKPD, 0xff, 0));
	CHECK(held(&st, CFO, 0x3f, 0) && held(&st, DTP, 0, 0) && held(&st, RA, 0, 0));
	CHECK(write_s("ra=auto,igi=20,dtp=auto", &st, &named) == 0);
	CHECK(st.held == ((1 << EDCCA) | (1 << IGI) | (1 << CCKPD) | (1 << CFO)));
	CHECK(named == ((1 << RA) | (1 << IGI) | (1 << DTP)));
	CHECK(held(&st, IGI, 0x20, 0) && held(&st, CFO, 0x3f, 0));
	CHECK(write_s("none", &st, &named) == 0);
	CHECK(st.held == 0 && named == 0x3f && st.val[CFO][0] == 0 && st.val[EDCCA][1] == 0);
}

/* A write names only what it changes, and the others stay held. */
static void test_merge(void)
{
	struct rtw_phydm_hold_set st;
	u8 named;

	memset(&st, 0, sizeof(st));
	CHECK(write_s("edcca=7f:7f", &st, &named) == 0);
	CHECK(write_s("igi=30", &st, &named) == 0);
	CHECK(st.held == ((1 << EDCCA) | (1 << IGI)) && named == (1 << IGI));
	CHECK(held(&st, EDCCA, 0x7f, 0x7f) && held(&st, IGI, 0x30, 0));

	CHECK(write_s("edcca=auto", &st, &named) == 0);
	CHECK(st.held == (1 << IGI) && named == (1 << EDCCA));
	CHECK(held(&st, IGI, 0x30, 0));

	/* a refused write between them changes nothing */
	CHECK(write_s("igi=31,cfo=40", &st, &named) == -1);
	CHECK(st.held == (1 << IGI) && held(&st, IGI, 0x30, 0));
	CHECK(write_s("cfo=20,igi=31,", &st, &named) == -1);
	CHECK(st.held == (1 << IGI) && held(&st, IGI, 0x30, 0));

	/* a hold written again takes the new value */
	CHECK(write_s("igi=31", &st, &named) == 0);
	CHECK(st.held == (1 << IGI) && held(&st, IGI, 0x31, 0) && named == (1 << IGI));

	CHECK(write_s("none", &st, &named) == 0);
	CHECK(st.held == 0 && named == 0x3f);
}

/* Each value up to the width of its register field and none above it. */
static void test_ranges(void)
{
	static const int width[NUM] = { 0xff, 0x7f, 0xff, 0x3f, -1, -1 };
	struct rtw_phydm_hold_set st;
	char buf[32];
	int id, v, w;

	for (id = IGI; id <= CFO; id++) {
		CHECK(rtw_phydm_hold_max(id) == width[id]);
		for (v = 0; v < 256; v++) {
			memset(&st, 0, sizeof(st));
			snprintf(buf, sizeof(buf), "%s=%02x", m_name[id], v);
			if (v <= width[id]) {
				CHECK_S(write_s(buf, &st, NULL) == 0, buf);
				CHECK_S(st.held == (1 << id) && st.val[id][0] == v && st.val[id][1] == 0, buf);
			} else {
				CHECK_S(write_s(buf, &st, NULL) == -1, buf);
				CHECK_S(st.held == 0, buf);
			}
		}
	}
	for (v = 0; v < 256; v++) {
		for (w = 0; w < 256; w++) {
			memset(&st, 0, sizeof(st));
			snprintf(buf, sizeof(buf), "edcca=%02x:%02X", v, w);
			CHECK_S(write_s(buf, &st, NULL) == 0, buf);
			CHECK_S(held(&st, EDCCA, v, w), buf);
		}
	}
	/* the two without a value take no byte at all */
	for (id = DTP; id <= RA; id++) {
		for (v = 0; v < 256; v++) {
			memset(&st, 0, sizeof(st));
			snprintf(buf, sizeof(buf), "%s=%02x", m_name[id], v);
			CHECK_S(write_s(buf, &st, NULL) == -1, buf);
		}
		memset(&st, 0, sizeof(st));
		snprintf(buf, sizeof(buf), "%s=hold", m_name[id]);
		CHECK_S(write_s(buf, &st, NULL) == 0 && st.held == (1 << id), buf);
		CHECK_S(st.val[id][0] == 0 && st.val[id][1] == 0, buf);
	}
	CHECK(rtw_phydm_hold_nval(RTW_PHYDM_HOLD_EDCCA) == 2 && rtw_phydm_hold_nval(RTW_PHYDM_HOLD_RA) == 0);
	CHECK(rtw_phydm_hold_nval(RTW_PHYDM_HOLD_DTP) == 0 && rtw_phydm_hold_nval(RTW_PHYDM_HOLD_IGI) == 1);
	CHECK((int)RTW_PHYDM_HOLD_NUM == (int)NUM && RTW_PHYDM_HOLD_ALL == 0x3f);
	for (id = 0; id < NUM; id++)
		CHECK(!strcmp(rtw_phydm_hold_name(id), m_name[id]));
}

static unsigned int rnd_state = 0x9e3779b9u;

static unsigned int rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

/* Writes built of the grammar's own pieces, mostly a little wrong, on top of
 * random holds: the header and the model must agree on every one. */
static void test_random(void)
{
	static const char *const names[] = {
		"edcca", "igi", "cckpd", "cfo", "dtp", "ra", "none", "IGI", "ig", "igii", "", "foo", "r", "edcc",
	};
	static const char *const values[] = {
		"30", "7f", "7f:7f", "00:ff", "auto", "hold", "none", "3", "80", "40", "08", "07", "3f", "ff", "",
		"7f:", ":7f", "7f:7f:7f", "zz", "0x30", "3g", "AUTO", "7F", "aB:Cd", "00", "7f7f", "1:22", "g0:00",
	};
	static const char *const seps[] = { ",", ",", ",", ",", ",,", "", " ", ";", ", " };
	static const char *const eqs[] = { "=", "=", "=", "=", "=", "=", "", "==", " =", ":" };
	static const char alphabet[] = "noeigdcafhultkpr=,:0379fzx \nIA";
	unsigned long accepted = 0;
	long n;

	for (n = 0; n < 600000; n++) {
		struct rtw_phydm_hold_set st;
		char buf[RTW_PHYDM_HOLD_MAX_LEN + 64];
		size_t len = 0;
		int items, k;

		memset(&st, 0, sizeof(st));
		st.held = (u8)(rnd() & 0x3f);
		for (k = 0; k < NUM; k++) {
			st.val[k][0] = (u8)rnd();
			st.val[k][1] = (u8)rnd();
		}

		if (n % 3 == 0) {
			/* raw bytes of a small alphabet */
			len = rnd() % 14;
			for (k = 0; k < (int)len; k++)
				buf[k] = alphabet[rnd() % (sizeof(alphabet) - 1)];
		} else if (n % 3 == 1) {
			/* near the grammar: each name once at most, a value that mostly fits it */
			unsigned int left = 0x3f;

			items = 1 + (int)(rnd() % 6);
			buf[0] = '\0';
			for (k = 0; k < items; k++) {
				int id = (int)(rnd() % NUM);

				if (!(left & (1u << id)) && rnd() % 16)
					continue;
				left &= ~(1u << id);
				if (buf[0])
					strcat(buf, rnd() % 32 ? "," : seps[rnd() % (sizeof(seps) / sizeof(seps[0]))]);
				strcat(buf, m_name[id]);
				strcat(buf, rnd() % 32 ? "=" : eqs[rnd() % (sizeof(eqs) / sizeof(eqs[0]))]);
				if (rnd() % 8 == 0)
					strcat(buf, values[rnd() % (sizeof(values) / sizeof(values[0]))]);
				else if (rnd() % 4 == 0)
					strcat(buf, "auto");
				else if (id == DTP || id == RA)
					strcat(buf, "hold");
				else if (id == EDCCA)
					snprintf(buf + strlen(buf), 8, "%02x:%02X", rnd() & 0xff, rnd() & 0xff);
				else
					snprintf(buf + strlen(buf), 8, "%02x", rnd() & (m_max[id] * 2 + 1));
			}
			len = strlen(buf);
		} else {
			items = 1 + (int)(rnd() % 4);
			if (rnd() % 16 == 0)
				items = 6 + (int)(rnd() % 3);
			buf[0] = '\0';
			for (k = 0; k < items; k++) {
				if (k)
					strcat(buf, seps[rnd() % (sizeof(seps) / sizeof(seps[0]))]);
				strcat(buf, names[rnd() % (sizeof(names) / sizeof(names[0]))]);
				strcat(buf, eqs[rnd() % (sizeof(eqs) / sizeof(eqs[0]))]);
				strcat(buf, values[rnd() % (sizeof(values) / sizeof(values[0]))]);
				if (strlen(buf) > RTW_PHYDM_HOLD_MAX_LEN + 20)
					break;
			}
			if (rnd() % 24 == 0)
				strcat(buf, ",");
			len = strlen(buf);
			if (len > RTW_PHYDM_HOLD_MAX_LEN)
				continue;	/* the model reads no more than the limit */
		}
		if (write_n(buf, len, &st, NULL) == 0)
			accepted++;
	}
	/* the generator reaches both answers, or the comparison proves little */
	CHECK(accepted > 40000 && accepted < 200000);
}

static void test_format(void)
{
	struct rtw_phydm_hold_set st, back;
	char buf[RTW_PHYDM_HOLD_FMT_LEN + 8];
	u8 named;
	long n;
	int k;

	memset(&st, 0, sizeof(st));
	memset(buf, 'x', sizeof(buf));
	CHECK(rtw_phydm_hold_format(buf, RTW_PHYDM_HOLD_FMT_LEN, &st, 0) == 4 && !strcmp(buf, "none"));
	/* nothing held: nothing to mark unread either */
	CHECK(rtw_phydm_hold_format(buf, RTW_PHYDM_HOLD_FMT_LEN, &st, 0x3f) == 4 && !strcmp(buf, "none"));

	CHECK(write_s("edcca=7f:7f,igi=30", &st, NULL) == 0);
	CHECK(rtw_phydm_hold_format(buf, sizeof(buf), &st, 0) == 18 && !strcmp(buf, "edcca=7f:7f,igi=30"));

	/* the bytes print in the order they were written, lowercase */
	memset(&st, 0, sizeof(st));
	CHECK(write_s("igi=3F,edcca=1A:b2", &st, NULL) == 0);
	CHECK(rtw_phydm_hold_format(buf, sizeof(buf), &st, 0) && !strcmp(buf, "edcca=1a:b2,igi=3f"));

	memset(&st, 0, sizeof(st));
	CHECK(write_s("ra=hold", &st, NULL) == 0);
	CHECK(rtw_phydm_hold_format(buf, sizeof(buf), &st, 0) && !strcmp(buf, "ra=hold"));

	CHECK(write_s("edcca=00:ff,igi=7f,cckpd=ff,cfo=3f,dtp=hold", &st, NULL) == 0);
	CHECK(rtw_phydm_hold_format(buf, sizeof(buf), &st, 0) == 51);
	CHECK(!strcmp(buf, "edcca=00:ff,igi=7f,cckpd=ff,cfo=3f,dtp=hold,ra=hold"));
	CHECK(strlen(buf) < RTW_PHYDM_HOLD_FMT_LEN);

	/* a register that could not be read prints no value, and no write takes that line */
	CHECK(rtw_phydm_hold_format(buf, sizeof(buf), &st, (1 << IGI) | (1 << RA)));
	CHECK(!strcmp(buf, "edcca=00:ff,igi=?,cckpd=ff,cfo=3f,dtp=hold,ra=?"));
	back = st;
	CHECK(write_s(buf, &back, NULL) == -1);
	CHECK(rtw_phydm_hold_format(buf, sizeof(buf), &st, 0x3f));
	CHECK(!strcmp(buf, "edcca=?,igi=?,cckpd=?,cfo=?,dtp=?,ra=?"));

	/* too small a buffer is left alone */
	memset(buf, 'x', sizeof(buf));
	CHECK(rtw_phydm_hold_format(buf, RTW_PHYDM_HOLD_FMT_LEN - 1, &st, 0) == 0);
	CHECK(buf[0] == 'x' && buf[10] == 'x');
	CHECK(rtw_phydm_hold_format(buf, 0, &st, 0) == 0);

	/* what a read prints, written back on nothing, holds the same again */
	for (n = 0; n < 20000; n++) {
		size_t len;

		memset(&st, 0, sizeof(st));
		st.held = (u8)(rnd() & 0x3f);
		for (k = 0; k < NUM; k++) {
			if (!(st.held & (1 << k)) || k == DTP || k == RA)
				continue;
			st.val[k][0] = (u8)(rnd() & m_max[k]);
			if (k == EDCCA)
				st.val[k][1] = (u8)rnd();
		}
		memset(buf, 'x', sizeof(buf));
		len = rtw_phydm_hold_format(buf, sizeof(buf), &st, 0);
		CHECK(len > 0 && len == strlen(buf) && len < RTW_PHYDM_HOLD_FMT_LEN);
		memset(&back, 0, sizeof(back));
		named = 0;
		CHECK_S(write_n(buf, len, &back, &named) == 0, buf);
		CHECK_S(same(&back, &st), buf);
		CHECK_S(named == (st.held ? st.held : 0x3f), buf);
	}
}

/* The one newline `echo` leaves behind a write, and nothing else. */
static void test_trim(void)
{
	struct rtw_phydm_hold_set st;

	CHECK(rtw_phydm_hold_trim("igi=30\n", 7) == 6);
	CHECK(rtw_phydm_hold_trim("igi=30", 6) == 6);
	CHECK(rtw_phydm_hold_trim("igi=30\n\n", 8) == 7);
	CHECK(rtw_phydm_hold_trim("\n", 1) == 0);
	CHECK(rtw_phydm_hold_trim("", 0) == 0);
	CHECK(rtw_phydm_hold_trim("igi=30 ", 7) == 7);
	CHECK(rtw_phydm_hold_trim("igi=30\r\n", 8) == 7);
	CHECK(rtw_phydm_hold_trim("\nigi=30", 7) == 7);

	/* trimmed, the write of `echo` is taken; two newlines, or only one, are not */
	memset(&st, 0, sizeof(st));
	CHECK(write_n("igi=30\n", rtw_phydm_hold_trim("igi=30\n", 7), &st, NULL) == 0);
	CHECK(held(&st, IGI, 0x30, 0));
	CHECK(write_n("igi=31\n\n", rtw_phydm_hold_trim("igi=31\n\n", 8), &st, NULL) == -1);
	CHECK(write_n("\n", rtw_phydm_hold_trim("\n", 1), &st, NULL) == -1);
	CHECK(write_n("none\n", rtw_phydm_hold_trim("none\n", 5), &st, NULL) == 0);
	CHECK(st.held == 0);
}

int main(void)
{
	test_refused();
	test_grammar();
	test_long();
	test_allowed();
	test_merge();
	test_ranges();
	test_random();
	test_format();
	test_trim();

	if (t_failures) {
		fprintf(stderr, "phydm-hold-test: %lu of %lu checks failed\n", t_failures, t_checks);
		return 1;
	}
	printf("phydm-hold-test: %lu checks passed\n", t_checks);
	return 0;
}
