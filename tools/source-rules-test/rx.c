// SPDX-License-Identifier: GPL-2.0
/*
 * awk's extended regular expressions (a dynamic one: the pattern's text as
 * the rule file holds it) as regcomp(3) reads them with REG_EXTENDED. The
 * two read the same operators the same way: | * + ? . ( ) ^ $ anywhere
 * (both anchors hold anywhere in the expression), intervals {n} {n,} {n,m},
 * and leftmost-longest matching. They part on these, each handled here:
 * - a backslash outside a bracket expression: awk reads \t \n \f \r \b \v
 *   \a \\ and up to three octal digits as that character and any other \c
 *   as the character c; regcomp leaves \c undefined for most c. The
 *   character goes out as a literal regcomp reads as such.
 * - a bracket expression: awk reads a backslash in it as the same escape (a
 *   literal in POSIX), its first character as a literal (even "]"), a "-"
 *   between two characters as the range of their byte values, and [:class:]
 *   names as the characters of the class. The set awk means goes out listed,
 *   in an order regcomp reads as that set. A range that starts where the one
 *   before it ends ([a-c-e]) and an empty range ([z-a]) are refused: the
 *   one-true-awk reads them, gawk refuses them.
 * - "{" not followed by a digit, and "}": literals for awk; they go out as
 *   bracket expressions.
 * What awk refuses or reads in a way of its own (a quantifier with nothing
 * to repeat, an empty group or alternative, "{" then ",", \x) is refused.
 * The subject strings are ASCII: the statements are read through a filter
 * that makes every other byte "?" (rules.c).
 */
#include "rx.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

struct out {
	char *p;
	size_t n, cap;
	int full;
};

static void put(struct out *o, const char *s, size_t n)
{
	if (o->n + n + 1 > o->cap) {
		o->full = 1;
		return;
	}
	memcpy(o->p + o->n, s, n);
	o->n += n;
	o->p[o->n] = 0;
}

static void putc1(struct out *o, int c)
{
	char ch = (char)c;

	put(o, &ch, 1);
}

static int fail(char *err, size_t errsz, const char *why, const char *awk)
{
	snprintf(err, errsz, "%s in /%s/", why, awk);
	return -1;
}

static int isoct(int c)
{
	return c >= '0' && c <= '7';
}

/* awk's quoted(): the character after a backslash at *pp (which points past
 * the backslash); -1 for one awk reads in a way of its own (\x, the end) */
static int quoted(const unsigned char **pp, int strict, const char **why)
{
	const unsigned char *p = *pp;
	int c = *p++;

	*why = NULL;
	switch (c) {
	case 0:
		*why = "a backslash at the end";
		return -1;
	case 't': c = '\t'; break;
	case 'n': c = '\n'; break;
	case 'f': c = '\f'; break;
	case 'r': c = '\r'; break;
	case 'v': c = '\v'; break;
	case 'a': c = '\a'; break;
	case '\\': c = '\\'; break;
	case 'x':
		*why = "\\x (a hexadecimal escape awk reads in a way of its own)";
		return -1;
	case 'b':
		if (strict) {
			*why = "\\b (a backspace for awk, a word boundary elsewhere)";
			return -1;
		}
		c = '\b';
		break;
	default:
		if (isoct(c)) {
			int n = c - '0';

			if (isoct(*p)) {
				n = 8 * n + *p++ - '0';
				if (isoct(*p))
					n = 8 * n + *p++ - '0';
			}
			c = n & 0xff;
			if (!c) {
				*why = "an escape of the NUL byte";
				return -1;
			}
		} else if (strict && strchr("BdDsSwWy<>", c)) {
			*why = "an escape awk reads as a plain character where another dialect reads an operator";
			return -1;
		}
		break;
	}
	*pp = p;
	return c;
}

