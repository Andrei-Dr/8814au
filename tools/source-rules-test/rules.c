// SPDX-License-Identifier: GPL-2.0
/*
 * The rules engine in C: what rules.awk answers, byte for byte, in one
 * process. rules.awk's header is the specification of the rule files; this
 * file follows its functions one for one, with the same names, so that a
 * change to one reads against the other. The environment knobs (SRC,
 * OVERLAY, ONLY, GEN, DUMP, KNOWN, KERNELS), the output and the exit codes
 * are rules.awk's:
 *
 *   rules <file>.rules...          the full pass (exit 0 held, 1 failed,
 *                                  2 no configuration symbols)
 *   GEN=1 rules <file>.rules...    the mutants
 *   MUTANT_LIST=... rules ...      each mutant's ONLY pass, in this process
 *                                  (see "the mutants" below)
 *
 * awk's values are strings and numbers at once; where that shows, the port
 * says so. Two of them matter for the output: a statement slot past the
 * statements of the code loaded keeps what an earlier load left there (a
 * check may read the slot behind the last statement), and a slot never
 * written is "" as a string and 0 as a number.
 */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <regex.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "rx.h"

extern char **environ;

#define UNSET INT_MIN

/* where a pass prints: stdout, or the log of one mutant */
static FILE *outf;

/* ---- memory: an arena that lives as long as the process ---- */

/* Two arenas: KEEP for what lives as long as the process (the sources, the
 * patterns, the answers kept between mutants), WORK for what one mutant's
 * pass makes, given back after it (amark()/arelease()). */
struct chunk {
	struct chunk *prev;
	char data[];
};

struct arena {
	struct chunk *top;
	char *p;
	size_t left;
};

enum { KEEP, WORK };
static struct arena arenas[2];
static int cur_arena = KEEP;

static void *amalloc(size_t n)
{
	struct arena *a = &arenas[cur_arena];
	void *p;

	n = (n + 15) & ~(size_t)15;
	if (n > a->left) {
		size_t sz = n > (1u << 20) ? n : (1u << 20);
		struct chunk *c = malloc(sizeof(*c) + sz);

		if (!c) {
			fprintf(stderr, "rules: out of memory\n");
			exit(2);
		}
		c->prev = a->top;
		a->top = c;
		a->p = c->data;
		a->left = sz;
	}
	p = a->p;
	a->p += n;
	a->left -= n;
	return p;
}

struct amark {
	struct chunk *top;
	char *p;
	size_t left;
};

static struct amark amark(void)
{
	struct arena *a = &arenas[WORK];
	struct amark m = { a->top, a->p, a->left };

	return m;
}

/* everything WORK gave out since m goes back (whole chunks to the system) */
static void arelease(struct amark m)
{
	struct arena *a = &arenas[WORK];

	while (a->top != m.top) {
		struct chunk *c = a->top;

		a->top = c->prev;
		free(c);
	}
	a->p = m.p;
	a->left = m.left;
}

/* the arena in use: keep() for an answer kept between mutants */
static int use_arena(int which)
{
	int was = cur_arena;

	cur_arena = which;
	return was;
}

static void *xrealloc(void *p, size_t n)
{
	p = realloc(p, n ? n : 1);
	if (!p) {
		fprintf(stderr, "rules: out of memory\n");
		exit(2);
	}
	return p;
}

static char *sndup(const char *s, size_t n)
{
	char *d = amalloc(n + 1);

	memcpy(d, s, n);
	d[n] = 0;
	return d;
}

static char *sdup(const char *s)
{
	return sndup(s, strlen(s));
}

/* the concatenation of the arguments, up to a NULL */
static char *cat(const char *s, ...)
{
	va_list ap;
	size_t n = 0, k;
	const char *a;
	char *d, *p;

	va_start(ap, s);
	for (a = s; a; a = va_arg(ap, const char *))
		n += strlen(a);
	va_end(ap);
	d = p = amalloc(n + 1);
	va_start(ap, s);
	for (a = s; a; a = va_arg(ap, const char *)) {
		k = strlen(a);
		memcpy(p, a, k);
		p += k;
	}
	va_end(ap);
	*p = 0;
	return d;
}

/* awk's substr(s, m, n) for m >= 1 (the port never asks for less); n < 0: to the end */
static char *substr(const char *s, long m, long n)
{
	long k = (long)strlen(s);

	if (m <= 0)
		m = 1;
	else if (m > k)
		m = k + 1;
	if (n < 0 || n > k + 1 - m)
		n = k + 1 - m;
	return sndup(s + m - 1, (size_t)n);
}

/* awk's index(s, t): 1-based, 0 when not there (one-true-awk: 1 for an empty t in a non-empty s) */
static long aindex(const char *s, const char *t)
{
	const char *p;

	if (!*s)
		return 0;
	if (!*t)
		return 1;
	p = strstr(s, t);
	return p ? (long)(p - s) + 1 : 0;
}

/* a number as awk prints it in a string: an integral one with "%.30g", any other with CONVFMT "%.6g" */
static char *num2str(double v)
{
	char buf[64];
	double ip;

	if (modf(v, &ip) == 0)
		snprintf(buf, sizeof(buf), "%.30g", v);
	else
		snprintf(buf, sizeof(buf), "%.6g", v);
	return sdup(buf);
}

static char *istr(int v)
{
	char buf[24];

	if (v == UNSET)
		return "";
	snprintf(buf, sizeof(buf), "%d", v);
	return sdup(buf);
}

/* awk's string to number: the longest leading number strtod(3) reads, 0 when none */
static double str2num(const char *s)
{
	return strtod(s, NULL);
}

/* awk's is_number(): does s look like a number (a "strnum" when it comes from input) */
static int looks_numeric(const char *s)
{
	char *ep;
	double r;

	errno = 0;
	r = strtod(s, &ep);
	if (ep == s || r == HUGE_VAL || errno == ERANGE)
		return 0;
	while (*ep == ' ' || *ep == '\t' || *ep == '\n' || *ep == '\r')
		ep++;
	return *ep == 0;
}

static int isblank_c(int c)
{
	return c == ' ' || c == '\t';
}

/* s ~ /^[ \t]*$/ */
static int allblank(const char *s)
{
	while (isblank_c((unsigned char)*s))
		s++;
	return !*s;
}

/* ---- a hash map, string keys ---- */

struct map {
	char **k;
	void **v;
	size_t n, cap;
};

static uint64_t hash(const char *s)
{
	uint64_t h = 1469598103934665603ull;

	while (*s)
		h = (h ^ (unsigned char)*s++) * 1099511628211ull;
	return h;
}

static void **mapslot(struct map *m, const char *key, int add)
{
	size_t i;

	if (add && (m->n + 1) * 2 > m->cap) {
		struct map nm = { 0 };
		size_t j;

		nm.cap = m->cap ? m->cap * 2 : 64;
		nm.k = calloc(nm.cap, sizeof(char *));
		nm.v = calloc(nm.cap, sizeof(void *));
		if (!nm.k || !nm.v) {
			fprintf(stderr, "rules: out of memory\n");
			exit(2);
		}
		for (j = 0; j < m->cap; j++)
			if (m->k[j]) {
				i = hash(m->k[j]) & (nm.cap - 1);
				while (nm.k[i])
					i = (i + 1) & (nm.cap - 1);
				nm.k[i] = m->k[j];
				nm.v[i] = m->v[j];
			}
		free(m->k);
		free(m->v);
		nm.n = m->n;
		*m = nm;
	}
	if (!m->cap)
		return NULL;
	i = hash(key) & (m->cap - 1);
	while (m->k[i]) {
		if (!strcmp(m->k[i], key))
			return &m->v[i];
		i = (i + 1) & (m->cap - 1);
	}
	if (!add)
		return NULL;
	m->k[i] = sdup(key);
	m->n++;
	return &m->v[i];
}

static void *mapget(struct map *m, const char *key)
{
	void **s = mapslot(m, key, 0);

	return s ? *s : NULL;
}

static int maphas(struct map *m, const char *key)
{
	return mapslot(m, key, 0) != NULL;
}

static void mapput(struct map *m, const char *key, void *v)
{
	*mapslot(m, key, 1) = v;
}

static void mapclear(struct map *m)
{
	size_t i;

	for (i = 0; i < m->cap; i++)
		m->k[i] = NULL;
	m->n = 0;
}

/* ---- the environment ---- */

static const char *src, *overlay, *only, *kernels;
static int gen, dump;

/* ---- patterns (the rule files' regular expressions) ---- */

struct pat {
	char *src;	/* as the rule file has it */
	regex_t rx;
	char lit[256];	/* what every match holds (rx_literal()) */
	size_t litn;
	int litkind;
	unsigned char *memo;	/* memo[id]: its answer on kept statement id, 0 not asked, else 1 + answer */
	int memon;
};

/* the statements of the unmutated files, each text kept once (learn()):
 * a mutant's statement with the same text is given the same pointer, so a
 * pattern's answer on it is worked out once (struct pat's memo); the ids by
 * address in itab. Only in the mutant mode. */
static int interning, nint;	/* interning: 0 off, 1 look up, 2 keep new texts too */
static struct map interned;
struct ient {
	const char *p;
	int id;
};
static struct ient *itab;
static size_t icap;

static size_t iptr_hash(const char *s)
{
	/* the texts lie side by side in memory: their addresses scattered
	 * (Fibonacci hashing), not runs of neighbor slots */
	uint64_t v = (uint64_t)(uintptr_t)s * UINT64_C(0x9E3779B97F4A7C15);

	return (size_t)(v >> 40) & (icap - 1);
}

static int intern_id(const char *s)
{
	size_t i;

	if (!nint)
		return 0;
	for (i = iptr_hash(s); itab[i].p; i = (i + 1) & (icap - 1))
		if (itab[i].p == s)
			return itab[i].id;
	return 0;
}

static void iptr_put(const char *s, int id)
{
	size_t i;

	if ((size_t)(nint + 1) * 2 > icap) {
		size_t oc = icap;
		const char *op;
		int oid;
		struct ient *ot = itab;

		icap = icap ? icap * 2 : (size_t)1 << 14;
		itab = calloc(icap, sizeof(*itab));
		if (!itab) {
			fprintf(stderr, "rules: out of memory\n");
			exit(2);
		}
		for (size_t j = 0; j < oc; j++)
			if ((op = ot[j].p)) {
				oid = ot[j].id;
				for (i = iptr_hash(op); itab[i].p; i = (i + 1) & (icap - 1))
					;
				itab[i].p = op;
				itab[i].id = oid;
			}
		free(ot);
	}
	for (i = iptr_hash(s); itab[i].p; i = (i + 1) & (icap - 1))
		;
	itab[i].p = s;
	itab[i].id = id;
	nint++;
}

/* s as a kept statement text when there is one; learning: s kept */
static char *intern(char *s)
{
	void **v = mapslot(&interned, s, 0);
	int was;

	if (v)
		return interned.k[v - interned.v];
	if (interning < 2)
		return s;
	was = use_arena(KEEP);
	v = mapslot(&interned, s, 1);
	*v = (void *)(intptr_t)(nint + 1);
	iptr_put(interned.k[v - interned.v], nint + 1);
	use_arena(was);
	return interned.k[v - interned.v];
}

static struct map pats;

/* the pattern last asked for at an address: the checks pass the same texts
 * again and again; a hit counts only while the text there is still the
 * pattern's own (an address can come to hold another text) */
static struct {
	const char *re;
	struct pat *p;
} pcache[512];

static struct pat *pat(const char *re)
{
	size_t h = ((uintptr_t)re >> 3) & (sizeof(pcache) / sizeof(pcache[0]) - 1);
	struct pat *p;
	char buf[8192], err[512];
	int rc, was;

	if (pcache[h].re == re && !strcmp(pcache[h].p->src, re))
		return pcache[h].p;
	p = mapget(&pats, re);
	if (p) {
		pcache[h].re = re;
		pcache[h].p = p;
		return p;
	}
	if (rx_translate(re, 0, buf, sizeof(buf), err, sizeof(err)) < 0) {
		fprintf(stderr, "rules: %s\n", err);
		exit(2);
	}
	was = use_arena(KEEP);
	p = amalloc(sizeof(*p));
	p->src = sdup(re);
	p->memo = NULL;
	p->memon = 0;
	rc = regcomp(&p->rx, buf, REG_EXTENDED | REG_NOSUB);
	if (rc) {
		regerror(rc, &p->rx, err, sizeof(err));
		fprintf(stderr, "rules: /%s/ (as /%s/): %s\n", re, buf, err);
		exit(2);
	}
	p->litkind = rx_literal(re, p->lit, sizeof(p->lit));
	p->litn = strlen(p->lit);
	mapput(&pats, re, p);
	use_arena(was);
	return p;
}

/* s ~ re: the literal answers when the pattern is no more than that, and
 * rules out most strings before the regular expression machine runs */
static int pmatch(const struct pat *p, const char *s)
{
	size_t n;

	switch (p->litkind) {
	case RX_LIT_ALL:
		return !strcmp(s, p->lit);
	case RX_LIT_START:
		return !strncmp(s, p->lit, p->litn);
	case RX_LIT_END:
		n = strlen(s);
		return n >= p->litn && !memcmp(s + n - p->litn, p->lit, p->litn);
	case RX_LIT_ANY:
		return strstr(s, p->lit) != NULL;
	}
	if (p->litn && !strstr(s, p->lit))
		return 0;
	return regexec(&p->rx, s, 0, NULL, 0) == 0;
}

static int mp_id(struct pat *p, const char *s, int id)
{
	int r;

	if (!id)
		return pmatch(p, s);
	if (id >= p->memon) {
		int n = nint + 1 > 2 * p->memon ? nint + 1 : 2 * p->memon;

		p->memo = xrealloc(p->memo, (size_t)n);
		memset(p->memo + p->memon, 0, (size_t)(n - p->memon));
		p->memon = n;
	}
	if (p->memo[id])
		return p->memo[id] - 1;
	r = pmatch(p, s);
	p->memo[id] = (unsigned char)(r + 1);
	return r;
}

static int mp(struct pat *p, const char *s)
{
	return mp_id(p, s, intern_id(s));
}

static int m(const char *s, const char *re)
{
	return mp(pat(re), s);
}

/* ---- the source files ---- */

struct file {
	int n;		/* lines; -1: not there */
	char **line;	/* line[1..n] */
	int indexed, nd, ne;
	int *defl, *endl;
};

static struct map files;

static void index_defs(struct file *f);

/* the bytes of a file (NULL when it cannot be read); *len their number */
static char *read_bytes(const char *path, size_t *len)
{
	FILE *fp = fopen(path, "rb");
	char *buf = NULL;
	size_t cap = 0, n = 0, k;

	*len = 0;
	if (!fp)
		return NULL;
	for (;;) {
		if (n + 65536 > cap) {
			cap = cap ? cap * 2 : 1u << 20;
			buf = xrealloc(buf, cap);
		}
		k = fread(buf + n, 1, cap - n, fp);
		n += k;
		if (k == 0)
			break;
	}
	fclose(fp);
	*len = n;
	return buf;
}

/* a byte outside tab, newline and space to "~" reads as "?" (tr -c '\11\12\40-\176' '?') */
static int mapped_c(int c)
{
	return c == '\t' || c == '\n' || (c >= 0x20 && c <= 0x7e) ? c : '?';
}

/* f's lines from the bytes as the filter gives them: awk's records, a last
 * line without its newline kept */
static void lines_of(struct file *f, const char *raw, size_t len)
{
	size_t i, start;
	int n = 0;

	for (i = 0; i < len; i++)
		if (raw[i] == '\n')
			n++;
	if (len && raw[len - 1] != '\n')
		n++;
	f->line = amalloc(sizeof(char *) * (size_t)(n + 2));
	n = 0;
	start = 0;
	for (i = 0; i <= len; i++)
		if (i == len || raw[i] == '\n') {
			char *l;

			if (i == len && start == len)
				break;
			l = sndup(raw + start, i - start);
			/* every byte, a NUL one too */
			for (size_t j = 0; j < i - start; j++)
				l[j] = (char)mapped_c((unsigned char)raw[start + j]);
			f->line[++n] = l;
			start = i + 1;
		}
	f->n = n ? n : -1;
	f->indexed = 0;
}

/* rules.awk slurp(): the lines of file (the overlay's copy if it has one),
 * through the filter above; a file of the tree is read once and kept */
static struct file *slurp(const char *name)
{
	struct file *f = mapget(&files, name);
	char *path, *buf;
	size_t len;
	int was;

	if (f)
		return f;
	was = use_arena(KEEP);
	f = amalloc(sizeof(*f));
	memset(f, 0, sizeof(*f));
	mapput(&files, name, f);
	path = cat(src, "/", name, NULL);
	if (overlay && *overlay) {
		char *op = cat(overlay, "/", name, NULL);
		FILE *fp = fopen(op, "r");

		if (fp) {
			fclose(fp);
			path = op;
		}
	}
	buf = read_bytes(path, &len);
	lines_of(f, buf ? buf : "", len);
	free(buf);
	index_defs(f);
	use_arena(was);
	return f;
}

static const char *fline(struct file *f, int i)
{
	return f && i >= 1 && i <= f->n ? f->line[i] : "";
}

