// SPDX-License-Identifier: GPL-2.0
/*
 * Model check of the RX walk hold (os_dep/linux/usb_ops_linux.c): the steps
 * of usb_rx_walk_hold(), usb_rx_walk_release(), usb_rx_walk_end() and the
 * two walks, the tasklet's and the NAPI poll's, as extract.awk reads them out
 * of the source, run by holders and walkers on CPUs of their own, in every
 * interleaving.
 *
 * Memory: a CPU's set_bit(), clear_bit() and clear_bit_unlock() go to a store
 * buffer of its own and reach memory later, in program order, at any step
 * of the run; the CPU itself reads its own latest one. A full barrier
 * (smp_mb(), smp_mb__after_atomic(), test_and_set_bit(), the
 * set_current_state() of a wait) empties the buffer first, and so does the
 * wake_up() step. That is stronger than the kernel's (a lock release only
 * orders the earlier stores); the source puts a barrier before every wake, so
 * nothing rests on the difference. That is the
 * reordering the protocol has to hold against: a store and a later load of
 * another bit.
 *
 * wait_event_hrtimeout() is the kernel's (the same ___wait_event() loop as
 * wait_event_timeout(), with an hrtimer for the bound): a look at the condition, then
 * prepare (on the queue, full barrier), a look, and a sleep that a wake_up()
 * after the prepare ends; it prepares and looks again after a wake. A
 * wake_up() takes every waiter off the queue and wakes it. A timeout is a
 * step only where the mode allows one.
 *
 * What must hold, in every interleaving:
 *  - no holder is past its hold while a walker walks a buffer;
 *  - every holder gets its hold and releases it: a run that stops with a
 *    holder asleep or waiting out a sleep lost its wake; without timeouts
 *    that is a failure.
 * With timeouts it must also hold when every wake is lost (the fallback).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BIT_W = 1, BIT_H = 2 };

enum op {
	OP_SET, OP_CLR, OP_FLUSH, OP_TAS_HOLD, OP_ENTER, OP_LEAVE, OP_WAIT, OP_SLEEP, OP_JUMP,
	OP_WAKE, OP_WAKE_IF_HOLD, OP_WAKE_IF_QUEUED, OP_BAIL_IF_HOLD, OP_TAS_WALK, OP_LOOP, OP_WALKED, OP_DONE,
};

static const char *const op_name[] = {
	"set", "clear", "barrier", "test_and_set(W) for the hold", "hold taken", "release", "wait",
	"sleep", "jump", "wake", "wake if H", "wake if a task is on the queue", "bail if H", "test_and_set(W) for the walk", "walk loop",
	"buffer walked", "done",
};

struct insn {
	enum op op;
	int arg;	/* SET/CLR: the bit; TAS_HOLD: where a failure goes; JUMP: target; LOOP: looks at H; */
	int arg2;	/* LOOP: where the loop exits */
};

#define MAX_INSN 64
struct prog {
	struct insn in[MAX_INSN];
	int n;
};

/* the program text, one line per function */
#define MAX_TOK 64
struct fn {
	char name[64];
	char tok[MAX_TOK][8];
	int n;
};
static struct fn fns[8];
static int nfns;

static struct fn *fn_get(const char *name)
{
	for (int i = 0; i < nfns; i++)
		if (!strcmp(fns[i].name, name))
			return &fns[i];
	fprintf(stderr, "model: the steps of %s are missing\n", name);
	exit(2);
}

static int compile_err;

static void bad(const char *what, const char *fn, const char *tok)
{
	fprintf(stderr, "model: %s: %s (step %s)\n", fn, what, tok);
	compile_err = 1;
}

static void emit(struct prog *p, enum op op, int arg, int arg2)
{
	if (p->n >= MAX_INSN) {
		fprintf(stderr, "model: program too long\n");
		exit(2);
	}
	p->in[p->n].op = op;
	p->in[p->n].arg = arg;
	p->in[p->n].arg2 = arg2;
	p->n++;
}