/* the [:name:] classes of awk's relex(), in the C locale */
static int inclass(const char *name, size_t len, int c)
{
	static const struct {
		const char *name;
		int (*fn)(int);
	} cls[] = {
		{ "alnum", isalnum }, { "alpha", isalpha }, { "blank", isblank },
		{ "cntrl", iscntrl }, { "digit", isdigit }, { "graph", isgraph },
		{ "lower", islower }, { "print", isprint }, { "punct", ispunct },
		{ "space", isspace }, { "upper", isupper }, { "xdigit", isxdigit },
	};
	size_t i;

	for (i = 0; i < sizeof(cls) / sizeof(cls[0]); i++)
		if (strlen(cls[i].name) == len && !memcmp(cls[i].name, name, len))
			return cls[i].fn(c) ? 1 : 0;
	return -1;
}

/* a bracket expression at *pp (past its "["): the set awk means, into set[];
 * *neg for "[^" */
static int bracket(const unsigned char **pp, int strict, unsigned char set[256], int *neg, const char **why)
{
	/* relex(): the text of the expression, classes expanded, a backslash kept with the character behind it */
	unsigned char buf[4096];
	size_t n = 0;
	const unsigned char *p = *pp;
	int c, prev, have;

	*neg = 0;
	if (*p == '^') {
		*neg = 1;
		p++;
	}
	for (;;) {
		if (n + 520 > sizeof(buf)) {
			*why = "a bracket expression too long";
			return -1;
		}
		c = *p++;
		if (c == '\\') {
			buf[n++] = '\\';
			if (!*p) {
				*why = "an unterminated bracket expression";
				return -1;
			}
			buf[n++] = *p++;
		} else if (c == '[' && *p == ':') {
			const unsigned char *q = p + 1;
			size_t len = 0;
			int i;

			while (q[len] && q[len] != ':')
				len++;
			if (q[len] == ':' && q[len + 1] == ']') {
				if (inclass((const char *)q, len, 'a') < 0) {
					*why = "a class name awk does not know";
					return -1;
				}
				for (i = 1; i <= 255; i++)
					if (inclass((const char *)q, len, i) == 1) {
						if (i == '\\')
							buf[n++] = '\\';
						buf[n++] = (unsigned char)i;
					}
				p = q + len + 2;
			} else
				buf[n++] = (unsigned char)c;
		} else if (c == '[' && (*p == '.' || *p == '=')) {
			*why = "a collating element or equivalence class";
			return -1;
		} else if (c == 0) {
			*why = "an unterminated bracket expression";
			return -1;
		} else if (n == 0) {
			buf[n++] = (unsigned char)c;	/* the first character is a literal */
		} else if (c == ']') {
			break;
		} else
			buf[n++] = (unsigned char)c;
	}
	buf[n] = 0;
	*pp = p;
	/* cclenter(): escapes, then ranges from the character before */
	memset(set, 0, 256);
	{
		const unsigned char *q = buf;
		unsigned char list[4096];
		size_t m = 0, i;

		int rend = 0;	/* list[m - 1] ends a range */

		have = 0;
		prev = 0;
		while ((c = *q++) != 0) {
			if (c == '\\') {
				c = quoted(&q, strict, why);
				if (c < 0)
					return -1;
			} else if (c == '-' && m > 0 && list[m - 1] != 0 && *q != 0) {
				int c2;

				/* the one-true-awk reads both of these (on from the end
				 * of the range before; an empty range, dropped with its
				 * start), gawk refuses both: refused, so that a rule
				 * reads the same under every awk */
				if (rend) {
					*why = "a range that starts where the range before it ends";
					return -1;
				}
				prev = list[m - 1];
				c2 = *q++;
				if (c2 == '\\') {
					c2 = quoted(&q, strict, why);
					if (c2 < 0)
						return -1;
				}
				if (prev > c2) {
					*why = "a range whose end comes before its start";
					return -1;
				}
				while (prev < c2 && m < sizeof(list))
					list[m++] = (unsigned char)++prev;
				rend = 1;
				continue;
			}
			if (m < sizeof(list))
				list[m++] = (unsigned char)c;
			rend = 0;
		}
		for (i = 0; i < m; i++) {
			set[list[i]] = 1;
			have = 1;
		}
	}
	set[0] = 0;
	if (!have) {
		*why = "an empty bracket expression";
		return -1;
	}
	return 0;
}

