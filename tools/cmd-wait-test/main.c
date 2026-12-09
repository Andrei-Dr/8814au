// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the wait for a queued command (include/rtw_cmd_rules.h,
 * rtw_cmd_wait() in core/rtw_cmd.c).
 *
 * The rule itself over every case, and a model of one caller that queues a
 * command and waits for it, beside the command thread: the thread may take
 * another command first and finish it, or be wedged in it for good; it may
 * stop and drain its queue; its filter may refuse the command; the handler
 * may succeed or fail; the caller's time may run out any number of times (up
 * to a bound); the caller may be the command thread itself. Every
 * interleaving is explored. An end state is wrong when:
 *   - the command's handler runs after its caller returned (the parameters
 *     can name what the caller owned: a frame of nl80211's, freed by then);
 *   - the thread touches the caller's submit context after it returned;
 *   - the caller reports the command done when its handler did not run and
 *     succeed, reports it not run when it ran, or does not return;
 *   - the command is not let go exactly once (freed once; what a command
 *     that never ran holds let go once, by rtw_cmd_not_run());
 *   - a caller on the command thread waits out the time (the thread stalls).
 *   - a caller on the command thread loses its command: the thread would
 *     have run it (or its filter refused it), so it must run there.
 * The wait of the parent (one timed wait; a late command left in the queue
 * with its context cleared) and the wait without each piece of this one are
 * run too, and must end wrong.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtw_cmd_rules.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		printf("cmd-wait-test: FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
		failures++; \
	} \
} while (0)

/* ---- the rule ---- */
static void test_after_wait(void)
{
	CHECK(rtw_cmd_after_wait(RTW_CMD_WAIT_DONE, false) == RTW_CMD_MADE, "a done command is not reported done");
	CHECK(rtw_cmd_after_wait(RTW_CMD_WAIT_REFUSED, false) == RTW_CMD_NOT_MADE, "a refused command is not reported as failed");
	CHECK(rtw_cmd_after_wait(RTW_CMD_WAIT_DROPPED, false) == RTW_CMD_NOT_RUN, "a dropped command is not reported as run by nobody");
	CHECK(rtw_cmd_after_wait(RTW_CMD_WAIT_LATE, true) == RTW_CMD_NOT_RUN, "a command taken back is not reported as run by nobody");
	CHECK(rtw_cmd_after_wait(RTW_CMD_WAIT_LATE, false) == RTW_CMD_WAIT_MORE, "a command the thread holds is given up on");
	CHECK(RTW_CMD_MADE != RTW_CMD_NOT_MADE && RTW_CMD_NOT_MADE != RTW_CMD_NOT_RUN &&
	      RTW_CMD_NOT_RUN != RTW_CMD_WAIT_MORE && RTW_CMD_MADE != RTW_CMD_WAIT_MORE &&
	      RTW_CMD_MADE != RTW_CMD_NOT_RUN && RTW_CMD_NOT_MADE != RTW_CMD_WAIT_MORE, "the next steps are not four");
}

/* ---- the model ---- */
struct proto {
	bool old;		/* the parent: one timed wait; a late command stays queued, its context cleared */
	bool unqueue;		/* a late command still in the queue is taken back */
	bool dispose;		/* one taken back is let go like one the thread never ran */
	bool thread_guard;	/* on the command thread the wait is skipped */
	bool run_here;		/* there the command is taken back and run, as the thread runs one */
};

struct env {
	bool on_thread;		/* the caller is the command thread, in a handler */
	bool other;		/* another command is queued ahead */
	bool wedge;		/* the thread may stay in the other command for good */
	bool stop;		/* the thread may stop and drain */
};

enum { C_WAIT, C_CHECK, C_DONE };				/* caller */
enum { T_IDLE, T_OTHER, T_WEDGED, T_OURS, T_POST, T_DEAD };	/* thread */
enum { S_SUBMITTED, S_SUCCESS, S_ERROR, S_DROP };		/* submit context */
enum { R_NONE, R_MADE, R_NOT_MADE, R_NOT_RUN };		/* what the caller reported */
#define MAX_TIMEOUTS 3

/* chars only: a state compares and hashes as bytes */
struct mstate {
	unsigned char cpc, tpc, status, result, timeouts;
	bool q_other, q_ours;		/* in the queue, in order: other, ours */
	bool linked;			/* the command still points at the caller's context */
	bool ok;			/* the handler succeeded (when it ran) */
	bool ran, ran_late, refused;	/* the handler ran; after the caller returned; the filter refused it */
	bool touched_late;		/* the thread wrote the context after the caller returned */
	unsigned char frees, not_runs;
	bool stopped, stall;
	bool thr;			/* the caller is the command thread */
};

#define MSTATES (1u << 16)
static struct mstate *mseen;
static bool *mused;
static unsigned int mcount;