/* the steps of a release or a walk's end, from tok[i] up to n; END stands for usb_rx_walk_end() */
static void compile_tail(struct prog *p, const struct fn *f, int i, int n, int depth)
{
	for (; i < n; i++) {
		const char *t = f->tok[i];

		if (!strcmp(t, "CW"))
			emit(p, OP_CLR, BIT_W, 0);
		else if (!strcmp(t, "CH"))
			emit(p, OP_CLR, BIT_H, 0);
		else if (!strcmp(t, "MB"))
			emit(p, OP_FLUSH, 0, 0);
		else if (!strcmp(t, "MBB") || !strcmp(t, "QE") || !strcmp(t, "KK") || !strcmp(t, "BE") || !strcmp(t, "RET"))
			;	/* orders nothing of a later load; the kick and the queue are not modeled */
		else if (!strcmp(t, "WK"))
			emit(p, OP_WAKE, 0, 0);
		else if (!strcmp(t, "TH") && i + 1 < n && !strcmp(f->tok[i + 1], "WK")) {
			emit(p, OP_WAKE_IF_HOLD, 0, 0);
			i++;
		} else if (!strcmp(t, "WQA") && i + 1 < n && !strcmp(f->tok[i + 1], "WK")) {
			emit(p, OP_WAKE_IF_QUEUED, 0, 0);
			i++;
		} else if (!strcmp(t, "END")) {
			const struct fn *e = fn_get("usb_rx_walk_end");

			if (depth)
				bad("calls itself", f->name, t);
			else
				compile_tail(p, e, 0, e->n, 1);
		} else
			bad("a step the model does not know here", f->name, t);
	}
}

static void compile_holder(struct prog *p)
{
	const struct fn *h = fn_get("usb_rx_walk_hold");
	const struct fn *r = fn_get("usb_rx_walk_release");
	const struct fn *b = fn_get("usb_rx_walk_bound");
	int i, tas = -1, ret = -1, fix;

	if (b->n != 1 || strcmp(b->tok[0], "BND"))
		bad("RTW_RX_WALK_WAIT_NS is not a time from above 0 up to 2 ms", b->name, b->n ? b->tok[0] : "-");

	for (i = 0; i < h->n; i++)
		if (!strcmp(h->tok[i], "NTW")) {
			if (tas >= 0)
				bad("takes the walker bit twice", h->name, h->tok[i]);
			tas = i;
		}
	if (tas < 0) {
		bad("never takes the walker bit (if (!test_and_set_bit(...)))", h->name, "-");
		return;
	}
	for (i = tas + 1; i < h->n; i++)
		if (!strcmp(h->tok[i], "RET")) {
			ret = i;
			break;
		}
	if (ret < 0)
		bad("does not return when it has the walker bit", h->name, "-");

	for (i = 0; i < tas; i++) {
		const char *t = h->tok[i];

		if (!strcmp(t, "SH"))
			emit(p, OP_SET, BIT_H, 0);
		else if (!strcmp(t, "CH"))
			emit(p, OP_CLR, BIT_H, 0);
		else if (!strcmp(t, "MB"))
			emit(p, OP_FLUSH, 0, 0);
		else if (!strcmp(t, "BD") || !strcmp(t, "BE") || !strcmp(t, "MBB"))
			;
		else
			bad("a step the model does not know before the test_and_set_bit()", h->name, t);
	}
	fix = p->n;
	emit(p, OP_TAS_HOLD, -1, 0);
	for (i = tas + 1; i < ret; i++) {
		const char *t = h->tok[i];

		if (!strcmp(t, "SH"))
			emit(p, OP_SET, BIT_H, 0);
		else if (!strcmp(t, "MB"))
			emit(p, OP_FLUSH, 0, 0);
		else if (!strcmp(t, "BD") || !strcmp(t, "BE") || !strcmp(t, "MBB"))
			;
		else
			bad("a step the model does not know on the way out with the hold", h->name, t);
	}
	emit(p, OP_ENTER, 0, 0);
	emit(p, OP_LEAVE, 0, 0);
	compile_tail(p, r, 0, r->n, 0);
	emit(p, OP_DONE, 0, 0);

	p->in[fix].arg = p->n;
	for (i = ret + 1; i < h->n; i++) {
		const char *t = h->tok[i];

		if (!strcmp(t, "BE") || !strcmp(t, "BD"))
			;
		else if (!strcmp(t, "WT"))
			bad("waits with a bound in jiffies (a tick or two, 20 ms at HZ=100), not in real time", h->name, t);
		else if (!strcmp(t, "WH")) {
			if (i + 1 < h->n && !strcmp(h->tok[i + 1], "NTWK")) {
				/* the timeout is the protocol's fallback: it must be a bounded one */
				if (i + 2 < h->n && !strcmp(h->tok[i + 2], "BND")) {
					emit(p, OP_WAIT, 0, 0);
					i += 2;
				} else {
					bad("waits with no bound, or one that is not RTW_RX_WALK_WAIT_NS", h->name, t);
					i++;
				}
			} else
				bad("waits for something else than the walker bit clear", h->name, t);
		} else if (!strcmp(t, "SLP"))
			emit(p, OP_SLEEP, 0, 0);
		else
			bad("a step the model does not know where the hold waits", h->name, t);
	}
	emit(p, OP_JUMP, 0, 0);
}