static void putset(struct out *o, const unsigned char set[256], int neg)
{
	int c, any = 0;

	for (c = 1; c < 256; c++)
		if (set[c] && c != ']' && c != '[' && c != '^' && c != '-')
			any = 1;
	if (!neg && !set[']'] && !any && !set['['] && set['^']) {
		put(o, set['-'] ? "[-^]" : "\\^", set['-'] ? 4 : 2);
		return;
	}
	put(o, neg ? "[^" : "[", neg ? 2 : 1);
	if (set[']'])
		putc1(o, ']');
	for (c = 1; c < 256; c++)
		if (set[c] && c != ']' && c != '[' && c != '^' && c != '-')
			putc1(o, c);
	if (set['['])
		putc1(o, '[');
	if (set['^'])
		putc1(o, '^');
	if (set['-'])
		putc1(o, '-');
	putc1(o, ']');
}

/* one character c as a literal */
static void putlit(struct out *o, int c)
{
	if (c == '{' || c == '}') {
		putc1(o, '[');
		putc1(o, c);
		putc1(o, ']');
	} else if (strchr(".[()*+?|^$\\", c)) {
		putc1(o, '\\');
		putc1(o, c);
	} else
		putc1(o, c);
}

int rx_translate(const char *awk, int strict, char *outbuf, size_t outsz, char *err, size_t errsz)
{
	const unsigned char *p = (const unsigned char *)awk;
	struct out o = { outbuf, 0, outsz, 0 };
	/* atom: a quantifier may follow; begin: start of the expression, a group or an alternative */
	int atom = 0, begin = 1, depth = 0, c;
	const char *why;

	if (outsz)
		outbuf[0] = 0;
	while ((c = *p++) != 0) {
		switch (c) {
		case '\\':
			c = quoted(&p, strict, &why);
			if (c < 0)
				return fail(err, errsz, why, awk);
			putlit(&o, c);
			atom = 1;
			begin = 0;
			break;
		case '[': {
			unsigned char set[256];
			int neg;

			if (bracket(&p, strict, set, &neg, &why) < 0)
				return fail(err, errsz, why, awk);
			putset(&o, set, neg);
			atom = 1;
			begin = 0;
			break;
		}
		case '*':
		case '+':
		case '?':
			if (!atom)
				return fail(err, errsz, "a quantifier with nothing to repeat", awk);
			putc1(&o, c);
			atom = 0;
			break;
		case '{':
			if (isdigit(*p)) {
				const unsigned char *q = p;

				if (!atom)
					return fail(err, errsz, "an interval with nothing to repeat", awk);
				while (isdigit(*q))
					q++;
				if (*q == ',') {
					q++;
					while (isdigit(*q))
						q++;
				}
				if (*q != '}')
					return fail(err, errsz, "an interval awk does not close", awk);
				putc1(&o, '{');
				put(&o, (const char *)p, (size_t)(q - p));
				putc1(&o, '}');
				p = q + 1;
				atom = 0;
				break;
			}
			if (*p == ',')
				return fail(err, errsz, "\"{,\" (an interval form awk reads in a way of its own)", awk);
			putlit(&o, '{');
			atom = 1;
			begin = 0;
			break;
		case '}':
			putlit(&o, '}');
			atom = 1;
			begin = 0;
			break;
		case '(':
			if (*p == ')')
				return fail(err, errsz, "an empty group", awk);
			putc1(&o, '(');
			depth++;
			atom = 0;
			begin = 1;
			break;
		case ')':
			if (!depth)
				return fail(err, errsz, "a \")\" that closes no group", awk);
			if (begin)
				return fail(err, errsz, "an empty alternative", awk);
			putc1(&o, ')');
			depth--;
			atom = 1;
			begin = 0;
			break;
		case '|':
			if (begin || *p == 0 || *p == ')')
				return fail(err, errsz, "an empty alternative", awk);
			putc1(&o, '|');
			atom = 0;
			begin = 1;
			break;
		case '^':
			/* awk reads "^" only where an expression, a group or an
			 * alternative starts: anywhere else its grammar fails */
			if (!begin)
				return fail(err, errsz, "a \"^\" after the start of an expression, group or alternative", awk);
			/* fall through */
		case '$':
			putc1(&o, c);
			atom = 0;
			begin = 0;
			break;
		case '.':
			putc1(&o, '.');
			atom = 1;
			begin = 0;
			break;
		default:
			putlit(&o, c);
			atom = 1;
			begin = 0;
			break;
		}
		if (o.full)
			return fail(err, errsz, "a pattern too long", awk);
	}
	if (depth)
		return fail(err, errsz, "a group awk does not close", awk);
	return 0;
}