/* rules.awk index_defs() */
static void index_defs(struct file *f)
{
	int i, nd = 0, ne = 0;

	f->defl = amalloc(sizeof(int) * (size_t)(f->n + 1));
	f->endl = amalloc(sizeof(int) * (size_t)(f->n + 1));
	for (i = 1; i <= f->n; i++) {
		const char *l = f->line[i];
		size_t k = strlen(l);
		int semi;

		/* l ~ /;[ \t]*$/ */
		while (k && isblank_c((unsigned char)l[k - 1]))
			k--;
		semi = k && l[k - 1] == ';';
		if ((isalpha((unsigned char)l[0]) || l[0] == '_') && !semi &&
		    !(l[0] == '#' || (l[0] == '/' && l[1] == '*') || (l[0] == ' ' && l[1] == '*')))
			f->defl[++nd] = i;
		if (l[0] == '}')
			f->endl[++ne] = i;
	}
	f->nd = nd;
	f->ne = ne;
	f->indexed = 1;
}

/* select(): body[1..nbody], bline[] */
static char **body;
static int *bline, nbody, bodycap;

static void body_add(const char *l, int i)
{
	if (nbody + 2 > bodycap) {
		bodycap = bodycap ? bodycap * 2 : 4096;
		body = xrealloc(body, sizeof(char *) * (size_t)bodycap);
		bline = xrealloc(bline, sizeof(int) * (size_t)bodycap);
	}
	body[++nbody] = (char *)l;
	bline[nbody] = i;
}

static int isword(int c)
{
	return isalnum(c) || c == '_';
}

/* l ~ "(^|[^A-Za-z0-9_])" fn "[ \t]*\\(" for a plain fn */
static int names_fn(const char *l, const char *fn)
{
	size_t n = strlen(fn);
	const char *p = l;

	while ((p = strstr(p, fn))) {
		const char *q = p + n;

		if (p == l || !isword((unsigned char)p[-1])) {
			while (isblank_c((unsigned char)*q))
				q++;
			if (*q == '(')
				return 1;
		}
		p++;
	}
	return 0;
}

static int plainname(const char *s)
{
	if (!*s)
		return 0;
	for (; *s; s++)
		if (!isword((unsigned char)*s))
			return 0;
	return 1;
}

static const char *select_fn_do(const char *file, const char *fn)
{
	struct file *f;
	int i, n, d, e, last, j;

	nbody = 0;
	f = slurp(file);
	if (f->n < 0)
		return cat("file ", file, " not found", NULL);
	n = f->n;
	if (!*fn) {
		for (i = 1; i <= n; i++)
			body_add(f->line[i], i);
		return nbody ? "" : cat("no definition of ", fn, "() in ", file, NULL);
	}
	if (!f->indexed)
		index_defs(f);
	e = 1;
	last = 0;
	for (d = 1; d <= f->nd; d++) {
		const char *l;

		i = f->defl[d];
		if (i <= last)
			continue;
		l = f->line[i];
		if (plainname(fn)) {
			if (!names_fn(l, fn))
				continue;
		} else if (!m(l, cat("(^|[^A-Za-z0-9_])", fn, "[ \t]*\\(", NULL)))
			continue;
		while (e <= f->ne && f->endl[e] <= i)
			e++;
		last = e <= f->ne ? f->endl[e] : n;
		for (j = i; j <= last; j++)
			body_add(f->line[j], j);
	}
	return nbody ? "" : cat("no definition of ", fn, "() in ", file, NULL);
}

/* what select_fn_do() gave in this pass (mutant mode: interning): the
 * lines of the file do not change in a pass, so neither does the answer */
struct sel {
	const char *err;
	int n;
	char **body;
	int *bline;
};

static struct map selmemo;

static const char *select_fn(const char *file, const char *fn)
{
	const char *key;
	struct sel *c;
	void **v;

	if (!interning)
		return select_fn_do(file, fn);
	key = cat(file, "\034", fn, NULL);
	if ((v = mapslot(&selmemo, key, 0))) {
		c = *v;
		nbody = 0;
		for (int i = 1; i <= c->n; i++)
			body_add(c->body[i], c->bline[i]);
		return c->err;
	}
	c = amalloc(sizeof(*c));
	c->err = select_fn_do(file, fn);
	c->n = nbody;
	c->body = amalloc(sizeof(char *) * (size_t)(nbody + 1));
	c->bline = amalloc(sizeof(int) * (size_t)(nbody + 1));
	memcpy(c->body, body, sizeof(char *) * (size_t)(nbody + 1));
	memcpy(c->bline, bline, sizeof(int) * (size_t)(nbody + 1));
	mapput(&selmemo, key, c);
	return c->err;
}

/* ---- text helpers of the parse ---- */

/* bare(): the insides of string and character literals made "_" */
static char *bare(const char *s)
{
	char *t;
	size_t i, n;

	if (!strchr(s, '"') && !strchr(s, '\''))
		return (char *)s;
	n = strlen(s);
	t = sndup(s, n);
	for (i = 0; i < n; i++) {
		char q = t[i];
		size_t j;

		if (q != '"' && q != '\'')
			continue;
		/* "([^"\\]|\\.)*" from here: the end, or none */
		for (j = i + 1; j < n; j++) {
			if (s[j] == q)
				break;
			if (s[j] == '\\') {
				if (j + 1 >= n) {
					j = n;
					break;
				}
				j++;
			}
		}
		if (j >= n)
			continue;
		memset(t + i + 1, '_', j - i - 1);
		i = j;
	}
	return t;
}

static int count_c(const char *s, size_t n, int c)
{
	int k = 0;
	size_t i;

	for (i = 0; i < n; i++)
		k += s[i] == c;
	return k;
}

static int parens(const char *s)
{
	const char *t = bare(s);
	size_t n = strlen(t);

	return count_c(t, n, '(') - count_c(t, n, ')');
}

/* closing(): the position of the ")" that closes the first "(", 0 if none */
static long closing(const char *s)
{
	const char *b = bare(s);
	long a = 0, c = 0, i;

	for (i = 0; b[i]; i++) {
		if (b[i] == '(')
			a++;
		else if (b[i] == ')') {
			c++;
			if (a && a == c)
				return i + 1;
		}
	}
	return 0;
}

/* topsemi(): the first ";" of t (bare) with every parenthesis closed, 0 if none */
static long topsemi(const char *t)
{
	long a = 0, c = 0, i;

	for (i = 0; t[i]; i++) {
		if (t[i] == '(')
			a++;
		else if (t[i] == ')')
			c++;
		else if (t[i] == ';' && a <= c)
			return i + 1;
	}
	return 0;
}

static int incom;

/* uncomment(): l without its comments; incom carries an open comment */
static char *uncomment_do(const char *l)
{
	char *out = "";

	while (*l) {
		const char *b;
		long p, q;

		if (incom) {
			const char *e = strstr(l, "*/");

			if (!e)
				return out;
			l = e + 2;
			incom = 0;
			out = cat(out, " ", NULL);
			continue;
		}
		b = bare(l);
		p = aindex(b, "/*");
		q = aindex(b, "//");
		if (q && (!p || q < p))
			return cat(out, substr(l, 1, q - 1), NULL);
		if (!p)
			return cat(out, l, NULL);
		out = cat(out, substr(l, 1, p - 1), NULL);
		l = l + p + 1;
		incom = 1;
	}
	return out;
}

/* uncomment_do() of a line of an unmutated file, kept when learning
 * (interning 2), looked up after (1): by the line's address and incom */
struct ucent {
	const char *l;
	char *out[2];
	signed char inc[2];	/* incom after it, -1: not known */
};

static struct ucent *uctab;
static size_t uccap, ucn;

static struct ucent *uc_find(const char *l, int add)
{
	uint64_t h0 = (uint64_t)(uintptr_t)l * UINT64_C(0x9E3779B97F4A7C15);
	size_t i;

	if (add && (ucn + 1) * 2 > uccap) {
		struct ucent *ot = uctab;
		size_t oc = uccap;

		uccap = uccap ? uccap * 2 : (size_t)1 << 15;
		uctab = calloc(uccap, sizeof(*uctab));
		if (!uctab) {
			fprintf(stderr, "rules: out of memory\n");
			exit(2);
		}
		for (size_t j = 0; j < oc; j++)
			if (ot[j].l) {
				uint64_t h = (uint64_t)(uintptr_t)ot[j].l * UINT64_C(0x9E3779B97F4A7C15);

				for (i = (size_t)(h >> 40) & (uccap - 1); uctab[i].l; i = (i + 1) & (uccap - 1))
					;
				uctab[i] = ot[j];
			}
		free(ot);
	}
	if (!uccap)
		return NULL;
	for (i = (size_t)(h0 >> 40) & (uccap - 1); uctab[i].l; i = (i + 1) & (uccap - 1))
		if (uctab[i].l == l)
			return &uctab[i];
	if (!add)
		return NULL;
	uctab[i].l = l;
	uctab[i].inc[0] = uctab[i].inc[1] = -1;
	ucn++;
	return &uctab[i];
}

static char *uncomment(const char *l)
{
	struct ucent *e;
	int in = incom, was;
	char *out;

	if (!interning)
		return uncomment_do(l);
	e = uc_find(l, 0);
	if (e && e->inc[in] >= 0) {
		incom = e->inc[in];
		return e->out[in];
	}
	out = uncomment_do(l);
	if (interning < 2)
		return out;
	e = uc_find(l, 1);
	was = use_arena(KEEP);
	e->out[in] = sdup(out);
	use_arena(was);
	e->inc[in] = (signed char)incom;
	return e->out[in];
}

/* ---- the statements ---- */

static char **st, **scond;
static int *sfirst, *slast, *sdepth, *sblk, *fnb;
static int *sid;	/* the id of the kept text st[k] is, 0 for none (intern()) */
/* the cache entry the slots 1..nst hold (save(), restore()); NULL once a
 * parse writes them */
static const struct cache *loaded;
static int nst, scap;

static void st_room(int k)
{
	int old = scap, i;

	if (k < scap)
		return;
	scap = k + 1 > 2 * scap ? k + 1 : 2 * scap;
	st = xrealloc(st, sizeof(char *) * (size_t)scap);
	scond = xrealloc(scond, sizeof(char *) * (size_t)scap);
	sfirst = xrealloc(sfirst, sizeof(int) * (size_t)scap);
	slast = xrealloc(slast, sizeof(int) * (size_t)scap);
	sdepth = xrealloc(sdepth, sizeof(int) * (size_t)scap);
	sblk = xrealloc(sblk, sizeof(int) * (size_t)scap);
	fnb = xrealloc(fnb, sizeof(int) * (size_t)scap);
	sid = xrealloc(sid, sizeof(int) * (size_t)scap);
	for (i = old; i < scap; i++) {
		st[i] = "";
		scond[i] = "";
		sfirst[i] = slast[i] = UNSET;
		sdepth[i] = sblk[i] = fnb[i] = sid[i] = 0;
	}
}

/* the highest slot written since the last st_reset(); the reads of a slot
 * past the statements of the code loaded (what an earlier load left there) */
static int st_hw, stale_reads;

/* the slots as a new process has them: never written */
static void st_reset(void)
{
	loaded = NULL;
	for (int i = 0; i <= st_hw + 1 && i < scap; i++) {
		st[i] = "";
		scond[i] = "";
		sfirst[i] = slast[i] = UNSET;
		sdepth[i] = sblk[i] = fnb[i] = sid[i] = 0;
	}
	st_hw = 0;
}

static int slot(int k)
{
	if (k > nst)
		stale_reads++;
	return k >= 0 && k < scap;
}

/* the reads of a slot: one never written is "" (or 0), as in awk */
#define ST(k) (slot(k) ? st[k] : "")
#define SCOND(k) (slot(k) ? scond[k] : "")
#define SFIRST(k) (slot(k) ? sfirst[k] : UNSET)
#define SLAST(k) (slot(k) ? slast[k] : UNSET)
#define SDEPTH(k) (slot(k) ? sdepth[k] : 0)
#define SBLK(k) (slot(k) ? sblk[k] : 0)
#define FNB(k) (slot(k) ? fnb[k] : 0)

/* the pattern of re, looked up (and compiled) on its first use */
#define LAZY(q, re) ((q) ? (q) : ((q) = pat(re)))

/* st[k] ~ p, by the id of its kept text when it has one */
static int mk(struct pat *p, int k)
{
	return slot(k) ? mp_id(p, st[k], sid[k]) : mp(p, "");
}
/* a line number as a number (unset: 0) */
#define NUM(v) ((v) == UNSET ? 0 : (v))

/* the blocks: ids from 1 for the whole run, as rules.awk's nblk */
static int *bparent, *bopen, nblk, bcap;

static void blk_room(int k)
{
	int old = bcap, i;

	if (k < bcap)
		return;
	bcap = k + 1 > 2 * bcap ? k + 1 : 2 * bcap;
	bparent = xrealloc(bparent, sizeof(int) * (size_t)bcap);
	bopen = xrealloc(bopen, sizeof(int) * (size_t)bcap);
	for (i = old; i < bcap; i++)
		bparent[i] = bopen[i] = 0;
}

#define BPARENT(b) ((b) > 0 && (b) < bcap ? bparent[b] : 0)
#define BOPEN(b) ((b) > 0 && (b) < bcap ? bopen[b] : 0)

/* the block stack (rules.awk bstack, a list of ids) */
struct stack {
	int *v;
	int n, cap;
};

static struct stack bstack;

static void stk_push(struct stack *s, int v)
{
	if (s->n + 1 > s->cap) {
		s->cap = s->cap ? s->cap * 2 : 16;
		s->v = xrealloc(s->v, sizeof(int) * (size_t)s->cap);
	}
	s->v[s->n++] = v;
}

static void stk_copy(struct stack *d, const struct stack *s)
{
	d->n = 0;
	for (int i = 0; i < s->n; i++)
		stk_push(d, s->v[i]);
}

static int btop(void)
{
	return bstack.n ? bstack.v[bstack.n - 1] : 0;
}

static void bpush(int k)
{
	nblk++;
	blk_room(nblk);
	bparent[nblk] = btop();
	bopen[nblk] = k;
	stk_push(&bstack, nblk);
}

static void bpop(void)
{
	if (bstack.n > 1)
		bstack.n--;
}

static int encloses(int a, int b)
{
	while (b) {
		if (b == a)
			return 1;
		b = BPARENT(b);
	}
	return 0;
}

/* the #if stack */
enum { F_SKIP = 1, F_ZERO, F_ONE, F_COND };

struct fent {
	int type, dead, felse, depth, depth1;
	struct stack stack, stack1;
	char *acc, *acc1, *cond, *not;
};

static struct fent *fs;
static int nif, fcap;

static void f_room(int k)
{
	int old = fcap;

	if (k < fcap)
		return;
	fcap = k + 1 > 2 * fcap ? k + 1 : 2 * fcap;
	fs = xrealloc(fs, sizeof(*fs) * (size_t)fcap);
	memset(fs + old, 0, sizeof(*fs) * (size_t)(fcap - old));
	for (int i = old; i < fcap; i++)
		fs[i].acc = fs[i].acc1 = fs[i].cond = fs[i].not = "";
}

static char *curcond(void)
{
	char *c = "";

	for (int i = 1; i <= nif; i++)
		if (fs[i].type == F_COND)
			c = *c ? cat(c, " @@ ", fs[i].cond, NULL) : fs[i].cond;
	return c;
}

static int condin(const char *a, const char *b)
{
	size_t n = strlen(a);

	return !*a || !strcmp(a, b) || (!strncmp(b, a, n) && !strncmp(b + n, " @@ ", 4));
}

/* ---- the module's build ---- */

static struct map known, under;
static int known_loaded;
static char **kernel_v;
static int nkernels;

static void load_known(void)
{
	const char *f = getenv("KNOWN");
	FILE *fp;
	char *line = NULL;
	size_t cap = 0;
	ssize_t len;
	int n = 0, pipe = 0;

	known_loaded = 1;
	if (f && *f)
		fp = fopen(f, "r");
	else {
		fp = popen(cat("sh known.sh ", src, NULL), "r");
		pipe = 1;
	}
	if (fp) {
		while ((len = getline(&line, &cap, fp)) >= 0) {
			if (len && line[len - 1] == '\n')
				line[--len] = 0;
			mapput(&known, line, (void *)1);
			n++;
		}
		if (pipe)
			pclose(fp);
		else
			fclose(fp);
	}
	free(line);
	if (!n) {
		fflush(outf);
		fprintf(stderr, "rules.awk: no configuration symbols for %s (known.sh needs the driver's tree; or set KNOWN)\n", src);
		exit(2);
	}
}

/* awk's split(s, a, " "): the fields between runs of blanks and newlines */
static int splitws(const char *s, char ***out)
{
	int n = 0, cap = 8;
	char **v = amalloc(sizeof(char *) * (size_t)(cap + 1));

	for (;;) {
		const char *b;

		while (*s == ' ' || *s == '\t' || *s == '\n')
			s++;
		if (!*s)
			break;
		b = s;
		while (*s && *s != ' ' && *s != '\t' && *s != '\n')
			s++;
		if (n + 2 > cap) {
			char **w = amalloc(sizeof(char *) * (size_t)(2 * cap + 1));

			memcpy(w, v, sizeof(char *) * (size_t)(n + 1));
			v = w;
			cap *= 2;
		}
		v[++n] = sndup(b, (size_t)(s - b));
	}
	*out = v;
	return n;
}