static void compile_walker(struct prog *p, const char *name)
{
	const struct fn *w = fn_get(name);
	int i, dq = -1, took = 0, loop;

	for (i = 0; i < w->n; i++)
		if (!strcmp(w->tok[i], "DQ")) {
			dq = i;
			break;
		}
	if (dq < 0) {
		bad("takes no buffer off the queue", name, "-");
		return;
	}
	for (i = 0; i < dq; i++) {
		const char *t = w->tok[i];

		if (!strcmp(t, "TH") && i + 1 < dq && !strcmp(w->tok[i + 1], "RET")) {
			emit(p, OP_BAIL_IF_HOLD, 0, 0);
			i++;
		} else if (!strcmp(t, "TW")) {
			/* what it does when the bit is taken, up to its return, stays out */
			while (i + 1 < dq && strcmp(w->tok[i + 1], "RET"))
				i++;
			i++;
			emit(p, OP_TAS_WALK, 0, 0);
			took++;
		} else if (!strcmp(t, "NTH") && i == dq - 1)
			;	/* the loop's own look, below */
		else
			bad("a step the model does not know before the walk", name, t);
	}
	if (took != 1)
		bad("does not take the walker bit once before it walks", name, "-");
	loop = p->n;
	emit(p, OP_LOOP, dq > 0 && !strcmp(w->tok[dq - 1], "NTH"), -1);
	emit(p, OP_WALKED, loop, 0);
	p->in[loop].arg2 = p->n;
	/* the loop's body (the aggregate, a kick, a break) up to where the walk ends */
	for (i = dq + 1; i < w->n; i++) {
		const char *t = w->tok[i];

		if (!strcmp(t, "KK") || !strcmp(t, "RET"))
			continue;
		break;
	}
	compile_tail(p, w, i, w->n, 0);
	emit(p, OP_DONE, 0, 0);
}

/* ---- the state ---- */

#define MAX_THR 4
#define BUF 6

struct thr {
	uint8_t pc;
	uint8_t sub;	/* OP_WAIT: 0 first look, 1 prepare, 2 look, 3 asleep */
	uint8_t queued;	/* on the wait queue */
	uint8_t woken;
	uint8_t bn;
	uint8_t buf[BUF];	/* bit | value << 4, oldest first */
};

struct state {
	uint8_t mem;
	uint8_t queue;	/* buffers on rx_skb_queue */
	uint8_t held;	/* holders past their hold */
	uint8_t walking;	/* walkers inside a buffer */
	struct thr t[MAX_THR];
};

struct node {
	struct state s;
	int parent;
	int8_t who;	/* the thread that stepped here, -1 for a flush by it: -(who + 2) */
	uint8_t op;
};

struct scenario {
	const char *name;
	int nthr;
	const struct prog *prog[MAX_THR];
	int holder[MAX_THR];
	int queue;
};

struct mode {
	int timeouts;
	int lose_wakes;
};

static struct node *nodes;
static size_t nnodes, cap;
static int *hash;
static size_t hcap;

static uint64_t fnv(const struct state *s)
{
	const uint8_t *p = (const uint8_t *)s;
	uint64_t h = 1469598103934665603ULL;

	for (size_t i = 0; i < sizeof(*s); i++)
		h = (h ^ p[i]) * 1099511628211ULL;
	return h;
}

static void hash_grow(void);

/* index of the state, added if new; *fresh says which */
static int intern(const struct state *s, int parent, int who, int op, int *fresh)
{
	size_t i;

	if ((nnodes + 1) * 2 > hcap)
		hash_grow();
	for (i = fnv(s) & (hcap - 1); hash[i] >= 0; i = (i + 1) & (hcap - 1))
		if (!memcmp(&nodes[hash[i]].s, s, sizeof(*s))) {
			*fresh = 0;
			return hash[i];
		}
	if (nnodes == cap) {
		cap = cap ? cap * 2 : 1 << 16;
		nodes = realloc(nodes, cap * sizeof(*nodes));
		if (!nodes)
			exit(3);
	}
	nodes[nnodes].s = *s;
	nodes[nnodes].parent = parent;
	nodes[nnodes].who = who;
	nodes[nnodes].op = op;
	hash[i] = nnodes;
	*fresh = 1;
	return nnodes++;
}

