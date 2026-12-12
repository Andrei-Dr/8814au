/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_PHYDM_HOLD_H__
#define __RTW_PHYDM_HOLD_H__

/*
 * What a write to the module parameter rtw_phydm_hold means, and what a read
 * of it prints.
 *
 * phydm re-tunes the radio every 2 s. A hold takes one of its subsystems out
 * of that: the value written goes to the register at once, and phydm leaves
 * the register alone until the hold is released. A read prints, for every
 * held subsystem, the value read back from the register.
 *
 * A write is `none`, or ITEM ( `,` ITEM )*:
 *   ITEM  = NAME `=` VALUE | NAME `=auto`
 *   NAME  = edcca | igi | cckpd | cfo | dtp | ra
 *   VALUE = two hex digits a byte, the bytes of edcca joined by `:`
 *           (edcca=L2H:H2L), and the word `hold` for dtp and ra, which
 *           have no register value to write and are frozen as they stand
 * `none` releases every hold and `NAME=auto` that one. A write names only
 * the subsystems it changes; the others stay as they are. There is no
 * whitespace, and the names and the words are lowercase.
 *
 * A write is taken whole or not at all: any part outside the grammar, a
 * subsystem named twice, a value above what the register field holds, a
 * write of more than RTW_PHYDM_HOLD_MAX_LEN bytes: the parser answers -1 and
 * the set of holds is the one before the write.
 *
 * The ranges are the widths of the register fields, so no value is cut down
 * on its way to the register: what was written is what reads back.
 *
 * Nothing here touches the driver: tools/phydm-hold-test compiles this
 * header as the module does.
 */

#define RTW_PHYDM_HOLD_MAX_LEN	128

/*
 * The grammar of a write as one anchored POSIX extended regular expression:
 * everything rtw_phydm_hold_parse takes as syntax and nothing else. The
 * manifest copies it into api/params.json (tools/api-manifest/facts_params.py
 * reads it from here) and the SDK checks a value against it before writing;
 * tools/phydm-hold-test holds it against this parser on every string of
 * corpus.h. It is syntax only: a subsystem named twice, a write of more than
 * RTW_PHYDM_HOLD_MAX_LEN bytes, and `none` beside items stay this parser's,
 * refused all-or-nothing, and the test names the writes its answer and a
 * regex's part company on. The value shapes come from the tables above: two
 * hex digits a byte, `:` between the two of edcca, the word `hold` for the
 * two without a value, and the width of the register field in the leading
 * digit of igi (7 bits) and of cfo (6).
 */
#define RTW_PHYDM_HOLD_PATTERN \
	"^(none|" \
	"(edcca=([0-9a-fA-F]{2}:[0-9a-fA-F]{2}|auto)|igi=([0-7][0-9a-fA-F]|auto)|" \
	"cckpd=([0-9a-fA-F]{2}|auto)|cfo=([0-3][0-9a-fA-F]|auto)|dtp=(hold|auto)|ra=(hold|auto))" \
	"(," \
	"(edcca=([0-9a-fA-F]{2}:[0-9a-fA-F]{2}|auto)|igi=([0-7][0-9a-fA-F]|auto)|" \
	"cckpd=([0-9a-fA-F]{2}|auto)|cfo=([0-3][0-9a-fA-F]|auto)|dtp=(hold|auto)|ra=(hold|auto)))" \
	"*)$"

enum rtw_phydm_hold_id {
	RTW_PHYDM_HOLD_EDCCA,	/* the energy detection thresholds, L2H and H2L */
	RTW_PHYDM_HOLD_IGI,	/* the initial gain */
	RTW_PHYDM_HOLD_CCKPD,	/* the CCK packet detection threshold */
	RTW_PHYDM_HOLD_CFO,	/* the crystal cap the CFO tracking moves */
	RTW_PHYDM_HOLD_DTP,	/* the dynamic TX power */
	RTW_PHYDM_HOLD_RA,	/* the rate mask and the response rate set */
	RTW_PHYDM_HOLD_NUM
};

#define RTW_PHYDM_HOLD_ALL	((u8)((1u << RTW_PHYDM_HOLD_NUM) - 1))

struct rtw_phydm_hold_set {
	u8 held;				/* bit (1 << id) of every held subsystem */
	u8 val[RTW_PHYDM_HOLD_NUM][2];		/* its bytes, in the order written */
};

/* The name of a subsystem. */
static inline const char *rtw_phydm_hold_name(int id)
{
	switch (id) {
	case RTW_PHYDM_HOLD_EDCCA:
		return "edcca";
	case RTW_PHYDM_HOLD_IGI:
		return "igi";
	case RTW_PHYDM_HOLD_CCKPD:
		return "cckpd";
	case RTW_PHYDM_HOLD_CFO:
		return "cfo";
	case RTW_PHYDM_HOLD_DTP:
		return "dtp";
	case RTW_PHYDM_HOLD_RA:
		return "ra";
	default:
		return "";
	}
}

/* The bytes a value of this subsystem has: 0 for those that only take `hold`. */
static inline int rtw_phydm_hold_nval(int id)
{
	if (id == RTW_PHYDM_HOLD_EDCCA)
		return 2;
	if (id == RTW_PHYDM_HOLD_DTP || id == RTW_PHYDM_HOLD_RA)
		return 0;
	return 1;
}

/* The highest value a byte of this subsystem takes: the width of its register field. */
static inline u8 rtw_phydm_hold_max(int id)
{
	switch (id) {
	case RTW_PHYDM_HOLD_IGI:
		return 0x7f;	/* 7 bits */
	case RTW_PHYDM_HOLD_CFO:
		return 0x3f;	/* 6 bits */
	default:
		return 0xff;	/* a whole byte */
	}
}

