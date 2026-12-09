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
 * way to end (_FW_UNDER_LINKING), and with cfg80211 the connect request to
 * be answered. A join that ended is answered a moment later, on the join's
 * timer (rtw_join_timeout_handler()): a request put in place before that
 * would take the old join's failure, so the wait waits for the answer.
 *
 * A request whose join was called off before it was issued (its scan still
 * running, to_join set: rtw_join_call_off()) gets no answer from the MLME at
 * all: the scan's end finds nothing to join and says nothing. Its caller
 * answers it after the wait (a disconnect reports the failure, a connect
 * that takes its place drops it). Waiting for that answer ran the wait out
 * to its limit, every time.
 *
 * So (mlme_priv.join_called_off, under pmlmepriv->lock):
 * - the call-off marks the request when it takes back a join not issued yet,
 *   and leaves the mark as it is otherwise: a join already issued is
 *   answered on its own;
 * - the wait does not wait for the answer of a marked request;
 * - the mark goes when the MLME takes on a request (rtw_set_802_11_bssid(),
 *   rtw_set_802_11_ssid(), rtw_set_802_11_connect()): its join is that
 *   request's, and a connect puts its request in place only after that.
 */
static inline void rtw_join_called_off(u8 *called_off, int to_join)
{
	if (to_join)
		*called_off = 1;
}

static inline void rtw_join_taken_on(u8 *called_off)
{
	*called_off = 0;
}

/* Whether the wait is over: no join under way, no answer still to come. */
static inline int rtw_join_wait_over(int linking, int requested, u8 called_off)
{
	return !linking && (!requested || called_off);
}

#endif /* __RTW_JOIN_ABORT_H__ */