/* awk's split(s, a, sep) for a literal separator (one character, or a
 * regular expression that is a fixed text, as " @@ " and "."): a[1..n] */
static int splitlit(const char *s, const char *sep, char ***out)
{
	int n = 0, cap = 8;
	char **v = amalloc(sizeof(char *) * (size_t)(cap + 1));
	size_t k = strlen(sep);

	if (!*s) {
		*out = v;
		return 0;
	}
	for (;;) {
		const char *p = strstr(s, sep);
		const char *e = p ? p : s + strlen(s);

		if (n + 2 > cap) {
			char **w = amalloc(sizeof(char *) * (size_t)(2 * cap + 1));

			memcpy(w, v, sizeof(char *) * (size_t)(n + 1));
			v = w;
			cap *= 2;
		}
		v[++n] = sndup(s, (size_t)(e - s));
		if (!p)
			break;
		s = p + k;
	}
	*out = v;
	return n;
}

static double kver(const char *v)
{
	char **a;
	int n = splitlit(v, ".", &a);

	return str2num(n >= 1 ? a[1] : "") * 65536 + str2num(n >= 2 ? a[2] : "") * 256 + str2num(n >= 3 ? a[3] : "");
}

/* awk's match(t, re): RSTART (1-based, 0 none) and RLENGTH, leftmost-longest */
static struct map fixedpats;

static regex_t *fixed(const char *re)
{
	struct pat *p = mapget(&fixedpats, re);
	int rc, was;

	if (p)
		return &p->rx;
	was = use_arena(KEEP);
	p = amalloc(sizeof(*p));
	p->src = sdup(re);
	rc = regcomp(&p->rx, re, REG_EXTENDED);
	if (rc) {
		fprintf(stderr, "rules: internal pattern /%s/ does not compile\n", re);
		exit(2);
	}
	mapput(&fixedpats, re, p);
	use_arena(was);
	return &p->rx;
}

static long RSTART, RLENGTH;

static long amatch(const char *t, const char *re)
{
	regmatch_t mt[1];

	if (regexec(fixed(re), t, 1, mt, 0)) {
		RSTART = 0;
		RLENGTH = -1;
		return 0;
	}
	RSTART = (long)mt[0].rm_so + 1;
	RLENGTH = (long)(mt[0].rm_eo - mt[0].rm_so);
	return RSTART;
}

/* awk's sub(re, repl, t) (repl holds no "&"): 1 when replaced */
static int asub(const char *re, const char *repl, char **t)
{
	if (!amatch(*t, re))
		return 0;
	*t = cat(substr(*t, 1, RSTART - 1), repl, substr(*t, RSTART + RLENGTH, -1), NULL);
	return 1;
}

/* awk's gsub(re, repl, t) for a pattern that never matches the empty string */
static void agsub(const char *re, const char *repl, char **t)
{
	char *out = "";
	const char *s = *t;
	regmatch_t mt[1];
	int eflags = 0;

	while (*s && !regexec(fixed(re), s, 1, mt, eflags)) {
		out = cat(out, sndup(s, (size_t)mt[0].rm_so), repl, NULL);
		s += mt[0].rm_eo;
		eflags = REG_NOTBOL;
	}
	*t = cat(out, s, NULL);
}

static char *gensub_or(char *mm, const char *v)
{
	asub("[01][|][|][01]", v, &mm);
	return mm;
}

/* cond_false_on(): the condition e false for kernel kv */
static int cond_false_on(const char *e, const char *kv)
{
	char *t = (char *)e, *s, *v, **a;
	char *mm;
	int n, p;

	n = splitlit(kv, ".", &a);
	mm = cat(n >= 1 ? a[1] : "", ".", n >= 2 ? a[2] : "", NULL);
	agsub("LINUX_VERSION_CODE", num2str(kver(kv)), &t);
	while (amatch(t, "KERNEL_VERSION *[(] *[0-9]+ *, *[0-9]+ *, *[0-9]+ *[)]")) {
		long rs = RSTART, rl = RLENGTH;
		char **f;

		s = substr(t, rs, rl);
		agsub("[^0-9,]", "", &s);
		n = splitlit(s, ",", &f);
		t = cat(substr(t, 1, rs - 1),
			num2str(str2num(n >= 1 ? f[1] : "") * 65536 + str2num(n >= 2 ? f[2] : "") * 256 + str2num(n >= 3 ? f[3] : "")),
			substr(t, rs + rl, -1), NULL);
	}
	while (amatch(t, "[0-9]+ *(<=|>=|==|!=|<|>) *[0-9]+")) {
		long rs = RSTART, rl = RLENGTH;
		double x, y;
		int r;

		s = substr(t, rs, rl);
		amatch(s, "<=|>=|==|!=|<|>");
		v = substr(s, RSTART, RLENGTH);
		x = str2num(substr(s, 1, RSTART - 1));
		y = str2num(substr(s, RSTART + RLENGTH, -1));
		r = !strcmp(v, "<") ? x < y : !strcmp(v, ">") ? x > y : !strcmp(v, "<=") ? x <= y :
		    !strcmp(v, ">=") ? x >= y : !strcmp(v, "==") ? x == y : x != y;
		t = cat(substr(t, 1, rs - 1), r ? "1" : "0", substr(t, rs + rl, -1), NULL);
	}
	while (amatch(t, "defined *[(] *CONFIG_[A-Za-z0-9_]+ *[)]|defined +CONFIG_[A-Za-z0-9_]+|CONFIG_[A-Za-z0-9_]+")) {
		long rs = RSTART, rl = RLENGTH;
		const char *val;

		s = substr(t, rs, rl);
		asub("^defined *[(]? *", "", &s);
		asub(" *[)]$", "", &s);
		if (maphas(&under, s))
			val = mapget(&under, s);
		else
			val = maphas(&known, s) || maphas(&known, cat(s, "@", mm, NULL)) ? "1" : "0";
		t = cat(substr(t, 1, rs - 1), val, substr(t, rs + rl, -1), NULL);
	}
	while (amatch(t, "[A-Za-z_][A-Za-z0-9_]*")) {
		long rs = RSTART, rl = RLENGTH;

		s = substr(t, rs, rl);
		if (!maphas(&under, s))
			return 0;
		t = cat(substr(t, 1, rs - 1), (char *)mapget(&under, s), substr(t, rs + rl, -1), NULL);
	}
	agsub("[ \t]", "", &t);
	if (amatch(t, "[A-Za-z_]") || !*t)
		return 0;
	for (p = 0; p < 100; p++) {
		if (!strcmp(t, "0") || !strcmp(t, "1"))
			return !strcmp(t, "0");
		if (asub("!0", "1", &t) || asub("!1", "0", &t) || asub("[(]0[)]", "0", &t) || asub("[(]1[)]", "1", &t))
			continue;
		if (asub("1&&1", "1", &t) || asub("[01]&&0|0&&[01]", "0", &t))
			continue;
		if (amatch(t, "(^|[^&])1[|][|][01]([^&]|$)|(^|[^&])[01][|][|]1([^&]|$)")) {
			long rs = RSTART, rl = RLENGTH;

			t = cat(substr(t, 1, rs - 1), gensub_or(substr(t, rs, rl), "1"), substr(t, rs + rl, -1), NULL);
			continue;
		}
		if (amatch(t, "(^|[^&])0[|][|]0([^&]|$)")) {
			long rs = RSTART, rl = RLENGTH;

			t = cat(substr(t, 1, rs - 1), gensub_or(substr(t, rs, rl), "0"), substr(t, rs + rl, -1), NULL);
			continue;
		}
		return 0;
	}
	return 0;
}

/* the answers of cond_false() so far, for the "under" of the code loaded */
static struct map condmemo;
static char *under_sig = "";

static int cond_false(const char *e)
{
	char *key;
	void *v;
	int r = 0;

	if (!known_loaded)
		load_known();
	key = cat(under_sig, "\002", e, NULL);
	v = mapget(&condmemo, key);
	if (v)
		return v == (void *)2;
	for (int i = 1; i <= nkernels; i++)
		if (cond_false_on(e, kernel_v[i])) {
			r = 1;
			break;
		}
	{
		int was = use_arena(KEEP);

		mapput(&condmemo, key, (void *)(intptr_t)(r ? 2 : 1));
		use_arena(was);
	}
	return r;
}

/* ---- the parse ---- */

static int depth, rootb;
static char *acc;
static size_t acclen, acccap;

static void acc_set(const char *s)
{
	size_t n = strlen(s);

	if (n + 1 > acccap) {
		acccap = n + 1 > 2 * acccap ? n + 1 : 2 * acccap;
		acc = xrealloc(acc, acccap);
	}
	memmove(acc, s, n + 1);
	acclen = n;
}

static void acc_append(const char *a, const char *b)
{
	size_t na = strlen(a), nb = strlen(b);

	if (acclen + na + nb + 1 > acccap) {
		acccap = acclen + na + nb + 1 > 2 * acccap ? acclen + na + nb + 1 : 2 * acccap;
		acc = xrealloc(acc, acccap);
	}
	memcpy(acc + acclen, a, na);
	memcpy(acc + acclen + na, b, nb);
	acclen += na + nb;
	acc[acclen] = 0;
}

/* acc = substr(acc, p) (1-based) */
static void acc_from(long p)
{
	if (p < 1)
		p = 1;
	if ((size_t)(p - 1) >= acclen) {
		acclen = 0;
		acc[0] = 0;
		return;
	}
	memmove(acc, acc + p - 1, acclen - (size_t)(p - 1) + 1);
	acclen -= (size_t)(p - 1);
}

static void acc_lstrip(void)
{
	size_t i = 0;

	while (i < acclen && isblank_c((unsigned char)acc[i]))
		i++;
	if (i)
		acc_from((long)i + 1);
}

static int dead(void)
{
	for (int i = 1; i <= nif; i++)
		if (fs[i].dead)
			return 1;
	return 0;
}

static void emit(const char *s0, int first, int last)
{
	size_t n = strlen(s0), i, k = 0;
	char *s = amalloc(n + 1);
	const char *t;
	int lead, opens, closes, j;

	/* gsub(/[ \t]+/, " ", s); sub(/^ /, "", s); sub(/ $/, "", s) */
	for (i = 0; i < n; i++) {
		if (isblank_c((unsigned char)s0[i])) {
			while (i + 1 < n && isblank_c((unsigned char)s0[i + 1]))
				i++;
			s[k++] = ' ';
		} else
			s[k++] = s0[i];
	}
	s[k] = 0;
	if (k && s[0] == ' ') {
		memmove(s, s + 1, k);
		k--;
	}
	if (k && s[k - 1] == ' ')
		s[--k] = 0;
	if (!k)
		return;
	if (interning)
		s = intern(s);
	nst++;
	loaded = NULL;
	st_room(nst + 2);
	if (nst > st_hw)
		st_hw = nst;
	st[nst] = s;
	sid[nst] = interning ? intern_id(s) : 0;
	sfirst[nst] = first;
	slast[nst] = last;
	sdepth[nst] = depth;
	scond[nst] = curcond();
	t = bare(s);
	lead = 0;
	while (t[lead] == '}')
		lead++;
	n = strlen(t);
	opens = count_c(t, n, '{');
	closes = count_c(t, n, '}') - lead;
	for (j = 0; j < lead; j++)
		bpop();
	sblk[nst] = btop();
	if (opens > closes)
		for (j = 0; j < opens - closes; j++)
			bpush(nst);
	else
		for (j = 0; j < closes - opens; j++)
			bpop();
	depth += opens - closes - lead;
}

/* acc ~ /^\} *while *\(/ */
static int re_dowhile(const char *s)
{
	if (*s++ != '}')
		return 0;
	while (*s == ' ')
		s++;
	if (strncmp(s, "while", 5))
		return 0;
	s += 5;
	while (*s == ' ')
		s++;
	return *s == '(';
}

/* s at a keyword of /(if|while|for|switch) ?\(/ (keys: the keywords allowed) */
static int kw_paren(const char *s, const char *const *keys)
{
	for (; *keys; keys++) {
		size_t n = strlen(*keys);

		if (!strncmp(s, *keys, n)) {
			const char *p = s + n;

			if (*p == ' ')
				p++;
			if (*p == '(')
				return 1;
		}
	}
	return 0;
}

/* s ~ /^(\} )?(else )?(<keys>) ?\(/ */
static int re_header_keys(const char *s, const char *const *keys)
{
	const char *p[4];
	int n = 0;

	p[n++] = s;
	if (s[0] == '}' && s[1] == ' ')
		p[n++] = s + 2;
	for (int i = 0, m0 = n; i < m0; i++)
		if (!strncmp(p[i], "else ", 5))
			p[n++] = p[i] + 5;
	for (int i = 0; i < n; i++)
		if (kw_paren(p[i], keys))
			return 1;
	return 0;
}

static const char *const kw_iwfs[] = { "if", "while", "for", "switch", NULL };
static const char *const kw_if[] = { "if", NULL };

/* /^[A-Za-z_][A-Za-z0-9_]*:$/ */
static int re_label(const char *s)
{
	if (!(isalpha((unsigned char)*s) || *s == '_'))
		return 0;
	s++;
	while (isword((unsigned char)*s))
		s++;
	return s[0] == ':' && !s[1];
}

static int flush(int first, int last)
{
	while (acclen) {
		long p;
		const char *t;

		acc_lstrip();
		if (re_dowhile(acc)) {
			p = topsemi(bare(acc));
			if (!p)
				return 0;
			emit(substr(acc, 1, p), first, last);
			acc_from(p + 1);
			continue;
		}
		if (re_header_keys(acc, kw_iwfs)) {
			char *rest;

			p = closing(acc);
			if (!p)
				return 0;
			rest = substr(acc, p + 1, -1);
			while (isblank_c((unsigned char)*rest))
				rest++;
			if (*rest == '{') {
				emit(cat(substr(acc, 1, p), " {", NULL), first, last);
				rest++;
			} else
				emit(substr(acc, 1, p), first, last);
			acc_set(rest);
			continue;
		}
		{
			const char *a = acc;
			int exact, blank;

			/* acc ~ /^(\} )?else( \{)?$/ || acc ~ /^(\} )?else[ \t]/ */
			if (a[0] == '}' && a[1] == ' ' && !strncmp(a + 2, "else", 4))
				a += 2;
			exact = !strncmp(a, "else", 4) && (!a[4] || !strcmp(a + 4, " {"));
			blank = !strncmp(a, "else", 4) && isblank_c((unsigned char)a[4]);
			if (!exact && !blank && a != acc) {
				/* "} else" failed: "else" alone at the start */
				a = acc;
				exact = !strncmp(a, "else", 4) && (!a[4] || !strcmp(a + 4, " {"));
				blank = !strncmp(a, "else", 4) && isblank_c((unsigned char)a[4]);
			}
			if (exact || blank) {
				char *tx = strstr(acc, "else {") ? "else {" : "else";

				if (acc[0] == '}')
					tx = cat("} ", tx, NULL);
				emit(tx, first, last);
				p = aindex(acc, "else") + 4;
				acc_from(p);
				if (acc[0] == ' ' && acc[1] == '{')
					acc_from(3);
				else if (acc[0] == '{')
					acc_from(2);
				continue;
			}
		}
		if (re_label(acc) || (!strncmp(acc, "case ", 5) && acclen >= 6 && acc[acclen - 1] == ':') ||
		    !strcmp(acc, "default:") || acc[0] == '{' || acc[0] == '}') {
			if ((acc[0] == '{' || acc[0] == '}') && acclen > 1) {
				/* acc !~ /^\}[ \t]*(;|while|else)/ */
				const char *q = acc + 1;
				int tail = 0;

				if (acc[0] == '}') {
					while (isblank_c((unsigned char)*q))
						q++;
					tail = *q == ';' || !strncmp(q, "while", 5) || !strncmp(q, "else", 4);
				}
				if (!tail) {
					emit(substr(acc, 1, 1), first, last);
					acc_from(2);
					continue;
				}
			}
			emit(acc, first, last);
			acc_set("");
			return 1;
		}
		t = bare(acc);
		p = topsemi(t);
		if (p) {
			emit(substr(acc, 1, p), first, last);
			acc_from(p + 1);
			continue;
		}
		{
			/* acc ~ /[{}][ \t]*$/ && parens(acc) == 0 */
			size_t k = acclen;

			while (k && isblank_c((unsigned char)acc[k - 1]))
				k--;
			if (k && (acc[k - 1] == '{' || acc[k - 1] == '}') && parens(acc) == 0) {
				emit(acc, first, last);
				acc_set("");
				return 1;
			}
		}
		return 0;
	}
	return 1;
}

/* e ~ /^\(? *<d> *\)?$/ */
static int re_const(const char *e, int d)
{
	if (*e == '(')
		e++;
	while (*e == ' ')
		e++;
	if (*e++ != d)
		return 0;
	while (*e == ' ')
		e++;
	if (*e == ')')
		e++;
	return !*e;
}