static void hash_grow(void)
{
	size_t n = hcap ? hcap * 2 : 1 << 17;

	free(hash);
	hash = malloc(n * sizeof(*hash));
	if (!hash)
		exit(3);
	memset(hash, 0xff, n * sizeof(*hash));
	hcap = n;
	for (size_t k = 0; k < nnodes; k++) {
		size_t i;

		for (i = fnv(&nodes[k].s) & (hcap - 1); hash[i] >= 0; i = (i + 1) & (hcap - 1))
			;
		hash[i] = (int)k;
	}
}

static int view(const struct state *s, const struct thr *t, int bit)
{
	for (int i = t->bn - 1; i >= 0; i--)
		if ((t->buf[i] & 0xf) == bit)
			return t->buf[i] >> 4;
	return !!(s->mem & bit);
}

static void flush_one(struct state *s, struct thr *t)
{
	int bit = t->buf[0] & 0xf;

	if (t->buf[0] >> 4)
		s->mem |= bit;
	else
		s->mem &= ~bit;
	memmove(t->buf, t->buf + 1, --t->bn);
	t->buf[t->bn] = 0;
}

static void flush_all(struct state *s, struct thr *t)
{
	while (t->bn)
		flush_one(s, t);
}

/* waitqueue_active(): a task on the queue (written under the queue's lock, read without it) */
static int queued(const struct state *s, int nthr)
{
	for (int k = 0; k < nthr; k++)
		if (s->t[k].queued)
			return 1;
	return 0;
}

static void wake_all(struct state *s, int nthr)
{
	for (int k = 0; k < nthr; k++)
		if (s->t[k].queued) {
			s->t[k].queued = 0;
			s->t[k].woken = 1;
		}
}

static const char *failure;
static FILE *errf;	/* where a failure is told: nowhere for the self-check */

/*
 * One step of thread k from s into *n. Returns 0 when the thread cannot
 * step (done, or asleep); timeout picks the timeout step of a sleep.
 */
static int step(const struct scenario *sc, const struct mode *m, const struct state *s, int k, int timeout,
		struct state *n)
{
	const struct prog *p = sc->prog[k];
	const struct thr *t0 = &s->t[k];
	const struct insn *in = &p->in[t0->pc];
	struct thr *t;

