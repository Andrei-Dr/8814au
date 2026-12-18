/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_JOIN_ABORT_H__
#define __RTW_JOIN_ABORT_H__

/*
 * The abort of a station's join (mlme_ext_priv.join_abort).
 *
 * A disconnect, a connect that takes the place of an earlier one and an
 * IBSS leave end the join under way before they go on
 * (rtw_join_abort_timeout()): the abort is marked, the link timer is armed
 * to fire at once, and the timer ends the join and reports that (-4); the
 * caller waits for the report, up to a limit. The join runs on the command
 * thread and in the frame handlers, and each of its steps arms the same
 * timer for its own timeout. A step that looked for the abort before it was
 * marked and armed the timer after the abort did put its own timeout (up to
 * 300 ms for an association) in place of the abort's: the association
 * request went out and the join lived on. When that outlasted the wait, the
 * caller went on with the join alive (a connect returned without a join of
 * its own, and the old join's result was reported against it), and the mark
 * was cleared at the end of the wait, so the timer saw no abort when it
 * fired and went on retrying.
 *
 * So:
 * - each arm of the link timer looks at the mark after it arms, and arms
 *   the timer to fire at once when the mark is set (set_link_timer()):
 *   whichever of the two arms comes last, the timer fires at once;
 * - a step of the join looks at the mark after it moved the join's state
 *   and before it sends a frame, and sends none when it is set;
 * - the mark is kept until the next join is issued, not cleared when the
 *   wait ends: an abort ends the join issued before it, a join issued after
 *   it is the next request's;
 * - the timer ends a join only while it is under way, never a station or an
 *   IBSS that is linked: an abort that found no join leaves the mark set;
 * - the end is reported once. A step that was past its look at the mark
 *   when the timer ended the join puts the join's state back; the timer
 *   ends that too, without a second report.
 */
#define RTW_JOIN_ABORT_NONE	0	/* none since the last join was issued */
#define RTW_JOIN_ABORT_DUE	1	/* the join issued before it is to end */
#define RTW_JOIN_ABORT_DONE	2	/* that join was ended and reported */

/* A join is issued: an abort before it was an earlier join's. */
static inline void rtw_join_abort_issued(u8 *mark)
{
	*mark = RTW_JOIN_ABORT_NONE;
}

/*
 * An abort starts. A join whose end was reported already stays reported:
 * a second abort before the next join ends nothing new.
 */
static inline void rtw_join_abort_begin(u8 *mark)
{
	if (*mark == RTW_JOIN_ABORT_NONE)
		*mark = RTW_JOIN_ABORT_DUE;
}

/* The join goes no further: no step, no frame, no retry. */
static inline int rtw_join_aborted(u8 mark)
{
	return mark != RTW_JOIN_ABORT_NONE;
}

/*
 * The timer ends an aborted join that is under way: whether to report the
 * end, which is the case once per join.
 */
static inline int rtw_join_abort_report(u8 *mark)
{
	if (*mark != RTW_JOIN_ABORT_DUE)
		return 0;
	*mark = RTW_JOIN_ABORT_DONE;
	return 1;
}

/*
 * What the abort's wait waits for (_rtw_wait_join_done()): the join under
 * way to end (_FW_UNDER_LINKING), and its answer to go out. A join's
 * failure is answered on assoc_timer (rtw_join_timeout_handler() calls
 * rtw_indicate_disconnect()), which fails whatever connect request is in
 * place: the timeout a join arms when it starts, and the 1 ms a join that
 * ended without a link arms for its answer. A request put in place before
 * that timer ran would take the old join's failure, whether that join had a
 * request of its own (cfg80211), or none (a driver roam, a request of
 * wireless extensions). So the wait waits for the timer itself, not for the
 * connect request to go: a request whose join was called off before it was
 * issued owes no answer, and one with no join of its own is nothing to wait
 * for.
 *
 * mlme_priv.join_answer_owed, under pmlmepriv->lock: set with every arm of
 * assoc_timer (rtw_join_timer_set()); cleared when the timer runs, whether
 * it answers or finds the driver stopped, or is canceled with no arm made
 * since (rtw_join_timer_cancel()) or for good (rtw_join_timer_stop()).
 */
static inline void rtw_join_answer_armed(u8 *owed)
{
	*owed = 1;
}

static inline void rtw_join_answer_given(u8 *owed)
{
	*owed = 0;
}

/* Whether the wait is over: no join under way, no answer still to come. */
static inline int rtw_join_wait_over(int linking, u8 owed)
{
	return !linking && !owed;
}

#endif /* __RTW_JOIN_ABORT_H__ */