static void directive(const char *d0, int first)
{
	const char *d = d0;
	char *w, *e;
	size_t k, n;

	while (isblank_c((unsigned char)*d))
		d++;
	d++;	/* the "#" */
	while (isblank_c((unsigned char)*d))
		d++;
	k = strcspn(d, " \t(");
	w = sndup(d, k);
	/* e: the rest, trimmed, blanks squeezed */
	{
		const char *r = d + k;
		size_t i, j = 0;

		while (isblank_c((unsigned char)*r))
			r++;
		n = strlen(r);
		while (n && isblank_c((unsigned char)r[n - 1]))
			n--;
		e = amalloc(n + 1);
		for (i = 0; i < n; i++) {
			if (isblank_c((unsigned char)r[i])) {
				while (i + 1 < n && isblank_c((unsigned char)r[i + 1]))
					i++;
				e[j++] = ' ';
			} else
				e[j++] = r[i];
		}
		e[j] = 0;
	}
	if (!strcmp(w, "if") || !strcmp(w, "ifdef") || !strcmp(w, "ifndef")) {
		int was_dead = dead();
		struct fent *f;

		nif++;
		f_room(nif);
		f = &fs[nif];
		f->felse = 0;
		f->depth = depth;
		stk_copy(&f->stack, &bstack);
		f->acc = sdup(acc);
		if (was_dead) {
			f->type = F_SKIP;
			f->dead = 1;
		} else if (!strcmp(w, "if") && re_const(e, '0')) {
			f->type = F_ZERO;
			f->dead = 1;
		} else if (!strcmp(w, "if") && re_const(e, '1')) {
			f->type = F_ONE;
			f->dead = 0;
		} else {
			f->type = F_COND;
			f->dead = 0;
			f->cond = !strcmp(w, "ifndef") ? cat("!", e, NULL) : e;
		}
		f->not = f->type == F_COND ? cat("!(", f->cond, ")", NULL) : "";
		return;
	}
	if (!nif && (!strcmp(w, "else") || !strcmp(w, "elif") || !strcmp(w, "endif")))
		return;
	if (!strcmp(w, "else") || !strcmp(w, "elif")) {
		struct fent *f = &fs[nif];

		if (f->type == F_SKIP)
			return;
		if (!f->felse) {
			f->depth1 = depth;
			stk_copy(&f->stack1, &bstack);
			f->acc1 = sdup(acc);
		}
		f->felse = 1;
		depth = f->depth;
		stk_copy(&bstack, &f->stack);
		if (f->type == F_COND)
			acc_set(f->acc);
		if (f->type == F_ZERO) {
			f->dead = 0;
			if (!strcmp(w, "elif")) {
				f->type = F_COND;
				f->cond = e;
				f->not = cat("!(", e, ")", NULL);
			}
		} else if (f->type == F_ONE)
			f->dead = 1;
		else if (!strcmp(w, "elif")) {
			f->cond = cat(f->not, " @@ ", e, NULL);
			f->not = cat(f->not, " @@ !(", e, ")", NULL);
		} else
			f->cond = f->not;
		return;
	}
	if (!strcmp(w, "endif")) {
		struct fent *f = &fs[nif];

		if (f->type == F_COND && f->felse) {
			depth = f->depth1;
			stk_copy(&bstack, &f->stack1);
			acc_set(f->acc1);
		}
		nif--;
		return;
	}
	if (!dead() && allblank(acc))
		emit(cat("#", w, *e ? " " : "", e, NULL), first, first);
}

/* d ~ /\\[ \t]*$/: the position of that backslash (0-based), -1 if none */
static long trailing_bs(const char *d)
{
	long n = (long)strlen(d);

	while (n && isblank_c((unsigned char)d[n - 1]))
		n--;
	return n && d[n - 1] == '\\' ? n - 1 : -1;
}

static void parse(void)
{
	int i, first = 0;

	nst = 0;
	depth = 0;
	acc_set("");
	incom = 0;
	nif = 0;
	nblk++;
	blk_room(nblk);
	bparent[nblk] = 0;
	bopen[nblk] = 0;
	bstack.n = 0;
	stk_push(&bstack, nblk);
	rootb = nblk;
	for (i = 1; i <= nbody; i++) {
		char *l = uncomment(body[i]);
		const char *q = l;

		while (isblank_c((unsigned char)*q))
			q++;
		if (*q == '#') {
			char *d = l;
			long b;

			while ((b = trailing_bs(d)) >= 0 && i < nbody) {
				d = cat(sndup(d, (size_t)b), " ", NULL);
				d = cat(d, uncomment(body[++i]), NULL);
			}
			directive(d, bline[i]);
			continue;
		}
		if (dead() || allblank(l))
			continue;
		if (allblank(acc))
			first = bline[i];
		acc_append(" ", l);
		if (flush(first, bline[i]))
			first = 0;
	}
	if (!allblank(acc))
		emit(acc, first, bline[nbody]);
	for (i = 1; i <= nst; i++) {
		int b = sblk[i];

		while (b && BPARENT(b) && BPARENT(b) != rootb)
			b = BPARENT(b);
		fnb[i] = b;
	}
}

/* ---- what the checks ask of the statements ---- */

static int fnopen(int k)
{
	return FNB(k) == rootb ? 0 : BOPEN(FNB(k));
}

/* st[k] ~ /^((\} )?(else )?(if|while|for) ?\(.*\)|(\} )?else)$/ */
static int braceless_text(const char *s)
{
	static const char *const kw[] = { "if", "while", "for", NULL };
	size_t n = strlen(s);

	if (!strcmp(s, "else") || !strcmp(s, "} else"))
		return 1;
	return n && s[n - 1] == ')' && re_header_keys(s, kw);
}

static int braceless(int k)
{
	return braceless_text(ST(k));
}

static int underheader(int k)
{
	return k > 1 && braceless(k - 1);
}

static char *anchored(const char *re)
{
	return cat("^", re, "$", NULL);
}

/* header_text(s, re) */
static const char *header_text(const char *s, const char *re)
{
	size_t n = strlen(re);

	if (s[0] == '}' && s[1] == ' ')
		s += 2;
	if (!strncmp(s, "else ", 5))
		s += 5;
	if (!(n >= 3 && re[n - 3] == '\\' && re[n - 2] == '{' && re[n - 1] == '$')) {
		size_t k = strlen(s);

		if (k >= 2 && s[k - 2] == ' ' && s[k - 1] == '{')
			return sndup(s, k - 2);
	}
	return s;
}

static int ends_brace(const char *s)
{
	size_t n = strlen(s);

	return n && s[n - 1] == '{';
}

static int hdepth(int h)
{
	return SDEPTH(h) - (ST(h)[0] == '}' ? 1 : 0);
}

static int bclose, bfirst, blast;

static void block(int h)
{
	bclose = 0;
	if (ends_brace(ST(h))) {
		int d = hdepth(h) + 1;

		for (int k = h + 1; k <= nst; k++)
			if (SDEPTH(k) == d && ST(k)[0] == '}') {
				bclose = k;
				break;
			}
		bfirst = h + 1;
		blast = bclose ? bclose - 1 : nst;
		return;
	}
	bfirst = h + 1;
	blast = h + 1;
	/* st[blast] ~ /^((else )?(if|while|for) ?\(.*\)|else)$/ */
	while (blast <= nst) {
		const char *s = ST(blast);
		static const char *const kw[] = { "if", "while", "for", NULL };
		size_t n = strlen(s);
		int hit = !strcmp(s, "else");

		if (!hit && n && s[n - 1] == ')') {
			const char *p = s;

			hit = kw_paren(p, kw) || (!strncmp(p, "else ", 5) && kw_paren(p + 5, kw));
		}
		if (!hit)
			break;
		blast++;
	}
}

static int direct(int h, int k)
{
	int p;

	if (!ends_brace(ST(h)))
		return k == h + 1;
	if (SDEPTH(k) != hdepth(h) + 1)
		return 0;
	p = k - 1;
	if (p > h && braceless_text(ST(p)))
		return 0;
	return 1;
}

/* st ~ /^(\} )?(else )?(if|while) ?\( *(0|false|FALSE|_FALSE) *\)/ */
static int re_deadif(const char *s)
{
	const char *p[4];
	int n = 0;

	p[n++] = s;
	if (s[0] == '}' && s[1] == ' ')
		p[n++] = s + 2;
	for (int i = 0, m0 = n; i < m0; i++)
		if (!strncmp(p[i], "else ", 5))
			p[n++] = p[i] + 5;
	for (int i = 0; i < n; i++) {
		static const char *const kw[] = { "if", "while" };

		for (int j = 0; j < 2; j++) {
			const char *q = p[i];
			size_t kn = strlen(kw[j]);

			if (strncmp(q, kw[j], kn))
				continue;
			q += kn;
			if (*q == ' ')
				q++;
			if (*q++ != '(')
				continue;
			while (*q == ' ')
				q++;
			{
				static const char *const v[] = { "0", "false", "FALSE", "_FALSE" };

				for (int x = 0; x < 4; x++) {
					size_t vn = strlen(v[x]);
					const char *r = q;

					if (strncmp(r, v[x], vn))
						continue;
					r += vn;
					while (*r == ' ')
						r++;
					if (*r == ')')
						return 1;
				}
			}
		}
	}
	return 0;
}

static int conditional(int k, int plain, const char *inside)
{
	const char *are = anchored(inside);
	int hit = 0;

	if (underheader(k)) {
		if (!*inside || !m(header_text(ST(k - 1), are), are))
			return 1;
		hit = 1;
	}
	for (int b = SBLK(k); b && b != rootb && b != FNB(k); b = BPARENT(b)) {
		if (re_deadif(ST(BOPEN(b))))
			return 1;
		if (*inside && m(header_text(ST(BOPEN(b)), are), are))
			hit = 1;
		else if (plain && !*inside)
			return 1;
	}
	return *inside && !hit;
}

static const char *left_before(int k)
{
	const char *d = "";

	for (int j = fnopen(k) + 1; j < k; j++) {
		const char *s;

		if (FNB(j) != FNB(k) || conditional(j, 1, "") || !condin(SCOND(j), SCOND(k)))
			continue;
		s = ST(j);
		if (re_label(s))
			d = "";
		else if (!*d && (!strncmp(s, "goto ", 5) ||
				 (!strncmp(s, "return", 6) && (s[6] == ' ' || s[6] == ';' || s[6] == '('))))
			d = s;
	}
	return d;
}

static int first_match(const char *re)
{
	struct pat *p;

	if (!nst)
		return 0;
	p = pat(re);
	for (int k = 1; k <= nst; k++)
		if (mk(p, k))
			return k;
	return 0;
}

static const char *before_o = "", *before_mode = "before";

static const char *protects(int k, const char *o)
{
	int n = 0;

	for (int j = 1; j <= nst; j++) {
		if (!m(ST(j), o))
			continue;
		n++;
		if (j <= k)
			return cat("\"", ST(j), "\" comes before \"", ST(k), "\"", NULL);
		if (!strcmp(before_mode, "before") && !encloses(SBLK(k), SBLK(j)))
			return cat("\"", ST(j), "\" is outside the block of \"", ST(k), "\"", NULL);
		if (!condin(SCOND(k), SCOND(j)))
			return cat("\"", ST(k), "\" is under #if ", SCOND(k), ", \"", ST(j), "\" is not", NULL);
	}
	return n ? "" : cat("no statement matching /", o, "/", NULL);
}

static const char *by_one(const char *l)
{
	if (aindex(l, " >= "))
		return " >= ~~ > ";
	if (aindex(l, " <= "))
		return " <= ~~ < ";
	if (aindex(l, " > "))
		return " > ~~ >= ";
	if (aindex(l, " < "))
		return " < ~~ <= ";
	return "";
}

static int numch(int c)
{
	return isalnum(c) || c == '_' || c == '.' || c == 'x';
}

static const char *const_by_one(const char *l)
{
	const char *best = NULL;
	char bpc[2] = "", bnc[2] = "";
	size_t n = strlen(l), i = 0;

	while (i < n) {
		size_t s, e;
		int pc, nc;

		if (!isdigit((unsigned char)l[i])) {
			i++;
			continue;
		}
		s = i;
		while (i < n && isdigit((unsigned char)l[i]))
			i++;
		e = i;
		pc = s ? (unsigned char)l[s - 1] : 0;
		nc = e < n ? (unsigned char)l[e] : 0;
		if (!(pc && numch(pc)) && !(nc && numch(nc))) {
			best = sndup(l + s, e - s);
			bpc[0] = (char)pc;
			bpc[1] = 0;
			bnc[0] = (char)nc;
			bnc[1] = 0;
		}
	}
	if (!best)
		return "";
	return cat(bpc, best, bnc, "~~", bpc, num2str(str2num(best) + 1), bnc, NULL);
}

/* ---- the rule files ---- */

static const char *FILENAME;
static int FNR;
static const char *rule = "", *where = "", *cur_file = "", *fn = "";
static int rule_line, rule_failed, checks, nrules, nfail;

static void bad(const char *why)
{
	if (!rule_failed)
		fprintf(outf, "FAIL %s:%d: %s: %s\n", FILENAME, rule_line, rule, why);
	rule_failed = 1;
}

static void done_rule(void)
{
	if (!*rule)
		return;
	nrules++;
	if (!checks)
		bad("no checks");
	if (rule_failed)
		nfail++;
}

static void mut(const char *kind, const char *op, const char *a, const char *b, const char *c)
{
	if (gen)
		fprintf(outf, "%s:%d: %s\t%s\t%s\t%s\t%s\t%s\n", FILENAME, FNR, kind, cur_file, op, a, b, c);
}

static void wraps(const char *a, const char *b, int inblock)
{
	if (!gen)
		return;
	mut("wrapped in #if 0", "wrap", a, b, "#if 0~~#endif");
	mut("wrapped in an #ifdef the build never sets", "wrap", a, b, "#ifdef CONFIG_RTW_NEVER_SET~~#endif");
	mut("wrapped in an #ifdef of a kernel symbol no shipped kernel sets", "wrap", a, b, "#ifdef CONFIG_HAS_EARLYSUSPEND~~#endif");
	mut("wrapped in an #ifndef of a kernel symbol one shipped kernel sets", "wrap", a, b, "#ifndef CONFIG_COMPAT~~#endif");
	mut("wrapped in a branch of an old kernel", "wrap", a, b, "#if LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 0)~~#endif");
	mut("wrapped in an #elif behind a branch that holds", "wrap", a, b, "#if LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 0)\\n#elif LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 0)~~#endif");
	mut("wrapped in the #else of a chain whose #if holds", "wrap", a, b, "#if LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 0)\\n#elif LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 0)\\n#else~~#endif");
	if (inblock)
		mut("put inside an unrelated block", "wrap", a, b, "if (rtw_unrelated_flag) {~~}");
}

/* split(s, parts, /[ \t]+=>[ \t]+/) */
static int split_arrows(const char *s, char ***out)
{
	int n = 0, cap = 8;
	char **v = amalloc(sizeof(char *) * (size_t)(cap + 1));
	const char *f = s, *p = s;

	if (!*s) {
		*out = v;
		return 0;
	}
	for (;;) {
		const char *ms = NULL, *me = NULL;

		/* the leftmost match from p */
		while (*p) {
			if (isblank_c((unsigned char)*p)) {
				const char *q = p;

				while (isblank_c((unsigned char)*q))
					q++;
				if (q[0] == '=' && q[1] == '>' && isblank_c((unsigned char)q[2])) {
					ms = p;
					me = q + 2;
					while (isblank_c((unsigned char)*me))
						me++;
					break;
				}
				p = q;
				continue;
			}
			p++;
		}
		if (n + 2 > cap) {
			char **w = amalloc(sizeof(char *) * (size_t)(2 * cap + 1));

			memcpy(w, v, sizeof(char *) * (size_t)(n + 1));
			v = w;
			cap *= 2;
		}
		if (!ms) {
			v[++n] = sdup(f);
			break;
		}
		v[++n] = sndup(f, (size_t)(ms - f));
		f = p = me;
		if (!*f) {
			v[++n] = "";
			break;
		}
	}
	*out = v;
	return n;
}

/* match(s, /[ \t]+<word>[ \t]+/) for one or two words: RSTART/RLENGTH */
static long match_word(const char *s, const char *w1, const char *w2)
{
	const char *p = s;

	while (*p) {
		if (isblank_c((unsigned char)*p)) {
			const char *q = p, *w = NULL;

			while (isblank_c((unsigned char)*q))
				q++;
			if (!strncmp(q, w1, strlen(w1)) && isblank_c((unsigned char)q[strlen(w1)]))
				w = q + strlen(w1);
			else if (w2 && !strncmp(q, w2, strlen(w2)) && isblank_c((unsigned char)q[strlen(w2)]))
				w = q + strlen(w2);
			if (w) {
				while (isblank_c((unsigned char)*w))
					w++;
				RSTART = (long)(p - s) + 1;
				RLENGTH = (long)(w - p);
				return RSTART;
			}
			p = q;
			continue;
		}
		p++;
	}
	RSTART = 0;
	RLENGTH = -1;
	return 0;
}

