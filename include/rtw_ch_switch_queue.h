/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Channel switch events on their way to cfg80211: the queue, without the
 * driver around it, so that tools/ch-switch-queue-test can run it on the
 * build host.
 *
 * cfg80211_ch_switch_notify() and cfg80211_ch_switch_started_notify() want a
 * lock held: the wdev mutex (3.14 to 6.6; started: 6.1 to 6.6), the wiphy
 * mutex from 6.7. The driver decides a channel switch on its command thread,
 * sometimes while a cfg80211 operation that holds that lock waits for the
 * thread, so the thread queues the event here and a work item hands it to
 * cfg80211 under the lock.
 *
 * The caller serializes every call on a queue. Needs u8 and bool from the
 * includer.
 */
#ifndef __RTW_CH_SWITCH_QUEUE_H_
#define __RTW_CH_SWITCH_QUEUE_H_

/*
 * A few events at most wait at a time (a join, the APs it moves); the work
 * item runs them before the next one. When the queue is full anyway (the work
 * cannot run while the wiphy is suspended), the oldest event goes: the newest
 * channel is the one that holds.
 */
#define RTW_CH_SW_EV_NUM 4

struct rtw_ch_sw_ev {
	u8 ch;
	u8 bw;
	u8 offset;
	u8 ht;
	bool started; /* the switch begins (started notify), else it is done */
};

struct rtw_ch_sw_queue {
	struct rtw_ch_sw_ev ev[RTW_CH_SW_EV_NUM];
	u8 head; /* the oldest event */
	u8 num;
	bool open; /* false: the netdev is not there, events are refused */
};

/* an empty queue that refuses events until rtw_ch_sw_queue_start() */
static inline void rtw_ch_sw_queue_init(struct rtw_ch_sw_queue *q)
{
	q->head = 0;
	q->num = 0;
	q->open = false;
}

/* take events; a queue already taking them keeps what it holds */
static inline void rtw_ch_sw_queue_start(struct rtw_ch_sw_queue *q)
{
	if (q->open)
		return;
	q->head = 0;
	q->num = 0;
	q->open = true;
}

/* drop every queued event and refuse the later ones */
static inline void rtw_ch_sw_queue_stop(struct rtw_ch_sw_queue *q)
{
	q->head = 0;
	q->num = 0;
	q->open = false;
}

/*
 * rtw_ch_sw_queue_put - queue an event
 * @dropped: set when the queue was full and its oldest event went
 *
 * Returns false, with nothing queued, when the queue is stopped.
 */
static inline bool rtw_ch_sw_queue_put(struct rtw_ch_sw_queue *q,
	const struct rtw_ch_sw_ev *ev, bool *dropped)
{
	*dropped = false;
	if (!q->open)
		return false;

	if (q->num == RTW_CH_SW_EV_NUM) {
		q->head = (q->head + 1) % RTW_CH_SW_EV_NUM;
		q->num--;
		*dropped = true;
	}
	q->ev[(q->head + q->num) % RTW_CH_SW_EV_NUM] = *ev;
	q->num++;
	return true;
}

/* rtw_ch_sw_queue_take - the oldest event into @ev; false when there is none */
static inline bool rtw_ch_sw_queue_take(struct rtw_ch_sw_queue *q,
	struct rtw_ch_sw_ev *ev)
{
	if (!q->num)
		return false;

	*ev = q->ev[q->head];
	q->head = (q->head + 1) % RTW_CH_SW_EV_NUM;
	q->num--;
	return true;
}

#endif /* __RTW_CH_SWITCH_QUEUE_H_ */
