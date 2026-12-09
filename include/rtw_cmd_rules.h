/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What a caller that waits for a queued command must hold, as rules the
 * module is built from and the host test in tools/cmd-wait-test compiles.
 *
 * A caller queues a command with a submit context on its stack and waits for
 * the command thread to end it (rtw_cmd_wait(), rtw_cmd.c). The wait has a
 * time limit, so a caller under RTNL never waits on a thread held up behind
 * another command. When the time runs out the command must not run later:
 * its parameters can name what the caller owned (the frame of a management
 * TX is nl80211's buffer, freed once the caller returns), and the state it
 * was meant for has moved on by then (the caller reported it as not made).
 * So a late command still in the queue is taken back, and it never runs; one
 * that the thread has in hand is waited for until the thread ends it, which
 * it does: no handler takes RTNL or the wiphy mutex, or waits for a caller.
 */
#ifndef __RTW_CMD_RULES_H__
#define __RTW_CMD_RULES_H__

/* how the wait for a queued command ended, read from its submit context under sctx_mutex */
enum rtw_cmd_wait_end {
	RTW_CMD_WAIT_DONE,	/* the thread ran it, and its handler succeeded */
	RTW_CMD_WAIT_REFUSED,	/* the thread ended it otherwise: its handler failed, or its filter refused it */
	RTW_CMD_WAIT_DROPPED,	/* the thread stopped before it ran the command, and dropped it */
	RTW_CMD_WAIT_LATE,	/* the time ran out with the command not ended */
};

/* what the caller does next */
enum rtw_cmd_next {
	RTW_CMD_MADE,		/* report the command as done */
	RTW_CMD_NOT_MADE,	/* report it as not done: it ran, and failed */
	RTW_CMD_NOT_RUN,	/* report it as not done: nobody runs it, now or later */
	RTW_CMD_WAIT_MORE,	/* the thread has the command in hand: it ends it, done, refused or dropped */
};

/*
 * @unqueued (asked for a late command only): the caller took the command
 * back out of the queue before the thread took it, so it never runs. A
 * dropped command never runs either.
 */
static inline enum rtw_cmd_next rtw_cmd_after_wait(enum rtw_cmd_wait_end end, bool unqueued)
{
	switch (end) {
	case RTW_CMD_WAIT_DONE:
		return RTW_CMD_MADE;
	case RTW_CMD_WAIT_DROPPED:
		return RTW_CMD_NOT_RUN;
	case RTW_CMD_WAIT_LATE:
		return unqueued ? RTW_CMD_NOT_RUN : RTW_CMD_WAIT_MORE;
	case RTW_CMD_WAIT_REFUSED:
	default:
		return RTW_CMD_NOT_MADE;
	}
}

#endif /* __RTW_CMD_RULES_H__ */