static const char *split_before(const char *s)
{
	before_o = "";
	before_mode = "before";
	if (match_word(s, "before", "ahead")) {
		char *mode = substr(s, RSTART, RLENGTH), *q = mode, *d = mode;

		before_o = substr(s, RSTART + RLENGTH, -1);
		for (; *q; q++)
			if (!isblank_c((unsigned char)*q))
				*d++ = *q;
		*d = 0;
		before_mode = mode;
		s = substr(s, 1, RSTART - 1);
	}
	return s;
}

/* ---- the key cache (rules.awk cn[] and the arrays beside it) ---- */

struct cache {
	int nst, rootb;
	char **st, **scond;
	int *sfirst, *slast, *sdepth, *sblk, *fnb, *sid;
};

static struct map cache;

static void save(const char *key)
{
	struct cache *c = amalloc(sizeof(*c));
	size_t n = (size_t)nst + 1;

	c->nst = nst;
	c->rootb = rootb;
	c->st = amalloc(sizeof(char *) * n);
	c->scond = amalloc(sizeof(char *) * n);
	c->sfirst = amalloc(sizeof(int) * n);
	c->slast = amalloc(sizeof(int) * n);
	c->sdepth = amalloc(sizeof(int) * n);
	c->sblk = amalloc(sizeof(int) * n);
	c->fnb = amalloc(sizeof(int) * n);
	c->sid = amalloc(sizeof(int) * n);
	memcpy(c->st, st, sizeof(char *) * n);
	memcpy(c->scond, scond, sizeof(char *) * n);
	memcpy(c->sfirst, sfirst, sizeof(int) * n);
	memcpy(c->slast, slast, sizeof(int) * n);
	memcpy(c->sdepth, sdepth, sizeof(int) * n);
	memcpy(c->sblk, sblk, sizeof(int) * n);
	memcpy(c->fnb, fnb, sizeof(int) * n);
	memcpy(c->sid, sid, sizeof(int) * n);
	loaded = c;
	mapput(&cache, key, c);
}

static void restore(const struct cache *c)
{
	size_t n = (size_t)c->nst + 1;

	if (c == loaded) {
		nst = c->nst;
		rootb = c->rootb;
		return;
	}
	nst = c->nst;
	rootb = c->rootb;
	st_room(nst + 2);
	if (nst > st_hw)
		st_hw = nst;
	/* slots 1..nst; slot 0 is never written, the ones past nst keep theirs */
	memcpy(st + 1, c->st + 1, sizeof(char *) * (n - 1));
	memcpy(scond + 1, c->scond + 1, sizeof(char *) * (n - 1));
	memcpy(sfirst + 1, c->sfirst + 1, sizeof(int) * (n - 1));
	memcpy(slast + 1, c->slast + 1, sizeof(int) * (n - 1));
	memcpy(sdepth + 1, c->sdepth + 1, sizeof(int) * (n - 1));
	memcpy(sblk + 1, c->sblk + 1, sizeof(int) * (n - 1));
	memcpy(fnb + 1, c->fnb + 1, sizeof(int) * (n - 1));
	memcpy(sid + 1, c->sid + 1, sizeof(int) * (n - 1));
	loaded = c;
}

/* ---- one record of a rule file ---- */

static void rec_in(char **f, int nf)
{
	const char *key, *err;
	struct cache *c;
	int i, j;

	cur_file = nf >= 2 ? f[2] : "";
	fn = nf >= 3 && strcmp(f[3], "under") ? f[3] : "";
	mapclear(&under);
	under_sig = "";
	for (i = 3; i <= nf; i++)
		if (!strcmp(f[i], "under"))
			for (j = i + 1; j <= nf; j++) {
				if (f[j][0] == '!')
					mapput(&under, f[j] + 1, "0");
				else
					mapput(&under, f[j], "1");
			}
	/* the signature of under for cond_false()'s answers */
	for (i = 3; i <= nf; i++)
		under_sig = cat(under_sig, f[i], " ", NULL);
	where = *fn ? cat(cur_file, " ", fn, "()", NULL) : cur_file;
	nst = 0;
	if (only && *only && strcmp(cur_file, only))
		return;
	key = cat(cur_file, "\034", fn, NULL);
	c = mapget(&cache, key);
	if (c) {
		restore(c);
		return;
	}
	err = select_fn(cur_file, fn);
	if (*err) {
		bad(err);
		return;
	}
	parse();
	save(key);
	if (dump)
		for (int k = 1; k <= nst; k++)
			fprintf(outf, "%s %d-%d d%d b%d [%s]: %s\n", where, NUM(sfirst[k]), NUM(slast[k]), sdepth[k], sblk[k], scond[k], st[k]);
}

static void rec_guard(const char *arg)
{
	const char *g = split_before(arg), *o = before_o, *cre, *why, *c;
	char **p;
	int np = split_arrows(g, &p), ok = 0, oi, h, j, k;
	int *r = amalloc(sizeof(int) * (size_t)(np + 2));

	cre = anchored(np >= 1 ? p[1] : "");
	oi = *o ? first_match(o) : 0;
	for (h = 1; h <= nst; h++) {
		if (!re_header_keys(ST(h), kw_if) || !m(header_text(ST(h), cre), cre))
			continue;
		ok++;
		if (underheader(h))
			bad(cat(where, ": \"", header_text(ST(h), ""), "\" is the body of \"", ST(h - 1), "\"", NULL));
		block(h);
		for (j = 2; j <= np; j++) {
			const char *aj = anchored(p[j]);

			r[j] = 0;
			for (k = bfirst; k <= blast; k++)
				if (m(ST(k), aj) && direct(h, k)) {
					r[j] = k;
					break;
				}
			if (!r[j])
				bad(cat(where, ": \"", header_text(ST(h), ""), "\" does not end in /", p[j], "/", NULL));
			else if (!condin(SCOND(h), SCOND(r[j])))
				bad(cat(where, ": \"", header_text(ST(h), ""), "\" is under #if ", SCOND(h), ", its \"", ST(r[j]), "\" is not", NULL));
		}
		for (k = bfirst; k <= blast; k++)
			if (re_deadif(ST(k)))
				bad(cat(where, ": the body of \"", header_text(ST(h), ""), "\" holds \"", ST(k), "\"", NULL));
		if (*o && *(why = protects(h, o)))
			bad(cat(where, ": ", why, NULL));
		{
			/* dead_cond(h, oi) */
			int b = oi, mm, n, i;
			char **be, **e;
			struct map inb = { 0 };

			c = "";
			if (b == 0)
				b = fnopen(h);
			mm = b ? splitlit(SCOND(b), " @@ ", &be) : 0;
			for (i = 1; i <= mm; i++)
				mapput(&inb, be[i], (void *)1);
			n = splitlit(SCOND(h), " @@ ", &e);
			for (i = 1; i <= n; i++)
				if (*e[i] && !maphas(&inb, e[i]) && cond_false(e[i])) {
					c = e[i];
					break;
				}
			free(inb.k);
			free(inb.v);
		}
		if (*c)
			bad(cat(where, ": \"", header_text(ST(h), ""), "\" is under #if ", c, ", which the module's build does not set", NULL));
		if (gen) {
			int hl = SFIRST(h), ll = SLAST(h), e = bclose ? SLAST(bclose) : SLAST(blast);
			const char *x, *fx;

			mut("check put under if (0)", "sub", istr(hl), "if (", "if (0) if (");
			fx = cat(!strncmp(ST(h), "} else", 6) ? "} else " : "", "if (0)", ends_brace(ST(h)) ? " {" : "", NULL);
			mut("condition made false", "repl", istr(hl), istr(ll), fx);
			if (*(x = by_one(fline(slurp(cur_file), NUM(ll))))) {
				long q = aindex(x, "~~");

				mut("bound changed by one", "sub", istr(ll), substr(x, 1, q - 1), substr(x, q + 2, -1));
			}
			for (j = 2; j <= np; j++)
				if (r[j]) {
					mut("consequence emptied", "repl", istr(SFIRST(r[j])), istr(SLAST(r[j])), ";");
					mut("consequence put under if (0)", "ins", istr(SFIRST(r[j])), "if (0)", "");
				}
			if (ST(h)[0] != '}') {
				wraps(istr(hl), istr(e), oi != 0 && !strcmp(before_mode, "before"));
				mut("header alone under an #ifdef the build does not set", "wrap", istr(hl), istr(ll), "#ifdef CONFIG_RTW_NEVER_SET~~#endif");
			}
			if (oi) {
				int last_o = 0;

				for (j = nst; j >= 1; j--)
					if (m(ST(j), o)) {
						last_o = j;
						break;
					}
				mut("check moved behind what it protects", "move", istr(hl), istr(e), istr(SLAST(last_o)));
				mut("what it protects copied ahead of it", "dup", istr(SFIRST(oi)), istr(SLAST(oi)), istr(hl));
			}
			mut("check taken out", "del", istr(hl), istr(e), "");
		}
	}
	if (nst && !ok)
		bad(cat(where, " has no header matching /", cre, "/", NULL));
}

/* dead_cond(k, b) */
static const char *dead_cond(int k, int b)
{
	int mm, n, i;
	char **be, **e;
	struct map inb = { 0 };
	const char *r = "";

	if (b == 0)
		b = fnopen(k);
	mm = b ? splitlit(SCOND(b), " @@ ", &be) : 0;
	for (i = 1; i <= mm; i++)
		mapput(&inb, be[i], (void *)1);
	n = splitlit(SCOND(k), " @@ ", &e);
	for (i = 1; i <= n; i++)
		if (*e[i] && !maphas(&inb, e[i]) && cond_false(e[i])) {
			r = e[i];
			break;
		}
	free(inb.k);
	free(inb.v);
	return r;
}

static void rec_then(const char *arg)
{
	char **p;
	int n = split_arrows(arg, &p), ok = 0, h, k, i;
	const char *cre = anchored(n >= 1 ? p[1] : "");

	for (h = 1; h <= nst; h++) {
		if (!re_header_keys(ST(h), kw_if) || !m(header_text(ST(h), cre), cre))
			continue;
		ok = 1;
		block(h);
		k = bclose ? bclose + 1 : blast + 1;
		while (k <= nst && ST(k)[0] == '#')
			k++;
		for (i = 2; i <= n; i++) {
			if (k > nst || !m(ST(k), anchored(p[i]))) {
				bad(cat(where, ": behind \"", header_text(ST(h), ""), "\" comes \"", k <= nst ? ST(k) : "nothing", "\", not /", p[i], "/", NULL));
				break;
			}
			mut("statement behind the check taken out", "del", istr(SFIRST(k)), istr(SLAST(k)), "");
			mut("statement behind the check put under if (0)", "ins", istr(SFIRST(k)), "if (0)", "");
			k++;
		}
	}
	if (nst && !ok)
		bad(cat(where, " has no header matching /", cre, "/", NULL));
}

static void rec_call(const char *arg)
{
	const char *g = split_before(arg), *o = before_o, *inh = "", *why, *c, *ag;
	int k = 0, k0 = 0, j, oi;

	if (match_word(g, "inside", NULL)) {
		inh = substr(g, RSTART + RLENGTH, -1);
		g = substr(g, 1, RSTART - 1);
	}
	ag = anchored(g);
	for (j = 1; j <= nst; j++) {
		if (!m(ST(j), ag))
			continue;
		if (!k0)
			k0 = j;
		if (!conditional(j, !*o, inh)) {
			k = j;
			break;
		}
	}
	oi = *o ? first_match(o) : 0;
	if (nst && !k0)
		bad(cat(where, " has no statement matching /", ag, "/", NULL));
	else if (k0 && !k)
		bad(cat(where, ": \"", ST(k0), "\" is not on the unconditional path of its function (the body of an if, else or loop, or in a block that one opens)",
			*inh ? cat(" (not inside a header /", inh, "/)", NULL) : *o ? "" : "; a call that must stand in a branch says so with \"inside\", one that must stand before something with \"before\"", NULL));
	else if (k && *o && *(why = protects(k, o)))
		bad(cat(where, ": ", why, NULL));
	else if (k && *(c = dead_cond(k, oi)))
		bad(cat(where, ": \"", ST(k), "\" is under #if ", c, ", which the module's build does not set", NULL));
	else if (k && !*o && !*inh && *(why = left_before(k)))
		bad(cat(where, ": \"", ST(k), "\" stands behind \"", why, "\", which always leaves the function", NULL));
	if (k && gen) {
		const char *x;

		if (!*o && !*inh && ST(k)[0] != '}') {
			mut("statement put behind a return", "ins", istr(SFIRST(k)), "return;", "");
			mut("statement put behind a goto", "ins", istr(SFIRST(k)), "goto rtw_unrelated_label;", "");
		}
		mut("statement taken out", "del", istr(SFIRST(k)), istr(SLAST(k)), "");
		mut("statement put under if (0)", "ins", istr(SFIRST(k)), "if (0)", "");
		mut("statement put under an unrelated if", "ins", istr(SFIRST(k)), "if (rtw_unrelated_flag)", "");
		if (*(x = by_one(fline(slurp(cur_file), NUM(SLAST(k)))))) {
			long q = aindex(x, "~~");

			mut("bound changed by one", "sub", istr(SLAST(k)), substr(x, 1, q - 1), substr(x, q + 2, -1));
		}
		if (!ends_brace(ST(k)) && strncmp(ST(k), "return ", 7))
			wraps(istr(SFIRST(k)), istr(SLAST(k)), !*inh && !strcmp(before_mode, "before"));
		if (oi > k) {
			int last_o = 0;

			for (j = nst; j >= 1; j--)
				if (m(ST(j), o)) {
					last_o = j;
					break;
				}
			mut("statement moved behind what it protects", "move", istr(SFIRST(k)), istr(SLAST(k)), istr(SLAST(last_o)));
			mut("what it protects copied ahead of it", "dup", istr(SFIRST(oi)), istr(SLAST(oi)), istr(SFIRST(k)));
		}
	}
}

static void rec_order(const char *arg)
{
	char **p;
	int n = split_arrows(arg, &p), from = 1, i, j, k;
	int *idx = amalloc(sizeof(int) * (size_t)(n + 2));
	const char *c;

	memset(idx, 0, sizeof(int) * (size_t)(n + 2));
	for (i = 1; i <= n; i++) {
		const char *ai = anchored(p[i]);

		idx[i] = 0;
		for (k = from; k <= nst; k++)
			if (m(ST(k), ai)) {
				idx[i] = k;
				break;
			}
		if (nst && !idx[i]) {
			bad(cat(where, ": no /", ai, "/", i > 1 ? cat(" after \"", ST(idx[i - 1]), "\"", NULL) : "", NULL));
			break;
		}
		from = idx[i] + 1;
	}
	if (nst && n >= 1 && idx[n]) {
		if (underheader(idx[1]))
			bad(cat(where, ": \"", ST(idx[1]), "\" is the body of \"", ST(idx[1] - 1), "\"", NULL));
		for (i = 2; i <= n; i++) {
			if (!encloses(SBLK(idx[1]), SBLK(idx[i])))
				bad(cat(where, ": \"", ST(idx[i]), "\" is outside the block of \"", ST(idx[1]), "\"", NULL));
			if (!condin(SCOND(idx[1]), SCOND(idx[i])))
				bad(cat(where, ": \"", ST(idx[1]), "\" is under #if ", SCOND(idx[1]), ", \"", ST(idx[i]), "\" is not", NULL));
		}
		for (i = 1; i < n; i++)
			for (k = idx[i] + 1; k < idx[i + 1]; k++)
				for (j = 1; j <= n; j++)
					if (j != i && j != i + 1 && m(ST(k), anchored(p[j])))
						bad(cat(where, ": \"", ST(k), "\" between \"", ST(idx[i]), "\" and \"", ST(idx[i + 1]), "\"", NULL));
		if (*(c = dead_cond(idx[1], 0)))
			bad(cat(where, ": \"", ST(idx[1]), "\" is under #if ", c, ", which the module's build does not set", NULL));
	}
	if (!gen)
		return;
	for (i = 1; i <= n; i++) {
		if (!idx[i])
			break;
		mut("ordered statement taken out", "del", istr(SFIRST(idx[i])), istr(SLAST(idx[i])), "");
		if (i < n && idx[i + 1])
			mut("ordered statement moved past the next", "move", istr(SFIRST(idx[i])), istr(SLAST(idx[i])), istr(SLAST(idx[i + 1])));
	}
	if (n >= 1 && idx[1])
		mut("first taken only under an unrelated if", "ins", istr(SFIRST(idx[1])), "if (rtw_unrelated_flag)", "");
	if (n >= 3 && idx[n]) {
		mut("first let go and taken again around the middle", "wrap", istr(SFIRST(idx[2])), istr(SLAST(idx[2])), cat(ST(idx[n]), "~~", ST(idx[1]), NULL));
		wraps(istr(SFIRST(idx[1])), istr(SLAST(idx[1])), 0);
	}
}