	*n = *s;
	t = &n->t[k];
	switch (in->op) {
	case OP_DONE:
		return 0;
	case OP_SET:
	case OP_CLR:
		if (timeout)
			return 0;
		if (t->bn == BUF)
			flush_one(n, t);
		t->buf[t->bn++] = in->arg | (in->op == OP_SET) << 4;
		t->pc++;
		return 1;
	case OP_FLUSH:
		if (timeout)
			return 0;
		flush_all(n, t);
		t->pc++;
		return 1;
	case OP_TAS_HOLD:
		if (timeout)
			return 0;
		flush_all(n, t);
		if (n->mem & BIT_W) {
			t->pc = in->arg;
		} else {
			n->mem |= BIT_W;
			t->pc++;
		}
		return 1;
	case OP_TAS_WALK:
		if (timeout)
			return 0;
		flush_all(n, t);
		if (n->mem & BIT_W) {
			t->pc = p->n - 1;	/* bails: OP_DONE */
		} else {
			n->mem |= BIT_W;
			t->pc++;
		}
		return 1;
	case OP_ENTER:
		if (timeout)
			return 0;
		if (n->walking && !failure)
			failure = "a holder is past its hold while a walker walks a buffer";
		n->held++;
		t->pc++;
		return 1;
	case OP_LEAVE:
		if (timeout)
			return 0;
		n->held--;
		t->pc++;
		return 1;
	case OP_JUMP:
		if (timeout)
			return 0;
		t->pc = in->arg;
		return 1;
	case OP_WAKE:
	case OP_WAKE_IF_HOLD:
	case OP_WAKE_IF_QUEUED:
		if (timeout)
			return 0;
		if (in->op == OP_WAKE ||
		    (in->op == OP_WAKE_IF_HOLD ? view(n, t, BIT_H) : queued(n, sc->nthr))) {
			/*
			 * wake_up() takes and gives up the queue's lock: what this
			 * CPU stored before is seen by a waiter that takes the lock
			 * after it (its prepare, after the wake).
			 */
			flush_all(n, t);
			if (!m->lose_wakes)
				wake_all(n, sc->nthr);
		}
		t->pc++;
		return 1;
	case OP_BAIL_IF_HOLD:
		if (timeout)
			return 0;
		t->pc = view(n, t, BIT_H) ? p->n - 1 : t->pc + 1;
		return 1;
	case OP_LOOP:
		if (timeout)
			return 0;
		if ((in->arg && view(n, t, BIT_H)) || !n->queue) {
			t->pc = in->arg2;
			return 1;
		}
		n->queue--;
		if (n->held && !failure)
			failure = "a walker walks a buffer while a holder is past its hold";
		n->walking++;
		t->pc++;
		return 1;
	case OP_WALKED:
		if (timeout)
			return 0;
		n->walking--;
		t->pc = in->arg;
		return 1;
	case OP_SLEEP:
		/* the old poll: only time ends it */
		if (!timeout || !m->timeouts)
			return 0;
		t->pc++;
		return 1;
	case OP_WAIT:
		switch (t->sub) {
		case 0:
			if (timeout)
				return 0;
			if (!view(n, t, BIT_W))
				t->pc++;
			else
				t->sub = 1;
			return 1;
		case 1:
			if (timeout)
				return 0;
			flush_all(n, t);
			t->queued = 1;
			t->woken = 0;
			t->sub = 2;
			return 1;
		case 2:
			if (timeout)
				return 0;
			if (!view(n, t, BIT_W)) {
				t->queued = 0;
				t->woken = 0;
				t->sub = 0;
				t->pc++;
			} else {
				t->sub = 3;
			}
			return 1;
		default:
			if (timeout) {
				if (!m->timeouts || t->woken)
					return 0;
				t->queued = 0;
				t->sub = 0;
				t->pc++;
				return 1;
			}
			if (!t->woken)
				return 0;
			t->woken = 0;
			t->sub = 1;
			return 1;
		}
	}
	return 0;
}

static void trace(const struct scenario *sc, int at)
{
	int path[4096], n = 0;

	for (int i = at; i > 0 && n < 4096; i = nodes[i].parent)
		path[n++] = i;
	fprintf(errf, "  trace (%d steps):\n", n);
	while (n--) {
		const struct node *d = &nodes[path[n]];

		if (d->who < 0)
			fprintf(errf, "    thread %d: a store reaches memory (mem=%d)\n", -(d->who + 2), d->s.mem);
		else
			fprintf(errf, "    thread %d (%s): %s -> mem W=%d H=%d\n", d->who,
				sc->holder[d->who] ? "holder" : "walker", op_name[d->op],
				!!(d->s.mem & BIT_W), !!(d->s.mem & BIT_H));
	}
}

static int explore(const struct scenario *sc, const struct mode *m, int quiet)
{
	struct state s0;
	int *stack, sp = 0, fresh;
	size_t terminals = 0;
	int ret = 0;
	static FILE *null;

	if (quiet && !null)
		null = fopen("/dev/null", "w");
	errf = quiet && null ? null : stderr;
	nnodes = 0;
	if (hash)
		memset(hash, 0xff, hcap * sizeof(*hash));
	memset(&s0, 0, sizeof(s0));
	s0.queue = sc->queue;
	failure = NULL;
	intern(&s0, -1, 0, 0, &fresh);
	stack = malloc(sizeof(int) * (1 << 24));
	if (!stack)
		exit(3);
	stack[sp++] = 0;
	while (sp) {
		int cur = stack[--sp];
		int moved = 0;

		for (int k = 0; k < sc->nthr; k++) {
			for (int tmo = 0; tmo < 2; tmo++) {
				struct state n;
				struct state s = nodes[cur].s;
				int op = sc->prog[k]->in[s.t[k].pc].op;

				if (!step(sc, m, &s, k, tmo, &n))
					continue;
				moved = 1;
				int id = intern(&n, cur, k, op, &fresh);

				if (failure) {
					fprintf(errf, "FAIL %s (timeouts %d, wakes lost %d): %s\n", sc->name, m->timeouts,
						m->lose_wakes, failure);
					trace(sc, id);
					free(stack);
					return 1;
				}
				if (fresh) {
					if (sp == 1 << 24)
						exit(3);
					stack[sp++] = id;
				}
			}
			if (nodes[cur].s.t[k].bn) {
				struct state n = nodes[cur].s;

				flush_one(&n, &n.t[k]);
				moved = 1;
				int id = intern(&n, cur, -(k + 2), 0, &fresh);

				if (fresh)
					stack[sp++] = id;
			}
		}
		if (!moved) {
			const struct state *s = &nodes[cur].s;

			terminals++;
			for (int k = 0; k < sc->nthr; k++)
				if (sc->holder[k] && sc->prog[k]->in[s->t[k].pc].op != OP_DONE) {
					fprintf(errf, "FAIL %s (timeouts %d, wakes lost %d): holder %d never gets its hold: "
						"it %s with the walker bit %s\n", sc->name, m->timeouts, m->lose_wakes, k,
						sc->prog[k]->in[s->t[k].pc].op == OP_SLEEP ? "sleeps on" : "is asleep, not woken,",
						s->mem & BIT_W ? "set" : "clear");
					trace(sc, cur);
					ret = 1;
					goto out;
				}
		}
	}
	if (!quiet)
		printf("ok %s (timeouts %d, wakes lost %d): %zu states, %zu ends\n", sc->name, m->timeouts,
		       m->lose_wakes, nnodes, terminals);
out:
	free(stack);
	return ret;
}