static bool mvisit(const struct mstate *s)
{
	const unsigned char *b = (const unsigned char *)s;
	unsigned int h = 2166136261u, i;

	for (i = 0; i < sizeof(*s); i++)
		h = (h ^ b[i]) * 16777619u;
	for (i = h & (MSTATES - 1); mused[i]; i = (i + 1) & (MSTATES - 1))
		if (!memcmp(&mseen[i], s, sizeof(*s)))
			return false;
	if (++mcount > MSTATES / 2) {
		printf("cmd-wait-test: the model has more states than it can hold\n");
		exit(EXIT_FAILURE);
	}
	mused[i] = true;
	memcpy(&mseen[i], s, sizeof(*s));
	return true;
}

static unsigned int ends, wrong;

static bool end_wrong(const struct mstate *s)
{
	bool returned = s->cpc == C_DONE;

	if (!returned || s->ran_late || s->touched_late || s->stall)
		return true;
	if (s->result == R_MADE && !(s->ran && s->ok))
		return true;
	if (s->result == R_NOT_RUN && s->ran)
		return true;
	if (s->result == R_NOT_MADE && s->ran && s->ok)
		return true;
	/* let go once: a command still queued at the end is never let go */
	if (s->q_ours || s->frees != 1)
		return true;
	if (s->not_runs != (s->ran ? 0 : 1))
		return true;
	/* on the thread nothing else would run it: it runs, or the filter refuses it */
	if (s->thr && !s->ran && !s->refused)
		return true;
	return false;
}

static void explore(const struct proto *p, const struct env *e, struct mstate s);

static void step(const struct proto *p, const struct env *e, struct mstate n)
{
	explore(p, e, n);
}

/* the thread's end of the command: under sctx_mutex, the context is ended if the command points at it */
static void post(struct mstate *n, int status)
{
	if (n->linked) {
		n->status = status;
		if (n->cpc == C_DONE)
			n->touched_late = true;
	}
}

static void explore(const struct proto *p, const struct env *e, struct mstate s)
{
	bool moved = false;
	struct mstate n;

	if (!mvisit(&s))
		return;

	/* ---- the thread ---- */
	if (!(e->on_thread && s.cpc != C_DONE)) {	/* on the thread, it runs nothing until its handler returns */
		switch (s.tpc) {
		case T_IDLE:
			if (s.q_other) {
				n = s; n.q_other = false; n.tpc = T_OTHER;
				step(p, e, n); moved = true;
			} else if (s.q_ours) {
				n = s; n.q_ours = false; n.tpc = T_OURS;
				step(p, e, n); moved = true;
			}
			if (e->stop && !s.stopped) {
				/* the stop: the drain drops what is queued, ending each context with DROP */
				n = s; n.stopped = true; n.tpc = T_DEAD;
				if (n.q_ours) {
					n.q_ours = false;
					n.not_runs++;
					post(&n, S_DROP);
					n.frees++;
				}
				n.q_other = false;
				step(p, e, n); moved = true;
			}
			break;
		case T_OTHER:
			n = s; n.tpc = T_IDLE;
			step(p, e, n); moved = true;
			if (e->wedge) {
				n = s; n.tpc = T_WEDGED;
				step(p, e, n); moved = true;
			}
			break;
		case T_OURS:
			/* the filter refuses it (not run), or the handler runs and succeeds or fails */
			n = s; n.refused = true; n.not_runs++; n.ok = false; n.tpc = T_POST;
			step(p, e, n); moved = true;
			for (int ok = 0; ok < 2; ok++) {
				n = s; n.ran = true; n.ok = ok; n.tpc = T_POST;
				if (s.cpc == C_DONE)
					n.ran_late = true;
				step(p, e, n); moved = true;
			}
			break;
		case T_POST:
			n = s;
			post(&n, n.ran && n.ok ? S_SUCCESS : S_ERROR);
			n.frees++;
			n.tpc = T_IDLE;
			step(p, e, n); moved = true;
			break;
		default:
			break;
		}
	}

	/* ---- the caller ---- */
	switch (s.cpc) {
	case C_WAIT:
		if (e->on_thread && p->thread_guard && !p->old && p->run_here) {
			/* taken back and run here: the filter refuses it, or the handler fails or succeeds; then let go once */
			for (int v = 0; v < 3; v++) {
				n = s; n.q_ours = false; n.linked = false;
				if (v == 0) {
					n.refused = true; n.not_runs++; n.ok = false;
				} else {
					n.ran = true; n.ok = v == 2;
				}
				n.frees++;
				n.result = n.ran && n.ok ? R_MADE : R_NOT_MADE;
				n.cpc = C_DONE;
				step(p, e, n);
			}
			moved = true;
			break;
		}
		if (e->on_thread && p->thread_guard && !p->old) {
			n = s; n.cpc = C_CHECK;
			step(p, e, n); moved = true;
			break;
		}
		if (s.status != S_SUBMITTED) {
			n = s; n.cpc = C_CHECK;			/* the completion */
			step(p, e, n); moved = true;
		} else if (s.timeouts < MAX_TIMEOUTS) {
			n = s; n.cpc = C_CHECK; n.timeouts++;	/* the time runs out */
			if (e->on_thread)
				n.stall = true;
			step(p, e, n); moved = true;
		}
		break;
	case C_CHECK:
		n = s;
		if (p->old) {
			/* the parent: clear the context of a late command, leave it queued, report what the context says */
			if (n.status == S_SUBMITTED)
				n.linked = false;
			n.result = n.status == S_SUCCESS ? R_MADE : R_NOT_MADE;
			n.cpc = C_DONE;
		} else {
			enum rtw_cmd_wait_end end;
			enum rtw_cmd_next next;
			bool unqueued;

			switch (n.status) {
			case S_SUBMITTED: end = RTW_CMD_WAIT_LATE; break;
			case S_SUCCESS: end = RTW_CMD_WAIT_DONE; break;
			case S_DROP: end = RTW_CMD_WAIT_DROPPED; break;
			default: end = RTW_CMD_WAIT_REFUSED; break;
			}
			unqueued = end == RTW_CMD_WAIT_LATE && p->unqueue && n.q_ours;
			if (unqueued)
				n.q_ours = false;
			next = rtw_cmd_after_wait(end, unqueued);
			if (next == RTW_CMD_WAIT_MORE) {
				n.cpc = C_WAIT;
			} else {
				if (unqueued) {
					if (p->dispose)
						n.not_runs++;
					n.frees++;
				}
				n.result = next == RTW_CMD_MADE ? R_MADE : next == RTW_CMD_NOT_MADE ? R_NOT_MADE : R_NOT_RUN;
				n.cpc = C_DONE;
			}
		}
		step(p, e, n); moved = true;
		break;
	default:
		break;
	}

	if (!moved) {
		ends++;
		if (end_wrong(&s))
			wrong++;
	}
}