static void rec_each(const char *arg)
{
	char **p;
	int np = split_arrows(arg, &p), n = 0, k, j = 0, ok;
	const char *p1 = np >= 1 ? p[1] : "", *qre = anchored(np >= 2 ? p[2] : "");

	for (k = 1; k <= nst; k++) {
		if (!m(ST(k), p1))
			continue;
		n++;
		ok = 0;
		for (j = k - 1; j >= 1 && FNB(j) == FNB(k); j--)
			if (m(ST(j), qre) && !underheader(j) && encloses(SBLK(j), SBLK(k)) && condin(SCOND(j), SCOND(k))) {
				ok = 1;
				break;
			}
		if (!ok)
			bad(cat(where, ": \"", ST(k), "\" has no /", qre, "/ ahead of it in its function", NULL));
		if (n == 1) {
			mut("copied into a new function", "app", istr(SFIRST(k)), istr(SLAST(k)), "");
			if (j >= 1 && ok)
				mut("check of the first put under an unrelated if", "ins", istr(SFIRST(j)), "if (rtw_unrelated_flag)", "");
		}
	}
	if (nst && !n)
		bad(cat(where, " has no statement matching /", p1, "/", NULL));
}

static void rec_held(const char *arg)
{
	char **p;
	int np = split_arrows(arg, &p), n = 0, k, j, lk, uk;
	const char *sre = anchored(np >= 1 ? p[1] : ""), *lre = anchored(np >= 2 ? p[2] : ""), *ure = anchored(np >= 3 ? p[3] : "");
	struct pat *ps = NULL, *pl = NULL, *pu = NULL;

	for (k = 1; k <= nst; k++) {
		if (!mk(LAZY(ps, sre), k))
			continue;
		n++;
		lk = 0;
		for (j = k - 1; j >= 1 && FNB(j) == FNB(k); j--)
			if (mk(LAZY(pl, lre), j) || mk(LAZY(pu, ure), j)) {
				lk = j;
				break;
			}
		uk = 0;
		for (j = k + 1; j <= nst && FNB(j) == FNB(k); j++)
			if (mk(LAZY(pl, lre), j) || mk(LAZY(pu, ure), j)) {
				uk = j;
				break;
			}
		if (!lk || !mk(LAZY(pl, lre), lk))
			bad(cat(where, ": \"", ST(k), "\" at line ", istr(SFIRST(k)), " is not after a /", lre, "/ in its function", NULL));
		else if (underheader(lk))
			bad(cat(where, ": \"", ST(lk), "\" before line ", istr(SFIRST(k)), " is the body of \"", ST(lk - 1), "\"", NULL));
		else if (!encloses(SBLK(lk), SBLK(k)) || !condin(SCOND(lk), SCOND(k)))
			bad(cat(where, ": \"", ST(lk), "\" does not enclose line ", istr(SFIRST(k)), NULL));
		else if (!uk || !mk(LAZY(pu, ure), uk) || !encloses(SBLK(lk), SBLK(uk)))
			bad(cat(where, ": \"", ST(k), "\" at line ", istr(SFIRST(k)), " is not followed by /", ure, "/ in the lock's block", NULL));
		if (n == 1) {
			mut("copied into a new function", "app", istr(SFIRST(k)), istr(SLAST(k)), "");
			if (lk)
				mut("lock taken only under an unrelated if", "ins", istr(SFIRST(lk)), "if (rtw_unrelated_flag)", "");
			if (lk && uk)
				mut("lock let go and taken again around it", "wrap", istr(SFIRST(k)), istr(SLAST(k)), cat(ST(uk), "~~", ST(lk), NULL));
		}
	}
	if (nst && !n)
		bad(cat(where, " has no statement matching /", sre, "/", NULL));
}

static void rec_need(const char *arg)
{
	int k = first_match(arg);
	const char *x;

	if (nst && !k)
		bad(cat(where, " has no statement matching /", arg, "/", NULL));
	if (k && gen) {
		mut("statement taken out", "del", istr(SFIRST(k)), istr(SLAST(k)), "");
		if (*(x = const_by_one(fline(slurp(cur_file), NUM(SLAST(k)))))) {
			long q = aindex(x, "~~");

			mut("constant changed by one", "sub", istr(SLAST(k)), substr(x, 1, q - 1), substr(x, q + 2, -1));
		}
	}
}

static void rec_never(const char *arg)
{
	int k = first_match(arg);

	if (nst && k)
		bad(cat(where, " has the statement \"", ST(k), "\"", NULL));
}

static void rec_only(const char *arg)
{
	char **p;
	int np = split_arrows(arg, &p);
	const char *p1 = np >= 1 ? p[1] : "", *p2 = np >= 2 ? p[2] : "";
	struct pat *q1 = nst ? pat(p1) : NULL, *q2 = NULL;

	for (int k = 1; k <= nst; k++)
		if (mk(q1, k) && !mk(q2 ? q2 : (q2 = pat(p2)), k)) {
			bad(cat(where, ": \"", ST(k), "\" matches /", p1, "/ but not /", p2, "/", NULL));
			break;
		}
}

static void rec_count(const char *arg, const char *want)
{
	char *re = (char *)arg;
	struct pat *rp;
	int c = 0, k1 = 0, differ;
	const char *q = re;

	/* sub(/^[0-9]+[ \t]+/, "", re) */
	if (isdigit((unsigned char)*q)) {
		while (isdigit((unsigned char)*q))
			q++;
		if (isblank_c((unsigned char)*q)) {
			while (isblank_c((unsigned char)*q))
				q++;
			re = (char *)q;
		}
	}
	rp = nst ? pat(re) : NULL;
	for (int k = 1; k <= nst; k++)
		if (mk(rp, k)) {
			c++;
			if (!k1)
				k1 = k;
		}
	/* c != want: want ($2) a number when it looks like one, else a string */
	differ = looks_numeric(want) ? (double)c != str2num(want) : strcmp(num2str(c), want) != 0;
	if (nst && differ)
		bad(cat(where, " has ", num2str(c), " statements matching /", re, "/, not ", want, NULL));
	if (k1 && gen) {
		mut("counted statement taken out", "del", istr(SFIRST(k1)), istr(SLAST(k1)), "");
		if (!ends_brace(ST(k1)))
			mut("counted statement doubled", "dup", istr(SFIRST(k1)), istr(SLAST(k1)), num2str(NUM(SLAST(k1)) + 1));
	}
}

/* ---- the rule files, read once ---- */

/* one line of a rule file, split as rules.awk's main rule splits it */
struct rec {
	const char *file;	/* FILENAME */
	int fnr;
	char **f;
	int nf;
	const char *op, *arg;
};

static struct rec *recs;
static int nrecs, reccap;

static void rec_add(const char *file, int fnr, char *line)
{
	struct rec *r;
	char *arg;
	const char *q = line;

	/* /^[ \t]*(#|$)/ */
	while (isblank_c((unsigned char)*q))
		q++;
	if (*q == '#' || !*q)
		return;
	if (nrecs + 1 > reccap) {
		reccap = reccap ? reccap * 2 : 4096;
		recs = xrealloc(recs, sizeof(*recs) * (size_t)reccap);
	}
	r = &recs[nrecs++];
	r->file = file;
	r->fnr = fnr;
	r->nf = splitws(line, &r->f);
	r->op = r->nf >= 1 ? r->f[1] : "";
	/* arg: sub(/^[ \t]*[a-z]+[ \t]+/, "", arg) */
	arg = line;
	{
		const char *p = line, *w;

		while (isblank_c((unsigned char)*p))
			p++;
		w = p;
		while (*p >= 'a' && *p <= 'z')
			p++;
		if (p > w && isblank_c((unsigned char)*p)) {
			while (isblank_c((unsigned char)*p))
				p++;
			arg = (char *)p;
		}
	}
	r->arg = arg;
}

/* rules.awk's odd_escape(): the first escape of s its header refuses (\b \B
 * \d \D \s \S \w \W \y \< \>, which awk reads as a backspace or a plain
 * character where other dialects read an operator), or 0; a doubled
 * backslash is a backslash, never the start of an escape */
static int odd_escape(const char *s)
{
	for (; *s; s++)
		if (*s == '\\') {
			if (!*++s)
				break;
			if (strchr("bBdDsSwWy<>", *s))
				return (unsigned char)*s;
		}
	return 0;
}

static void rec_run(const struct rec *r)
{
	const char *op = r->op, *arg = r->arg;
	int esc;

	FILENAME = r->file;
	FNR = r->fnr;
	if (!strcmp(op, "rule")) {
		done_rule();
		rule = arg;
		rule_line = FNR;
		rule_failed = 0;
		checks = 0;
		where = "";
		return;
	}
	if (!strcmp(op, "in")) {
		rec_in(r->f, r->nf);
		return;
	}
	if (!*rule || !*where) {
		fprintf(outf, "%s:%d: a check outside a rule or before its \"in\"\n", FILENAME, FNR);
		nfail++;
		nrules++;
		return;
	}
	esc = odd_escape(arg);
	if (esc) {
		if (esc == 'b')
			fprintf(outf, "%s:%d: the check holds \\b, which awk reads as a backspace where other dialects read an operator\n",
				FILENAME, FNR);
		else
			fprintf(outf, "%s:%d: the check holds \\%c, which awk reads as a plain \"%c\" where other dialects read an operator\n",
				FILENAME, FNR, esc, esc);
		nfail++;
		nrules++;
		return;
	}
	checks++;
	if (!strcmp(op, "guard"))
		rec_guard(arg);
	else if (!strcmp(op, "then"))
		rec_then(arg);
	else if (!strcmp(op, "call"))
		rec_call(arg);
	else if (!strcmp(op, "order"))
		rec_order(arg);
	else if (!strcmp(op, "each"))
		rec_each(arg);
	else if (!strcmp(op, "held"))
		rec_held(arg);
	else if (!strcmp(op, "need"))
		rec_need(arg);
	else if (!strcmp(op, "never"))
		rec_never(arg);
	else if (!strcmp(op, "only"))
		rec_only(arg);
	else if (!strcmp(op, "count"))
		rec_count(arg, r->nf >= 2 ? r->f[2] : "");
	else {
		fprintf(outf, "%s:%d: unknown check \"%s\"\n", FILENAME, FNR, op);
		nfail++;
		nrules++;
	}
}

/* the state a new process starts a pass with */
static void pass_reset(void)
{
	st_reset();
	nst = 0;
	nblk = 0;
	rootb = 0;
	stale_reads = 0;
	mapclear(&cache);
	mapclear(&under);
	mapclear(&selmemo);
	under_sig = "";
	rule = where = cur_file = fn = "";
	before_o = "";
	before_mode = "before";
	rule_line = rule_failed = checks = nrules = nfail = 0;
}

/* rules.awk's END: the exit of the pass */
static int pass_end(void)
{
	done_rule();
	if (gen)
		return nfail ? 1 : 0;
	if (nfail) {
		fprintf(outf, "source rules: %d of %d failed\n", nfail, nrules);
		return 1;
	}
	fprintf(outf, "source rules: %d of %d held\n", nrules, nrules);
	return 0;
}

static int full_pass(void)
{
	for (int i = 0; i < nrecs; i++)
		rec_run(&recs[i]);
	return pass_end();
}

/* ---- the mutants ----
 *
 * MUTANT_LIST=<list> MUTANT_HAND=<dir> MUTANT_WORK=<dir> MUTANT_TSV=<file>
 * [MUTANT_JOBS=<n>] [MUTANT_MARK=<file>] rules ./ *.rules
 *
 * The list is the one mutants.sh writes: "g TAB <a GEN line as the shell
 * read it>" or "p" for a record by hand (its name, file and substitution in
 * <hand>/<number>). For each, what one of the runner's workers did for it
 * before, in this process: the edit edit.awk made (to the file's bytes, with
 * awk's reading of -v values and of its comparisons), or perl -0pi on a copy;
 * the file unchanged is STALE; else the rules pass with the mutated file in
 * place of its own (ONLY that file), its output in <work>/r/<number>/t.log.
 * The verdict is the shared library's: the tsv gets one line a mutant, in
 * the order of the list, for mv_judge_all: "name TAB exit TAB log", or
 * "name TAB -abort TAB why" (STALE). n workers (processes) take every n-th
 * mutant; a mutant whose worker ended before it has no line (the runner
 * judges it as lost). MUTANT_MARK: the file the time goes into after each
 * mutant (the library's watchdog reads it).
 *
 * A mutant's pass is the one a fresh process makes, but what cannot differ
 * from the unmutated file's pass is not worked out again (learn(), once for
 * every file, before the workers start):
 * - a group (an "in" and its checks) that held there without a word and read
 *   no slot of an earlier load, and that selects the same lines in the
 *   mutated file (at the same numbers, or all past the mutation and moved
 *   with it by as many lines as it added or took out), holds again: it is
 *   left out (mutant_pass(), PASS_SKIP); a pass whose groups then read a
 *   slot past their statements (what a left-out group would have left
 *   there) is made again in full;
 * - the statements of the unmutated files are kept, one text once: a
 *   mutant's statement with the same text is the same pointer, and the
 *   patterns' answers on it are kept with it (mp_id());
 * - uncomment() of an unmutated line and select_fn() in a pass are kept.
 * MUTANT_FULL=1 makes every pass in full, from scratch (the reference the
 * shortcuts are tested against); MUTANT_STATS=1 says on stderr how many
 * texts were kept and how many passes were made again.
 */

struct srcfile {
	const char *name;
	char *bytes;		/* as on disk */
	size_t len;
	int nraw;
	char **raw;		/* raw[1..nraw]: awk's records of the bytes */
	struct file *base;	/* the lines the pass reads */
	int ngroups;
	int *group;		/* the "in" records of this file, in order */
	int *gend;		/* one past the last check of each */
	/* what the unmutated file gave each group (learn()): it may be
	 * skipped when it held there without a word, reading only what its
	 * own "in" made, and the lines it selects are the same */
	int learned;
	char *clean;
	int *bn;		/* the lines of its "in": bn[g], -1 for an error */
	char ***bb;
	int **bl;
	int *blo, *bhi;		/* the first and last line number of them */
};

static long n_full_again;	/* mutants passed again in full (a skipped group's slots read) */

static struct map srcfiles;
static int *rule_of;	/* the "rule" record a record belongs to, -1 for none */
static int nrules_all;

static struct srcfile *source(const char *name)
{
	struct srcfile *s = mapget(&srcfiles, name);
	int was, n, i, j;
	size_t k, start;

	if (s)
		return s;
	was = use_arena(KEEP);
	s = amalloc(sizeof(*s));
	memset(s, 0, sizeof(*s));
	s->name = sdup(name);
	s->bytes = read_bytes(cat(src, "/", name, NULL), &s->len);
	if (!s->bytes)
		s->bytes = xrealloc(NULL, 1);
	/* awk's records of the bytes: a line ends at "\n" (or the end); a NUL ends what a string holds */
	n = 0;
	for (k = 0; k < s->len; k++)
		n += s->bytes[k] == '\n';
	if (s->len && s->bytes[s->len - 1] != '\n')
		n++;
	s->raw = amalloc(sizeof(char *) * (size_t)(n + 2));
	n = 0;
	start = 0;
	for (k = 0; k <= s->len; k++)
		if (k == s->len || s->bytes[k] == '\n') {
			if (k == s->len && start == s->len)
				break;
			s->raw[++n] = sndup(s->bytes + start, k - start);
			start = k + 1;
		}
	s->nraw = n;
	s->base = slurp(name);
	for (i = 0; i < nrecs; i++)
		if (!strcmp(recs[i].op, "in") && recs[i].nf >= 2 && !strcmp(recs[i].f[2], name))
			s->ngroups++;
	s->group = amalloc(sizeof(int) * (size_t)(s->ngroups + 1));
	s->gend = amalloc(sizeof(int) * (size_t)(s->ngroups + 1));
	for (i = 0, j = 0; i < nrecs; i++)
		if (!strcmp(recs[i].op, "in") && recs[i].nf >= 2 && !strcmp(recs[i].f[2], name)) {
			int e = i + 1;

			while (e < nrecs && strcmp(recs[e].op, "in") && strcmp(recs[e].op, "rule"))
				e++;
			s->group[j] = i;
			s->gend[j++] = e;
		}
	mapput(&srcfiles, name, s);
	use_arena(was);
	return s;
}

/* the function an "in" record selects ("" for the whole file) */
static const char *in_fn(const struct rec *r)
{
	return r->nf >= 3 && strcmp(r->f[3], "under") ? r->f[3] : "";
}

/* where mf differs from the unmutated file b: lines d_lo..d_hi of b (none
 * when d_hi < d_lo) became other lines, those before are the same at the
 * same numbers, those after the same at numbers d_shift (mf's line count
 * less b's) further on */
static int d_lo, d_hi, d_shift, idx_same;

/* the def or end lines e[1..n] of b and em[1..n] of mf are the same lines:
 * the same number before d_lo, d_shift further on past d_hi, none in
 * between (mf's lines in between are those from d_lo to d_hi + d_shift) */
static int same_idx(const int *e, const int *em, int n)
{
	for (int i = 1; i <= n; i++)
		if (e[i] < d_lo ? em[i] != e[i] : e[i] <= d_hi || em[i] != e[i] + d_shift)
			return 0;
	return 1;
}