static inline int rtw_phydm_hold_hex(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* The LEN bytes at S are the word W, no more and no less. */
static inline int rtw_phydm_hold_is(const char *s, size_t len, const char *w)
{
	size_t i;

	for (i = 0; i < len; i++) {
		if (w[i] == '\0' || s[i] != w[i])
			return 0;
	}
	return w[len] == '\0';
}

/*
 * A write as it comes from sysfs ends in the newline `echo` adds: the length
 * without that one newline. Nothing else is trimmed.
 */
static inline size_t rtw_phydm_hold_trim(const char *s, size_t len)
{
	return (len > 0 && s[len - 1] == '\n') ? len - 1 : len;
}

/*
 * The write of the LEN bytes at S, on top of the holds in CUR.
 * 0: *OUT is the set of holds after the write, and *NAMED has the bit of
 * every subsystem the write names (all of them for `none`): the ones whose
 * register is to be written, or handed back to phydm, now.
 * -1: the write is refused; *OUT and *NAMED are untouched.
 */
static inline int rtw_phydm_hold_parse(const char *s, size_t len,
				       const struct rtw_phydm_hold_set *cur,
				       struct rtw_phydm_hold_set *out, u8 *named)
{
	struct rtw_phydm_hold_set set = *cur;
	u8 seen = 0;
	size_t i = 0;

	if (len == 0 || len > RTW_PHYDM_HOLD_MAX_LEN)
		return -1;

	if (rtw_phydm_hold_is(s, len, "none")) {
		int id, k;

		out->held = 0;
		for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
			for (k = 0; k < 2; k++)
				out->val[id][k] = 0;
		}
		*named = RTW_PHYDM_HOLD_ALL;
		return 0;
	}

	for (;;) {
		size_t start = i, vlen;
		const char *v;
		u8 bit, bytes[2] = { 0, 0 };
		int id, nval, k;

		while (i < len && s[i] != '=')
			i++;
		if (i == len)
			return -1;	/* no `=` */
		for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
			if (rtw_phydm_hold_is(s + start, i - start, rtw_phydm_hold_name(id)))
				break;
		}
		if (id == RTW_PHYDM_HOLD_NUM)
			return -1;	/* no such subsystem */
		bit = (u8)(1u << id);
		if (seen & bit)
			return -1;	/* named twice */
		seen |= bit;
		i++;

		v = s + i;
		while (i < len && s[i] != ',')
			i++;
		vlen = (size_t)(s + i - v);
		nval = rtw_phydm_hold_nval(id);

		if (rtw_phydm_hold_is(v, vlen, "auto")) {
			set.held &= (u8)~bit;
		} else if (nval == 0) {
			if (!rtw_phydm_hold_is(v, vlen, "hold"))
				return -1;	/* it has no value to write */
			set.held |= bit;
		} else {
			if (vlen != (size_t)(3 * nval - 1))
				return -1;	/* not two hex digits a byte */
			for (k = 0; k < nval; k++) {
				int hi = rtw_phydm_hold_hex(v[3 * k]);
				int lo = rtw_phydm_hold_hex(v[3 * k + 1]);

				if (hi < 0 || lo < 0)
					return -1;
				if (k > 0 && v[3 * k - 1] != ':')
					return -1;
				if (hi * 16 + lo > rtw_phydm_hold_max(id))
					return -1;	/* more than the register field holds */
				bytes[k] = (u8)(hi * 16 + lo);
			}
			set.held |= bit;
		}
		set.val[id][0] = bytes[0];
		set.val[id][1] = bytes[1];

		if (i == len)
			break;
		i++;	/* past the comma: an item must follow */
	}

	*out = set;
	*named = seen;
	return 0;
}

/*
 * What a read prints: every subsystem held in HW with the bytes in it, which
 * the caller read back from the registers; `NAME=?` for one in UNREAD, whose
 * register could not be read (the hardware is down: its hold is written when
 * it comes up); `none` with nothing held. No newline. The length written, or
 * 0 when SIZE cannot hold the longest line (RTW_PHYDM_HOLD_FMT_LEN).
 */
#define RTW_PHYDM_HOLD_FMT_LEN	64

static inline size_t rtw_phydm_hold_format(char *buf, size_t size,
					   const struct rtw_phydm_hold_set *hw, u8 unread)
{
	static const char hex[] = "0123456789abcdef";
	size_t n = 0;
	int id, k;

	if (size < RTW_PHYDM_HOLD_FMT_LEN)
		return 0;

	for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
		const char *p;
		int nval = rtw_phydm_hold_nval(id);

		if (!(hw->held & (1u << id)))
			continue;
		if (n)
			buf[n++] = ',';
		for (p = rtw_phydm_hold_name(id); *p; p++)
			buf[n++] = *p;
		buf[n++] = '=';
		if (unread & (1u << id)) {
			buf[n++] = '?';
			continue;
		}
		if (nval == 0) {
			for (p = "hold"; *p; p++)
				buf[n++] = *p;
			continue;
		}
		for (k = 0; k < nval; k++) {
			if (k)
				buf[n++] = ':';
			buf[n++] = hex[hw->val[id][k] >> 4];
			buf[n++] = hex[hw->val[id][k] & 0xf];
		}
	}
	if (n == 0) {
		const char *p;

		for (p = "none"; *p; p++)
			buf[n++] = *p;
	}
	buf[n] = '\0';
	return n;
}

#endif /* __RTW_PHYDM_HOLD_H__ */