/* every end state of every environment under @p; returns how many were wrong */
static unsigned int run(const struct proto *p, unsigned int *all)
{
	unsigned int bad = 0, total = 0;

	for (int m = 0; m < 16; m++) {
		struct env e = { m & 1, m & 2, m & 4, m & 8 };
		struct mstate s;

		if (e.on_thread && (e.wedge || e.stop))
			continue;	/* a thread in a handler neither stops nor is wedged elsewhere */
		memset(mused, 0, MSTATES * sizeof(*mused));
		mcount = 0;
		ends = wrong = 0;
		memset(&s, 0, sizeof(s));
		s.q_other = e.other;
		s.q_ours = true;
		s.linked = true;
		s.status = S_SUBMITTED;
		s.thr = e.on_thread;
		s.tpc = T_IDLE;
		s.cpc = C_WAIT;
		explore(p, &e, s);
		bad += wrong;
		total += ends;
	}
	*all = total;
	return bad;
}

static void test_model(void)
{
	struct proto full = { .old = false, .unqueue = true, .dispose = true, .thread_guard = true, .run_here = true };
	struct proto p;
	unsigned int n, total;

	n = run(&full, &total);
	printf("cmd-wait-test: the wait over every interleaving: %u of %u end states wrong\n", n, total);
	CHECK(n == 0 && total > 0, "the wait ends wrong in %u of %u end states", n, total);

	p = full; p.old = true;
	n = run(&p, &total);
	printf("cmd-wait-test: the parent's wait: %u of %u end states wrong\n", n, total);
	CHECK(n > 0, "the parent's wait ends right: the model does not reach the late command");

	p = full; p.unqueue = false;
	n = run(&p, &total);
	CHECK(n > 0, "a late command left in the queue ends right: the model does not reach a wedged thread");

	p = full; p.dispose = false;
	n = run(&p, &total);
	CHECK(n > 0, "a command taken back without being let go ends right");

	p = full; p.thread_guard = false;
	n = run(&p, &total);
	CHECK(n > 0, "a wait on the command thread ends right: the model does not reach the stall");

	p = full; p.run_here = false;
	n = run(&p, &total);
	printf("cmd-wait-test: a waited command dropped on the command thread: %u of %u end states wrong\n", n, total);
	CHECK(n > 0, "a command dropped on the command thread ends right: the model does not reach the lost command");
}

int main(void)
{
	mseen = calloc(MSTATES, sizeof(*mseen));
	mused = calloc(MSTATES, sizeof(*mused));
	if (!mseen || !mused)
		return EXIT_FAILURE;

	test_after_wait();
	test_model();

	free(mseen);
	free(mused);
	if (failures) {
		printf("cmd-wait-test: %d check(s) failed\n", failures);
		return EXIT_FAILURE;
	}
	printf("cmd-wait-test: a waited command runs once, before its caller returns, or never, and is let go once\n");
	return EXIT_SUCCESS;
}