static void differ_range(struct file *b, struct file *mf)
{
	int nb = b->n > 0 ? b->n : 0, nm = mf->n > 0 ? mf->n : 0, sfx = 0;

	for (d_lo = 1; d_lo <= nb && d_lo <= nm; d_lo++)
		if (b->line[d_lo] != mf->line[d_lo] && strcmp(b->line[d_lo], mf->line[d_lo]))
			break;
	while (sfx <= nb - d_lo && sfx <= nm - d_lo &&
	       (b->line[nb - sfx] == mf->line[nm - sfx] || !strcmp(b->line[nb - sfx], mf->line[nm - sfx])))
		sfx++;
	d_hi = nb - sfx;
	d_shift = nm - nb;
	/* idx_same: the definitions and ends the two index are the same lines
	 * (at the same numbers when the count is the same, by the same def
	 * lines; else none where they differ and the rest moved with the
	 * lines): then select_fn() picks the same lines in both, the ones
	 * outside d_lo..d_hi, d_shift further on past d_hi */
	if (!b->indexed)
		index_defs(b);
	if (!mf->indexed)
		index_defs(mf);
	idx_same = b->nd == mf->nd && b->ne == mf->ne;
	if (idx_same && !d_shift) {
		idx_same = !memcmp(b->defl + 1, mf->defl + 1, sizeof(int) * (size_t)b->nd) &&
			!memcmp(b->endl + 1, mf->endl + 1, sizeof(int) * (size_t)b->ne);
		for (int d = 1; idx_same && d <= b->nd; d++) {
			const char *x = b->line[b->defl[d]], *y = mf->line[mf->defl[d]];

			idx_same = x == y || !strcmp(x, y);
		}
	} else if (idx_same)
		idx_same = same_idx(b->defl, mf->defl, b->nd) && same_idx(b->endl, mf->endl, b->ne);
}

/* the lines group g selects in the file at hand are the ones it selected in
 * the unmutated file: the same text at the same line numbers, or, all of
 * them past where the two differ, at numbers d_shift further on. A group
 * that held there holds here: what it reads is its own lines, in their
 * order, with the numbers the lines of its statements came from; the
 * numbers of a pass's own output are those of the groups that run */
static int same_lines(const struct srcfile *s, int g)
{
	int sh;

	if (s->bn[g] < 0)
		return 0;
	if (s->bhi[g] < d_lo)
		sh = 0;
	else if (s->blo[g] > d_hi)
		sh = d_shift;
	else
		return 0;	/* one of its lines is not as it was */
	if (idx_same)
		return 1;
	if (*select_fn(s->name, in_fn(&recs[s->group[g]])) || nbody != s->bn[g])
		return 0;
	for (int i = 1; i <= nbody; i++)
		if (bline[i] != s->bl[g][i] + sh || (body[i] != s->bb[g][i] && strcmp(body[i], s->bb[g][i])))
			return 0;
	return 1;
}

enum { PASS_FULL, PASS_SKIP, PASS_LEARN };

/* the ONLY pass of a fresh process over the rules, with mf in place of s's
 * lines: the records of the other files load nothing and fail nothing, so
 * the rules that read s, in file order, are the pass.
 *
 * PASS_SKIP leaves out a group that is clean (learn()) and selects the same
 * lines as in the unmutated file: it holds again, prints nothing and leaves
 * the state the next group reads as it was, but for the statement slots it
 * would have written past what the next "in" makes; a pass that reads one
 * of those (stale_reads) is not the full pass and the caller passes again
 * with PASS_FULL. PASS_LEARN is the full pass over the unmutated file that
 * marks the clean groups. */
static int mutant_pass(struct srcfile *s, struct file *mf, int mode)
{
	void **slotp = mapslot(&files, s->name, 0);
	int cr = -2, rc;

	pass_reset();
	only = s->name;
	*slotp = mf;
	if (mode == PASS_SKIP)
		differ_range(s->base, mf);
	for (int g = 0; g < s->ngroups; g++) {
		int r0 = s->group[g], ri = rule_of[r0], rf0, nf0, sr0;
		long pos0;

		if (ri != cr) {
			if (cr != -2 && rule_failed)
				nfail++;
			cr = ri;
			rule = ri >= 0 ? recs[ri].arg : "";
			rule_line = ri >= 0 ? recs[ri].fnr : 0;
			rule_failed = 0;
		}
		if (mode == PASS_SKIP && s->clean[g] && same_lines(s, g))
			continue;
		rf0 = rule_failed;
		nf0 = nfail;
		sr0 = stale_reads;
		pos0 = mode == PASS_LEARN ? ftell(outf) : 0;
		for (int r = r0; r < s->gend[g]; r++)
			rec_run(&recs[r]);
		if (mode == PASS_LEARN)
			s->clean[g] = !rf0 && !rule_failed && nfail == nf0 && stale_reads == sr0 &&
				pos0 >= 0 && ftell(outf) == pos0;
	}
	if (cr != -2 && rule_failed)
		nfail++;
	*slotp = s->base;
	nrules = nrules_all;
	rule = "";	/* done_rule() counted every rule already */
	rc = pass_end();
	return rc;
}

/* the lines each group of s selects in the unmutated file, and which groups
 * are clean there (mutant_pass()); 0: no scratch file for the pass */
static int learn(struct srcfile *s)
{
	struct amark mk;
	FILE *tf, *was_out = outf;
	int was;

	if (s->learned)
		return 1;
	tf = tmpfile();
	if (!tf)
		return 0;
	was = use_arena(KEEP);
	s->clean = amalloc((size_t)s->ngroups + 1);
	s->bn = amalloc(sizeof(int) * (size_t)(s->ngroups + 1));
	s->bb = amalloc(sizeof(char **) * (size_t)(s->ngroups + 1));
	s->bl = amalloc(sizeof(int *) * (size_t)(s->ngroups + 1));
	s->blo = amalloc(sizeof(int) * (size_t)(s->ngroups + 1));
	s->bhi = amalloc(sizeof(int) * (size_t)(s->ngroups + 1));
	mapclear(&selmemo);	/* its entries of an earlier pass are given back */
	for (int g = 0; g < s->ngroups; g++) {
		s->clean[g] = 0;
		s->bn[g] = -1;
		if (*select_fn(s->name, in_fn(&recs[s->group[g]])))
			continue;
		s->bn[g] = nbody;
		s->blo[g] = INT_MAX;
		s->bhi[g] = 0;
		for (int i = 1; i <= nbody; i++) {
			if (bline[i] < s->blo[g])
				s->blo[g] = bline[i];
			if (bline[i] > s->bhi[g])
				s->bhi[g] = bline[i];
		}
		s->bb[g] = amalloc(sizeof(char *) * (size_t)(nbody + 1));
		s->bl[g] = amalloc(sizeof(int) * (size_t)(nbody + 1));
		memcpy(s->bb[g], body, sizeof(char *) * (size_t)(nbody + 1));
		memcpy(s->bl[g], bline, sizeof(int) * (size_t)(nbody + 1));
	}
	use_arena(WORK);
	mk = amark();
	outf = tf;
	mutant_pass(s, s->base, PASS_LEARN);
	outf = was_out;
	arelease(mk);
	use_arena(was);
	fclose(tf);
	s->learned = 1;
	return 1;
}

/* awk's value of a -v assignment: the escapes its lexer reads */
static char *v_value(const char *s)
{
	char *d = amalloc(strlen(s) + 1), *p = d;

	while (*s) {
		int c = (unsigned char)*s++;

		if (c != '\\') {
			*p++ = (char)c;
			continue;
		}
		c = (unsigned char)*s;
		if (!c) {
			*p++ = '\\';
			break;
		}
		s++;
		switch (c) {
		case '\\': *p++ = '\\'; break;
		case 'n': *p++ = '\n'; break;
		case 't': *p++ = '\t'; break;
		case 'b': *p++ = '\b'; break;
		case 'f': *p++ = '\f'; break;
		case 'r': *p++ = '\r'; break;
		case 'v': *p++ = '\v'; break;
		case 'a': *p++ = '\a'; break;
		default:
			if (isdigit(c)) {
				int n = c - '0';

				if (isdigit((unsigned char)*s)) {
					n = 8 * n + *s++ - '0';
					if (isdigit((unsigned char)*s))
						n = 8 * n + *s++ - '0';
				}
				*p++ = (char)(n & 0xff);
				if (!(n & 0xff)) {
					/* a NUL: the value ends there */
					*p = 0;
					return d;
				}
			} else
				*p++ = (char)c;	/* \c: c */
			break;
		}
	}
	*p = 0;
	return d;
}

/* an awk value from -v: a string, a number too when it looks like one */
struct aval {
	const char *s;
	int num;
	double n;
};

static struct aval aval_of(const char *s)
{
	struct aval v;

	v.s = s;
	v.num = looks_numeric(s);
	v.n = v.num ? strtod(s, NULL) : 0;
	return v;
}

static int sign(int x)
{
	return (x > 0) - (x < 0);
}

/* x compared with v: as numbers when v is one, else as strings */
static int cmp_nv(double x, struct aval v)
{
	if (v.num)
		return (x > v.n) - (x < v.n);
	return sign(strcmp(num2str(x), v.s));
}

static int cmp_vv(struct aval a, struct aval b)
{
	if (a.num && b.num)
		return (a.n > b.n) - (a.n < b.n);
	return sign(strcmp(a.s, b.s));
}

/* awk's substr(s, m[, n]) as one-true-awk 20200816 has it */
static char *awk_substr(const char *s, double fm, int has_n, double fnum)
{
	int k = (int)strlen(s) + 1, m, n;

	if (k <= 1)
		return "";
	m = (int)fm;
	if (m <= 0)
		m = 1;
	else if (m > k)
		m = k;
	n = has_n ? (int)fnum : k - 1;
	if (n < 0)
		n = 0;
	else if (n > k - m)
		n = k - m;
	return sndup(s + m - 1, (size_t)n);
}

/* what edit.awk prints: lines, each with the index of the raw line it is
 * (0 for a new one) */
struct outl {
	char **v;
	int *idx;
	int n, cap;
};

static void out_push(struct outl *o, char *l, int idx)
{
	if (o->n + 2 > o->cap) {
		o->cap = o->cap ? o->cap * 2 : 1024;
		o->v = xrealloc(o->v, sizeof(char *) * (size_t)o->cap);
		o->idx = xrealloc(o->idx, sizeof(int) * (size_t)o->cap);
	}
	o->v[++o->n] = l;
	o->idx[o->n] = idx;
}

/* print s: the lines it holds */
static void out_print(struct outl *o, const char *s)
{
	for (;;) {
		const char *e = strchr(s, '\n');

		if (!e) {
			out_push(o, sdup(s), 0);
			return;
		}
		out_push(o, sndup(s, (size_t)(e - s)), 0);
		s = e + 1;
	}
}

static void out_line(struct outl *o, struct srcfile *s, int i)
{
	out_push(o, s->raw[i], i);
}

/* line[x] for a subscript x: the line whose number prints as x */
static const char *line_at(struct srcfile *s, const char *x, int *idx)
{
	char *e;
	long k;

	*idx = 0;
	if (!isdigit((unsigned char)*x) || (*x == '0'))
		return "";
	errno = 0;
	k = strtol(x, &e, 10);
	if (*e || errno || k < 1 || k > s->nraw)
		return "";
	*idx = (int)k;
	return s->raw[k];
}

static char *indent_of(const char *l)
{
	size_t n = 0;

	while (isblank_c((unsigned char)l[n]))
		n++;
	return sndup(l, n);
}

/* for (j = a; j <= b; j++) print line[j]; 0 when it would not end */
static int out_range(struct outl *o, struct srcfile *s, struct aval a, struct aval b)
{
	int idx, guard = 0;
	double j;

	if (cmp_vv(a, b) > 0)
		return 1;
	{
		const char *l = line_at(s, a.s, &idx);

		if (idx)
			out_line(o, s, idx);
		else
			out_print(o, l);
	}
	j = (a.num ? a.n : str2num(a.s)) + 1;
	while (cmp_nv(j, b) <= 0) {
		const char *l = line_at(s, num2str(j), &idx);

		if (++guard > s->nraw + 2)
			return 0;
		if (idx)
			out_line(o, s, idx);
		else
			out_print(o, l);
		j++;
	}
	return 1;
}

/* edit.awk on s: o gets what it prints; 0 for an edit that would not end */
static int edit(struct srcfile *s, const char *op, const char *va, const char *vb, const char *vc, struct outl *o)
{
	const char *a = v_value(va), *b = v_value(vb), *c = v_value(vc);
	struct aval A = aval_of(a), B = aval_of(b), C = aval_of(c);
	const char *w1 = "", *w2 = "";
	int del = !strcmp(op, "del"), repl = !strcmp(op, "repl"), ins = !strcmp(op, "ins");
	int sub = !strcmp(op, "sub"), move = !strcmp(op, "move"), dup = !strcmp(op, "dup");
	int wrap = !strcmp(op, "wrap"), app = !strcmp(op, "app");
	int NR = s->nraw, idx;

	o->n = 0;
	if (wrap) {
		long p = aindex(c, "~~");

		w1 = awk_substr(c, 1, 1, (double)p - 1);
		w2 = awk_substr(c, (double)p + 2, 0, 0);
	}
	for (int i = 1; i <= NR; i++) {
		const char *li = s->raw[i];
		long p;

		if (del && cmp_nv(i, A) >= 0 && cmp_nv(i, B) <= 0)
			continue;
		if (repl && cmp_nv(i, A) >= 0 && cmp_nv(i, B) <= 0) {
			if (cmp_nv(i, A) == 0)
				out_print(o, cat(indent_of(line_at(s, a, &idx)), c, NULL));
			continue;
		}
		if (ins && cmp_nv(i, A) == 0)
			out_print(o, cat(indent_of(line_at(s, a, &idx)), b, NULL));
		if (sub && cmp_nv(i, A) == 0 && (p = aindex(li, b))) {
			out_print(o, cat(awk_substr(li, 1, 1, (double)p - 1), c, awk_substr(li, (double)p + (double)strlen(b), 0, 0), NULL));
			continue;
		}
		if (move) {
			if (cmp_nv(i, A) >= 0 && cmp_nv(i, B) <= 0)
				continue;
			out_line(o, s, i);
			if (cmp_nv(i, C) == 0 && !out_range(o, s, A, B))
				return 0;
			continue;
		}
		if (dup && cmp_nv(i, C) == 0 && !out_range(o, s, A, B))
			return 0;
		if (wrap && cmp_nv(i, A) == 0) {
			const char *ind = indent_of(line_at(s, a, &idx));

			out_print(o, w1[0] == '#' ? w1 : cat(ind, w1, NULL));
		}
		out_line(o, s, i);
		if (wrap && cmp_nv(i, B) == 0) {
			const char *ind = indent_of(line_at(s, a, &idx));

			out_print(o, w2[0] == '#' ? w2 : cat(ind, w2, NULL));
		}
	}
	/* c > NR */
	if (dup && cmp_nv(NR, C) < 0 && !out_range(o, s, A, B))
		return 0;
	if (app) {
		out_print(o, "");
		out_print(o, "static void rtw_rules_new_site(void)");
		out_print(o, "{");
		if (!out_range(o, s, A, B))
			return 0;
		out_print(o, "}");
	}
	return 1;
}

/* the bytes edit.awk prints (every line with its newline) are s's bytes */
static int same_bytes(struct srcfile *s, struct outl *o)
{
	size_t at = 0, n;

	for (int i = 1; i <= o->n; i++) {
		n = strlen(o->v[i]);
		if (at + n + 1 > s->len || memcmp(s->bytes + at, o->v[i], n) || s->bytes[at + n] != '\n')
			return 0;
		at += n + 1;
	}
	return at == s->len;
}

/* the lines the pass reads from what edit.awk printed */
static struct file *file_of(struct srcfile *s, struct outl *o)
{
	struct file *f = amalloc(sizeof(*f));

	memset(f, 0, sizeof(*f));
	f->line = amalloc(sizeof(char *) * (size_t)(o->n + 2));
	for (int i = 1; i <= o->n; i++) {
		if (o->idx[i])
			f->line[i] = s->base->line[o->idx[i]];
		else {
			char *l = sdup(o->v[i]);

			for (char *q = l; *q; q++)
				*q = (char)mapped_c((unsigned char)*q);
			f->line[i] = l;
		}
	}
	f->n = o->n ? o->n : -1;
	return f;
}

/* POSIX read -r with IFS=tab into n variables (v[1..n]) */
static void ifs_read(const char *line, int n, char **v)
{
	const char *p = line;

	for (int i = 1; i <= n; i++)
		v[i] = "";
	while (*p == '\t')
		p++;
	for (int i = 1; i <= n && *p; i++) {
		if (i == n) {
			size_t k = strlen(p);

			while (k && p[k - 1] == '\t')
				k--;
			v[i] = sndup(p, k);
			break;
		}
		{
			const char *e = strchr(p, '\t');

			if (!e) {
				v[i] = sdup(p);
				p += strlen(p);
				break;
			}
			v[i] = sndup(p, (size_t)(e - p));
			p = e;
			while (*p == '\t')
				p++;
		}
	}
}

/* IFS= read -r: one line, its newline gone; NULL at the end */
static char *read_line(FILE *fp)
{
	char *line = NULL, *r;
	size_t cap = 0;
	ssize_t len = getline(&line, &cap, fp);

	if (len < 0) {
		free(line);
		return NULL;
	}
	if (len && line[len - 1] == '\n')
		line[--len] = 0;
	r = sndup(line, (size_t)len);
	free(line);
	return r;
}

