// SPDX-License-Identifier: GPL-2.0
/*
 * The tests of rx.c, the one translation of the rule files' patterns.
 *
 *   rx-test cases    what rx_translate() refuses (and why), what it takes,
 *                    and rx_literal()'s run held by every match: on every
 *                    pattern and subject below, the run's answer is the
 *                    machine's (RX_LIT_ANY and the like) or a necessary
 *                    condition of it (RX_LIT_SOME)
 *   rx-test pairs    "pattern \001 subject \001 0|1" for every pattern and
 *                    subject below, 1 when regcomp() of the translation
 *                    matches: the Makefile has awk judge the same pairs, so
 *                    the test is that the two read every pattern alike
 */
#include "rx.h"

#include <regex.h>
#include <stdio.h>
#include <string.h>

/* awk's reading of these is what the translation must keep */
static const char *const pats[] = {
	/* bracket expressions: a leading "]", "-" at an end, classes, ranges,
	 * a backslash (an escape in awk, a literal in POSIX) */
	"[]a]", "[^]a]", "[a-]", "[-a]", "[]-a]", "[[:alpha:]_]", "[^[:alnum:]_]",
	"[[:digit:][:space:]]", "[[:upper:]]", "[[:punct:]]", "[\\]]", "[\\t]x",
	"[a\\-z]", "[\\\\]", "[.]", "[*+?]", "[a-c-]", "[%--]", "[{}]", "[$^]",
	"[^^]", "[[]", "[a[]", "[\\101]", "[\\^]", "x[\\^]",
	/* intervals, and braces that are no interval */
	"a{2}", "a{2,}", "a{1,3}", "^a{0}b", "(ab){2}", "x{", "a}", "{", "}",
	"x{a}", "a{2}{",
	/* escapes outside a bracket */
	"\\.", "\\/", "\\\"", "\\t", "\\101", "\\61", "\\q", "\\(", "\\)", "\\\\",
	"\\*", "\\+", "\\?", "\\|", "\\{", "\\}", "\\[", "\\]", "\\^", "\\$",
	"\\y", "\\-", "\\%", "\\ ",
	/* anchors, alternatives, groups */
	"^a|b$", "^$", "^", "$", "a$b", "x(^a)", "x|^a", "(^x)", "(^|[^A-Za-z0-9_])foo[ \t]*\\(",
	"^(a|b)c$", "a.c", "a|b|c", "((a))","a*", "a+b", "ab?c", ".*", "^.*$", "^[^;]*;$",
	/* shaped like the rules' own */
	"rtw_[a-z_]+\\(", "^if \\(!?[A-Za-z_][A-Za-z0-9_]*\\)$", "[ (]len[ )]",
	"^return( |;)", "\\bx\\b", "spin_(un)?lock(_bh)?\\(",
};

static const char *const subs[] = {
	"", "a", "aa", "aaa", "ab", "ba", "abc", "a.c", "aXc", "b", "c", "ac", "bc",
	"]", "-", "^", "$", "[", "\\", "/", "\"", "\t", ".", "*", "+", "?", "|", "(",
	")", "{", "}", "%", " ", "_", "1", "A", "Z", "q", "y", "x{", "a}", "x{a}",
	"aa{", "{1}", "a^b", "a$b", "ab", "abab", "e", "d", "x", "\tx", "foo (",
	" foo(", "xfoo(", "(foo\t(", "if (!x)", "if (x1)", "if (1x)", "return;",
	"return x;", "returned", "rtw_free_x(", "rtw_(", "a len)", "(len ", "xlenx",
	"spin_lock(", "spin_unlock_bh(", "spin_lock_irq(", "x;", ";", "a;b;",
	"\bx\b", "word x word",
};

#define N(a) (sizeof(a) / sizeof((a)[0]))

/* what is refused, strict or not, and the start of why */
static const struct {
	const char *pat;
	int strict;
	const char *why;
} refused[] = {
	{ "*a", 0, "a quantifier with nothing to repeat" },
	{ "a|*b", 0, "a quantifier with nothing to repeat" },
	{ "(+a)", 0, "a quantifier with nothing to repeat" },
	{ "{2}", 0, "an interval with nothing to repeat" },
	{ "a|{1}", 0, "an interval with nothing to repeat" },
	{ "()", 0, "an empty group" },
	{ "a||b", 0, "an empty alternative" },
	{ "|a", 0, "an empty alternative" },
	{ "a|", 0, "an empty alternative" },
	{ "(a", 0, "a group awk does not close" },
	{ "a)", 0, "a \")\" that closes no group" },
	{ "a{,2}", 0, "\"{,\"" },
	{ "a{2", 0, "an interval awk does not close" },
	{ "(a|)b", 0, "an empty alternative" },
	/* awk's grammar takes "^" only where an expression, group or
	 * alternative starts; it reads "^*" in a way of its own */
	{ "a^b", 0, "a \"^\" after the start" },
	{ "x^", 0, "a \"^\" after the start" },
	{ "^^", 0, "a \"^\" after the start" },
	{ "$^", 0, "a \"^\" after the start" },
	{ "^*", 0, "a quantifier with nothing to repeat" },
	/* a quantifier of a quantifier: awk's reading of its own */
	{ "a**", 0, "a quantifier with nothing to repeat" },
	{ "a+?", 0, "a quantifier with nothing to repeat" },
	{ "a{2}*", 0, "a quantifier with nothing to repeat" },
	{ "\\", 0, "a backslash at the end" },
	{ "x\\", 0, "a backslash at the end" },
	{ "\\x41", 0, NULL },
	/* ranges the awks read apart: the one-true-awk reads both (a range on
	 * from the end of the one before; an empty one), gawk refuses both */
	{ "[a-c-e]", 0, "a range that starts where the range before it ends" },
	{ "x[0-9a-c-e]", 0, "a range that starts where the range before it ends" },
	{ "[z-a]", 0, "a range whose end comes before its start" },
	{ "[^9-0]", 0, "a range whose end comes before its start" },
	/* a class name awk does not know (gawk refuses it, the one-true-awk
	 * warns and reads its characters), a collating element, an escaped NUL */
	{ "[[:up:]]", 0, "a class name awk does not know" },
	{ "x[[:alphanum:]_]", 0, "a class name awk does not know" },
	{ "[[.a.]]", 0, "a collating element or equivalence class" },
	{ "[[=a=]]", 0, "a collating element or equivalence class" },
	{ "a\\0", 0, "an escape of the NUL byte" },
	/* strict: the escapes another dialect reads as an operator */
	{ "\\b", 1, NULL }, { "\\B", 1, NULL }, { "\\d", 1, NULL }, { "\\D", 1, NULL },
	{ "\\s", 1, NULL }, { "\\S", 1, NULL }, { "\\w", 1, NULL }, { "\\W", 1, NULL },
	{ "\\y", 1, NULL }, { "\\<", 1, NULL }, { "\\>", 1, NULL },
	{ "x[\\w]", 1, NULL }, { "a\\bc", 1, NULL },
};