static void read_steps(FILE *f)
{
	char line[1024];

	while (fgets(line, sizeof(line), f)) {
		char *c = strchr(line, ':'), *tok;
		struct fn *fn;

		if (!c || nfns == 8)
			continue;
		*c = 0;
		fn = &fns[nfns++];
		if (strlen(line) >= sizeof(fn->name)) {
			fprintf(stderr, "model: function name too long\n");
			exit(2);
		}
		memcpy(fn->name, line, strlen(line) + 1);
		for (tok = strtok(c + 1, " \t\n"); tok; tok = strtok(NULL, " \t\n")) {
			if (fn->n == MAX_TOK) {
				fprintf(stderr, "model: %s: too many steps\n", fn->name);
				exit(2);
			}
			if (strlen(tok) >= sizeof(fn->tok[0])) {
				fprintf(stderr, "model: %s: step %s too long\n", fn->name, tok);
				exit(2);
			}
			memcpy(fn->tok[fn->n++], tok, strlen(tok) + 1);
		}
	}
}

int main(int argc, char **argv)
{
	static struct prog holder, tasklet, poll;
	FILE *f = argc > 1 ? fopen(argv[1], "r") : stdin;
	int fail = 0;

	if (!f) {
		perror(argv[1]);
		return 2;
	}
	read_steps(f);
	compile_holder(&holder);
	compile_walker(&tasklet, "usb_recv_tasklet");
	compile_walker(&poll, "usb_recv_poll");
	if (compile_err)
		return 1;

	const struct scenario sc[] = {
		{ "holder + tasklet", 2, { &holder, &tasklet }, { 1, 0 }, 2 },
		{ "holder + poll", 2, { &holder, &poll }, { 1, 0 }, 2 },
		{ "holder + tasklet, queue empty (RX stopped)", 2, { &holder, &tasklet }, { 1, 0 }, 0 },
		{ "two holders + tasklet", 3, { &holder, &holder, &tasklet }, { 1, 1, 0 }, 2 },
		{ "two holders + poll", 3, { &holder, &holder, &poll }, { 1, 1, 0 }, 2 },
		{ "holder + tasklet + poll", 3, { &holder, &tasklet, &poll }, { 1, 0, 0 }, 2 },
		{ "two holders", 2, { &holder, &holder }, { 1, 1 }, 0 },
	};
	const struct mode modes[] = { { 0, 0 }, { 1, 0 }, { 1, 1 } };

	for (size_t i = 0; i < sizeof(sc) / sizeof(sc[0]); i++)
		for (size_t j = 0; j < sizeof(modes) / sizeof(modes[0]); j++)
			fail |= explore(&sc[i], &modes[j], 0);

	/* the check itself: wakes lost and no timeout must leave a holder asleep */
	{
		const struct mode lost = { 0, 1 };

		if (!explore(&sc[0], &lost, 1)) {
			fprintf(stderr, "FAIL self-check: lost wakes without a timeout went unnoticed\n");
			fail = 1;
		} else {
			printf("ok self-check: lost wakes without a timeout are found\n");
		}
	}
	free(nodes);
	free(hash);
	return fail;
}