/* the character a quantifier at p makes optional or repeated: "*", "?", "+", "{digit" */
static int quantifier_at(const unsigned char *p)
{
	return *p == '*' || *p == '?' || *p == '+' || (*p == '{' && isdigit(p[1]));
}

int rx_literal(const char *awk, char *lit, size_t litsz)
{
	const unsigned char *p = (const unsigned char *)awk;
	char cur[512];
	size_t curn = 0, bestn = 0;
	/* pure: so far only ^, literal characters (one run) and a $ at the end */
	int depth = 0, c, pure = 1, start = 0, end = 0, runs = 0;
	const char *why;
	char tmp[8192], err[256];

	if (litsz)
		lit[0] = 0;
	if (rx_translate(awk, 0, tmp, sizeof(tmp), err, sizeof(err)) < 0)
		return -1;
#define ENDRUN()                                              \
	do {                                                  \
		if (curn > bestn && curn < litsz) {           \
			memcpy(lit, cur, curn);               \
			lit[curn] = 0;                        \
			bestn = curn;                         \
		}                                             \
		if (curn)                                     \
			runs++;                               \
		curn = 0;                                     \
	} while (0)
	while ((c = *p) != 0) {
		const unsigned char *q = p + 1;
		int ch = -1;

		if (c == '\\') {
			ch = quoted(&q, 0, &why);
			if (ch < 0)
				return -1;
		} else if (c == '[') {
			unsigned char set[256];
			int neg;

			if (bracket(&q, 0, set, &neg, &why) < 0)
				return -1;
			ENDRUN();
			pure = 0;
			p = q;
			continue;
		} else if (c == '(') {
			ENDRUN();
			pure = 0;
			depth++;
			p = q;
			continue;
		} else if (c == ')') {
			ENDRUN();
			pure = 0;
			depth--;
			p = q;
			continue;
		} else if (c == '|') {
			if (!depth) {
				if (litsz)
					lit[0] = 0;
				return RX_LIT_SOME;
			}
			p = q;
			continue;
		} else if (c == '*' || c == '?' || c == '+' || c == '.') {
			ENDRUN();
			pure = 0;
			p = q;
			continue;
		} else if (c == '{' && isdigit(*q)) {
			while (*q && *q != '}')
				q++;
			if (*q)
				q++;
			ENDRUN();
			pure = 0;
			p = q;
			continue;
		} else if (c == '^') {
			ENDRUN();
			if (p != (const unsigned char *)awk)
				pure = 0;
			else
				start = 1;
			p = q;
			continue;
		} else if (c == '$') {
			ENDRUN();
			if (q[0])
				pure = 0;
			else
				end = 1;
			p = q;
			continue;
		} else
			ch = c;
		/* a literal character ch; q is past it */
		if (depth) {
			ENDRUN();
			pure = 0;
		} else if (quantifier_at(q)) {
			ENDRUN();
			pure = 0;
			if (*q == '+') {
				/* one copy is there for sure */
				cur[curn++] = (char)ch;
				ENDRUN();
			}
		} else {
			if (curn + 1 >= sizeof(cur)) {
				ENDRUN();
				pure = 0;
			}
			cur[curn++] = (char)ch;
		}
		p = q;
	}
	ENDRUN();
#undef ENDRUN
	if (!bestn)
		return RX_LIT_SOME;
	if (!pure || runs != 1 || strlen(lit) != bestn)
		return RX_LIT_SOME;
	if (start && end)
		return RX_LIT_ALL;
	if (start)
		return RX_LIT_START;
	if (end)
		return RX_LIT_END;
	return RX_LIT_ANY;
}