/* taken, strict too: what reads the same in every dialect */
static const char *const taken_strict[] = {
	"\\.", "\\(", "\\t", "[]a]", "a{2}", "x{", "\\\\b", "[b]", "\\/",
};

static int compile(const char *p, regex_t *rx)
{
	char out[4096], err[256];

	if (rx_translate(p, 0, out, sizeof(out), err, sizeof(err)) < 0)
		return -1;
	return regcomp(rx, out, REG_EXTENDED | REG_NOSUB) ? -1 : 0;
}

static int cases(void)
{
	int n = 0, bad = 0;
	char out[4096], err[256], lit[256];

	for (size_t i = 0; i < N(refused); i++) {
		int rc = rx_translate(refused[i].pat, refused[i].strict, out, sizeof(out), err, sizeof(err));

		n++;
		if (rc >= 0 || (refused[i].why && strncmp(err, refused[i].why, strlen(refused[i].why)))) {
			printf("FAIL rx: /%s/%s is not refused as \"%s\" (%s)\n", refused[i].pat,
			       refused[i].strict ? " (strict)" : "", refused[i].why ? refused[i].why : "",
			       rc >= 0 ? "taken" : err);
			bad++;
		}
	}
	for (size_t i = 0; i < N(taken_strict); i++) {
		n++;
		if (rx_translate(taken_strict[i], 1, out, sizeof(out), err, sizeof(err)) < 0) {
			printf("FAIL rx: /%s/ (strict) is refused: %s\n", taken_strict[i], err);
			bad++;
		}
	}
	/* a buffer too small for the translation is a refusal, never a cut */
	n++;
	if (rx_translate("[[:alpha:]]", 0, out, 8, err, sizeof(err)) >= 0) {
		printf("FAIL rx: a translation longer than its buffer is taken\n");
		bad++;
	}
	/* rx_literal(): the run against what the machine answers */
	for (size_t i = 0; i < N(pats); i++) {
		regex_t rx;
		int kind = rx_literal(pats[i], lit, sizeof(lit));
		size_t ln = strlen(lit);

		if (compile(pats[i], &rx) < 0) {
			n++;
			if (kind != -1) {
				printf("FAIL rx: /%s/ is refused but has a run\n", pats[i]);
				bad++;
			}
			continue;
		}
		for (size_t j = 0; j < N(subs); j++) {
			const char *s = subs[j];
			size_t sn = strlen(s);
			int r = regexec(&rx, s, 0, NULL, 0) == 0, ok;

			switch (kind) {
			case RX_LIT_ALL:
				ok = r == !strcmp(s, lit);
				break;
			case RX_LIT_START:
				ok = r == !strncmp(s, lit, ln);
				break;
			case RX_LIT_END:
				ok = r == (sn >= ln && !memcmp(s + sn - ln, lit, ln));
				break;
			case RX_LIT_ANY:
				ok = r == (strstr(s, lit) != NULL);
				break;
			case RX_LIT_SOME:
				ok = !r || strstr(s, lit) != NULL;
				break;
			default:
				ok = 0;
			}
			n++;
			if (!ok) {
				printf("FAIL rx: /%s/ on \"%s\": the machine says %d, the run \"%s\" (kind %d) does not\n",
				       pats[i], s, r, lit, kind);
				bad++;
			}
		}
		regfree(&rx);
	}
	printf("rx: %d of %d cases as expected\n", n - bad, n);
	return bad ? 1 : 0;
}

static int pairs(void)
{
	for (size_t i = 0; i < N(pats); i++) {
		regex_t rx;

		if (compile(pats[i], &rx) < 0) {
			fprintf(stderr, "FAIL rx: /%s/ does not translate\n", pats[i]);
			return 1;
		}
		for (size_t j = 0; j < N(subs); j++)
			printf("%s\001%s\001%d\n", pats[i], subs[j], regexec(&rx, subs[j], 0, NULL, 0) == 0);
		regfree(&rx);
	}
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "cases"))
		return cases();
	if (argc == 2 && !strcmp(argv[1], "pairs"))
		return pairs();
	fprintf(stderr, "usage: rx-test cases|pairs\n");
	return 2;
}