static const char *m_hand, *m_work, *m_mark;
static int m_full, m_stats;

/* the time into the mark, once a second at most: the watchdog reads whole
 * seconds */
static void mark_time(void)
{
	static time_t last;
	char tmp[4096];
	FILE *fp;
	time_t now = time(NULL);

	if (!m_mark || !*m_mark || now == last)
		return;
	last = now;
	snprintf(tmp, sizeof(tmp), "%s.%ld", m_mark, (long)getpid());
	fp = fopen(tmp, "w");
	if (!fp)
		return;
	fprintf(fp, "%ld\n", (long)now);
	fclose(fp);
	rename(tmp, m_mark);
}

static int mkdirs(const char *path)
{
	char buf[4096];
	size_t n = strlen(path);

	if (n + 1 > sizeof(buf))
		return -1;
	memcpy(buf, path, n + 1);
	for (char *p = buf + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			if (mkdir(buf, 0777) && errno != EEXIST)
				return -1;
			*p = '/';
		}
	return mkdir(buf, 0777) && errno != EEXIST ? -1 : 0;
}

/* perl -0pi -e subst on a copy of s in the worker's overlay: the bytes after */
static char *perl_copy(struct srcfile *s, const char *subst, int k, size_t *len)
{
	char *dir = cat(m_work, "/w", istr(k), NULL), *path = cat(dir, "/", s->name, NULL);
	char *d = sdup(path), *slash = strrchr(d, '/');
	FILE *fp;
	pid_t pid;
	int wst;

	*slash = 0;
	if (mkdirs(d))
		return NULL;
	fp = fopen(path, "wb");
	if (!fp)
		return NULL;
	if (s->len && fwrite(s->bytes, 1, s->len, fp) != s->len) {
		fclose(fp);
		return NULL;
	}
	if (fclose(fp))
		return NULL;
	fflush(stdout);
	fflush(stderr);
	/* posix_spawnp(), not fork(): a worker holds the parse of every file,
	 * and a fork copies its page tables for each record */
	{
		char *argv[] = { "perl", "-0pi", "-e", (char *)subst, path, NULL };

		if (posix_spawnp(&pid, "perl", NULL, NULL, argv, environ))
			return NULL;
	}
	while (waitpid(pid, &wst, 0) < 0 && errno == EINTR)
		;
	return read_bytes(path, len);
}

/* one mutant: its tsv line into row (NULL: none, the worker cannot go on) */
static char *one_mutant(int i, const char *listline, int k)
{
	char *v[9], *name, *file, *logdir, *log, *why = NULL;
	struct srcfile *s;
	struct file *mf = NULL;
	FILE *lf;
	int rc;

	/* the log first, line by line: a worker that dies under this mutant
	 * leaves what its pass printed up to there */
	logdir = cat(m_work, "/r/", istr(i), NULL);
	log = cat(logdir, "/t.log", NULL);
	if (mkdirs(logdir))
		return NULL;
	lf = fopen(log, "w");
	if (!lf)
		return NULL;
	setvbuf(lf, NULL, _IOLBF, 0);
	ifs_read(cat(istr(i), "\t", listline, NULL), 8, v);
	if (!strcmp(v[2], "p")) {
		FILE *hf = fopen(cat(m_hand, "/", istr(i), NULL), "r");
		char *subst, *bytes;
		size_t len;

		if (!hf) {
			fclose(lf);
			return NULL;
		}
		name = read_line(hf);
		file = read_line(hf);
		subst = read_line(hf);
		fclose(hf);
		if (!name || !file || !subst) {
			fclose(lf);
			return NULL;
		}
		s = source(file);
		bytes = perl_copy(s, subst, k, &len);
		if (!bytes) {
			fclose(lf);
			return NULL;
		}
		if (len == s->len && !memcmp(bytes, s->bytes, len))
			why = cat("STALE: the pattern does not match ", file, NULL);
		else {
			mf = amalloc(sizeof(*mf));
			memset(mf, 0, sizeof(*mf));
			lines_of(mf, bytes, len);
		}
		free(bytes);
	} else {
		struct outl o = { 0 };

		name = v[3];
		file = v[4];
		s = source(file);
		if (!edit(s, v[5], v[6], v[7], v[8], &o)) {
			free(o.v);
			free(o.idx);
			fclose(lf);
			return cat(name, "\t-abort\tthe edit does not end (", v[5], ")", NULL);
		}
		if (same_bytes(s, &o))
			why = cat("STALE: the edit changes nothing in ", file, NULL);
		else
			mf = file_of(s, &o);
		free(o.v);
		free(o.idx);
	}
	if (why) {
		fclose(lf);
		return cat(name, "\t-abort\t", why, NULL);
	}
	outf = lf;
	if (!m_full && learn(s)) {
		rc = mutant_pass(s, mf, PASS_SKIP);
		if (stale_reads) {
			n_full_again++;
			if (fflush(lf) || ftruncate(fileno(lf), 0) || fseek(lf, 0, SEEK_SET)) {
				fclose(lf);
				outf = stdout;
				return NULL;
			}
			rc = mutant_pass(s, mf, PASS_FULL);
		}
	} else
		rc = mutant_pass(s, mf, PASS_FULL);
	outf = stdout;
	if (fclose(lf))
		return NULL;
	return cat(name, "\t", istr(rc), "\t", log, NULL);
}

/* the name of mutant i (its line of the list) */
static char *name_of(int i, const char *listline)
{
	char *v[9], *name = NULL;

	ifs_read(cat(istr(i), "\t", listline, NULL), 8, v);
	if (strcmp(v[2], "p"))
		return v[3];
	{
		FILE *hf = fopen(cat(m_hand, "/", istr(i), NULL), "r");

		if (hf) {
			name = read_line(hf);
			fclose(hf);
		}
	}
	return name ? name : cat("mutant ", istr(i), NULL);
}

/* the end of a worker that is its own fault: an exit, or a signal the
 * process raises on itself (abort, a bad address, a bad instruction) */
static int own_fault(int wst)
{
	if (WIFEXITED(wst))
		return 1;
	switch (WTERMSIG(wst)) {
	case SIGABRT:
	case SIGSEGV:
	case SIGBUS:
	case SIGILL:
	case SIGFPE:
	case SIGTRAP:
		return 1;
	}
	return 0;
}

/* the mutant worker k was on when it ended: the one after the last of its
 * rows (a row the end cut short is taken out of <work>/rows.<k>); -1: the
 * file cannot be read */
static int next_of(int k, int jobs)
{
	char *path = cat(m_work, "/rows.", istr(k), NULL), *b;
	size_t len, keep = 0;
	int last = 0;

	b = read_bytes(path, &len);
	if (!b)
		return k;
	for (size_t at = 0; at < len;) {
		char *nl = memchr(b + at, '\n', len - at), *e;
		long i;

		if (!nl)
			break;
		i = strtol(b + at, &e, 10);
		if (*e == '\t' && i > last)
			last = (int)i;
		at = (size_t)(nl - b) + 1;
		keep = at;
	}
	free(b);
	if (keep != len && truncate(path, (off_t)keep)) {
		fprintf(stderr, "rules: %s: %s\n", path, strerror(errno));
		return -1;
	}
	return last ? last + jobs : k;
}

/* one row more for worker k's slice */
static int add_row(int k, int i, const char *row)
{
	FILE *rf = fopen(cat(m_work, "/rows.", istr(k), NULL), "a");

	if (!rf)
		return 0;
	fprintf(rf, "%d\t%s\n", i, row);
	return !fclose(rf);
}

/* worker k on its slice from mutant <from>: "number TAB row" a mutant into
 * <work>/rows.<k>; it stops when the engine that started it is gone */
static pid_t spawn(int k, int from, int jobs, int n, char **lines, pid_t parent)
{
	pid_t pid;

	fflush(stdout);
	fflush(stderr);
	pid = fork();
	if (pid < 0)
		fprintf(stderr, "rules: fork: %s\n", strerror(errno));
	if (pid)
		return pid;
#ifdef __linux__
	/* a worker's own fault is caught, its log named and the worker started
	 * again (own_fault()): its core dump serves nothing, and where cores go
	 * to a program (a "|" core_pattern) each one costs about a second, with
	 * at most core_pipe_limit at once for the whole system */
	prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
#endif
	{
		FILE *rf = fopen(cat(m_work, "/rows.", istr(k), NULL), "a");
		int ok = rf != NULL;

		for (int i = from; ok && i <= n; i += jobs) {
			struct amark mk;
			char *row;

			if (getppid() != parent)
				_exit(1);
			mk = amark();
			row = one_mutant(i, lines[i], k);
			if (!row || fprintf(rf, "%d\t%s\n", i, row) < 0 || fflush(rf))
				ok = 0;
			arelease(mk);
			mark_time();
		}
		if (rf && fclose(rf))
			ok = 0;
		if (m_stats)
			fprintf(stderr, "rules: worker %d: %ld mutants passed again in full\n", k, n_full_again);
		fflush(stdout);
		fflush(stderr);
		_exit(ok ? 0 : 1);
	}
}

static int run_mutants(const char *list, const char *tsv, int jobs)
{
	FILE *lf = fopen(list, "r");
	char **lines = NULL, *l;
	int n = 0, cap = 0, fails = 0, rc = 2;
	FILE *tf;
	pid_t *pids = NULL;
	char **rows = NULL;

	if (!lf) {
		fprintf(stderr, "rules: cannot read the list %s\n", list);
		return 2;
	}
	use_arena(KEEP);
	while ((l = read_line(lf))) {
		if (n + 2 > cap) {
			cap = cap ? cap * 2 : 4096;
			lines = xrealloc(lines, sizeof(char *) * (size_t)cap);
		}
		lines[++n] = l;
	}
	fclose(lf);
	/* every file of the list read before the workers start (they share it) */
	for (int i = 1; i <= n; i++) {
		char *v[9];

		ifs_read(cat(istr(i), "\t", lines[i], NULL), 8, v);
		if (!strcmp(v[2], "p")) {
			FILE *hf = fopen(cat(m_hand, "/", istr(i), NULL), "r");

			if (hf) {
				char *nm = read_line(hf), *file = nm ? read_line(hf) : NULL;

				if (file)
					source(file);
				fclose(hf);
			}
		} else if (*v[4])
			source(v[4]);
	}
	use_arena(WORK);
	/* and what the unmutated files give each group, once for all workers;
	 * their statements kept, the patterns' answers on them with them */
	interning = m_full ? 0 : 2;
	for (size_t j = 0; !m_full && j < srcfiles.cap; j++)
		if (srcfiles.k[j] && !learn(srcfiles.v[j])) {
			fprintf(stderr, "rules: no scratch file: %s\n", strerror(errno));
			goto out;
		}
	interning = m_full ? 0 : 1;
	if (m_stats)
		fprintf(stderr, "rules: %d statements kept\n", nint);
	if (jobs < 1)
		jobs = 1;
	{
		pids = xrealloc(NULL, sizeof(pid_t) * (size_t)(jobs + 1));
		rows = xrealloc(NULL, sizeof(char *) * (size_t)(n + 1));
		pid_t parent = getpid();
		int alive = 0;

		for (int i = 1; i <= n; i++)
			rows[i] = NULL;
		for (int k = 1; k <= jobs; k++) {
			pids[k] = spawn(k, k, jobs, n, lines, parent);
			if (pids[k] < 0)
				goto out;
			alive++;
		}
		/* a worker that ends before its slice does: the mutant it was on is
		 * ABORTED; after a fault of its own (a crash, a failing exit) a new
		 * worker takes the rest of the slice, after a signal from outside
		 * (the time limit's TERM and KILL) none does */
		while (alive) {
			int wst, k, next;
			pid_t p = waitpid(-1, &wst, 0);
			char *how;

			if (p < 0) {
				if (errno == EINTR)
					continue;
				fprintf(stderr, "rules: wait: %s\n", strerror(errno));
				goto out;
			}
			for (k = 1; k <= jobs && pids[k] != p; k++)
				;
			if (k > jobs)
				continue;
			pids[k] = 0;
			alive--;
			if (WIFEXITED(wst) && !WEXITSTATUS(wst))
				continue;
			fails++;
			how = WIFEXITED(wst) ? cat("exit ", istr(WEXITSTATUS(wst)), NULL)
					     : cat("signal ", istr(WTERMSIG(wst)), NULL);
			next = next_of(k, jobs);
			if (next < 0)
				goto out;
			if (next > n) {
				fprintf(stdout, "worker %d ended (%s) after its last mutant\n", k, how);
				continue;
			}
			fprintf(stdout, "worker %d ended (%s) on mutant %d (%s)\n", k, how, next,
				name_of(next, lines[next]));
			if (!own_fault(wst))
				continue;
			{
				/* with the log of its pass, as far as it got */
				char *lp = cat(m_work, "/r/", istr(next), "/t.log", NULL);
				struct stat ls;

				if (!add_row(k, next, cat(name_of(next, lines[next]), "\t-abort\t", how,
							  ": the rules pass did not finish",
							  stat(lp, &ls) ? "" : "\t", stat(lp, &ls) ? "" : lp, NULL)))
					goto out;
			}
			if (next + jobs <= n) {
				pids[k] = spawn(k, next + jobs, jobs, n, lines, parent);
				if (pids[k] < 0)
					goto out;
				alive++;
			}
		}
		/* the rows in the order of the list */
		use_arena(KEEP);
		for (int k = 1; k <= jobs; k++) {
			FILE *rf = fopen(cat(m_work, "/rows.", istr(k), NULL), "r");

			if (!rf)
				continue;
			while ((l = read_line(rf))) {
				char *e;
				long i = strtol(l, &e, 10);

				if (*e == '\t' && i >= 1 && i <= n)
					rows[i] = e + 1;
			}
			fclose(rf);
		}
		tf = fopen(tsv, "w");
		if (!tf) {
			fprintf(stderr, "rules: cannot write %s\n", tsv);
			goto out;
		}
		/* every mutant has its line: one whose worker a signal from outside
		 * ended before it has none (-none: ABORTED, or TIMEOUT when the time
		 * limit sent that signal: the library knows which) */
		for (int i = 1; i <= n; i++) {
			if (!rows[i])
				rows[i] = cat(name_of(i, lines[i]), "\t-none", NULL);
			fprintf(tf, "%s\n", rows[i]);
		}
		if (fclose(tf))
			goto out;
	}
	fflush(stdout);
	rc = fails ? 1 : 0;
out:
	free(rows);
	free(pids);
	free(lines);
	return rc;
}

static const char *env(const char *name)
{
	const char *v = getenv(name);

	return v ? v : "";
}

int main(int argc, char **argv)
{
	static char outbuf[1 << 16];
	int i;

	outf = stdout;
	setvbuf(stdout, outbuf, _IOFBF, sizeof(outbuf));
	src = *env("SRC") ? env("SRC") : "../..";
	overlay = env("OVERLAY");
	only = env("ONLY");
	gen = *env("GEN") != 0;
	dump = *env("DUMP") != 0;
	kernels = *env("KERNELS") ? env("KERNELS") : "6.1.0 6.12.0";
	nkernels = splitws(kernels, &kernel_v);
	for (i = 1; i < argc; i++) {
		FILE *fp = fopen(argv[i], "r");
		char *line;
		int fnr = 0;

		if (!fp) {
			fflush(outf);
			fprintf(stderr, "rules: can't open file %s\n", argv[i]);
			exit(2);
		}
		while ((line = read_line(fp)))
			rec_add(argv[i], ++fnr, line);
		fclose(fp);
	}
	if (!*env("MUTANT_LIST"))
		return full_pass();

	/* the mutants: the rules as a whole hold first */
	m_hand = env("MUTANT_HAND");
	m_work = env("MUTANT_WORK");
	m_mark = env("MUTANT_MARK");
	if (!*m_work || !*env("MUTANT_TSV")) {
		fprintf(stderr, "rules: MUTANT_LIST needs MUTANT_WORK and MUTANT_TSV\n");
		return 2;
	}
	gen = dump = 0;
	overlay = "";
	only = "";
	load_known();
	rule_of = xrealloc(NULL, sizeof(int) * (size_t)(nrecs + 1));
	m_full = *env("MUTANT_FULL") != 0;
	m_stats = *env("MUTANT_STATS") != 0;
	for (int r = -1, k = 0; k < nrecs; k++) {
		if (!strcmp(recs[k].op, "rule"))
			r = k;
		rule_of[k] = r;
	}
	nrules_all = -1;
	{
		FILE *null = fopen("/dev/null", "w");
		struct amark mk;

		use_arena(WORK);
		mk = amark();
		outf = null;
		pass_reset();
		if (full_pass()) {
			outf = stdout;
			fprintf(stdout, "the tree fails the rules without a mutation\n");
			return 2;
		}
		nrules_all = nrules;
		outf = stdout;
		fclose(null);
		arelease(mk);
	}
	{
		const char *j = env("MUTANT_JOBS");
		int jobs = *j ? atoi(j) : 1;

		return run_mutants(env("MUTANT_LIST"), env("MUTANT_TSV"), jobs);
	}
}
