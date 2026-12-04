/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Station link liveness: the decisions, without the driver around them, so
 * that tools/sta-liveness-test can run them on the build host.
 *
 * An AP holds the frames of a station it believes asleep and says so in the
 * TIM element of its beacons. Some APs mark a station asleep on their own,
 * after a run of frames it did not acknowledge, and then wait for it to
 * transmit. A station that is only receiving has nothing to transmit, so the
 * flow stops until something else makes it send a frame.
 *
 * Needs u8, u16, u32 and bool from the includer.
 */
#ifndef __RTW_STA_LIVENESS_H_
#define __RTW_STA_LIVENESS_H_

#define RTW_TIM_AID_MAX 2007

/*
 * rtw_tim_aid_is_set - does a TIM element hold frames for this AID?
 * @tim: body of the element (DTIM count, DTIM period, bitmap control,
 *       partial virtual bitmap)
 * @len: length of the body
 * @aid: association ID, 1..2007 (0 is the group traffic bit, not a station)
 */
static inline bool rtw_tim_aid_is_set(const u8 *tim, u32 len, u16 aid)
{
	u32 octet, first;

	if (!tim || len < 4 || !aid || aid > RTW_TIM_AID_MAX)
		return false;

	/* the bitmap that is present starts at this octet of the full one */
	first = tim[2] & 0xfe;
	octet = aid / 8;
	if (octet < first || octet - first >= len - 3)
		return false;

	return tim[3 + octet - first] & (1 << (aid % 8));
}

/*
 * The shortest time between two answers, however many beacons arrive. Half
 * the usual beacon interval (102.4 ms): a beacon handled late, or a coarse
 * clock (10 ms jiffies), never costs the answer to the next beacon. It is
 * counted on the caller's clock, in whole ticks: with jiffies two answers can
 * be up to one tick closer (just over 40 ms at HZ=100).
 */
#define RTW_TIM_ANSWER_GAP_MS 50

struct rtw_tim_watch {
	u8 run;			/* consecutive beacons that held frames while awake */
	bool answered;		/* @last is valid */
	unsigned long last;	/* when the last answer was due, on the caller's clock */
};

/*
 * rtw_tim_watch_beacon - one beacon of the AP this station is associated to
 * @held: the TIM of the beacon has the station's AID set
 * @awake: the station is on the channel and did not announce power save
 * @now: the time of the beacon, on any clock that counts up and wraps
 * @gap: RTW_TIM_ANSWER_GAP_MS on the clock of @now
 *
 * Returns true when the station should tell the AP that it is awake (a null
 * frame with the PM bit clear): at each of the first 16 beacons of a run,
 * then at every 16th. A null frame that arrived clears the bit before the
 * next beacon, so a second beacon in a row means the last one did not help.
 * An AP that is in step with the station never sets the bit while the
 * station is awake, so this costs nothing on such a link.
 *
 * Beacons set the pace, and anyone can send one: there is no beacon
 * protection, and a TIM that alternates between set and clear starts a new
 * run at every set. So whatever the beacons say, two answers are at least
 * @gap apart.
 */
static inline bool rtw_tim_watch_beacon(struct rtw_tim_watch *w, bool held, bool awake,
					unsigned long now, unsigned long gap)
{
	if (!held || !awake) {
		w->run = 0;
		return false;
	}

	if (++w->run == 32)
		w->run = 16;

	if (w->run > 16)
		return false;

	/* unsigned: a wrapped clock reads as a long gap, never as a short one */
	if (w->answered && now - w->last < gap)
		return false;

	w->answered = true;
	w->last = now;
	return true;
}

/*
 * The keep-alive of the link watchdog. One period is one run of the watchdog
 * (2 s).
 */
enum rtw_ka_action {
	RTW_KA_NONE,
	RTW_KA_PERIODIC,	/* nothing transmitted for limit + 1 periods */
	RTW_KA_FLOW_STOPPED,	/* a flow toward us went silent in both directions */
};

/* unicast data frames received in one period that make it a flow */
#define RTW_KA_FLOW_MIN 10
/* null frames owed to a flow that stopped, one per silent period */
#define RTW_KA_FLOW_TRIES 3

struct rtw_ka_state {
	u8 quiet;	/* periods without a transmitted data frame */
	u8 flow;	/* periods for which the last flow is still remembered */
	u8 owed;	/* null frames still owed to a flow that stopped */
};

/*
 * rtw_ka_period - one watchdog period of a station linked to its AP
 * @tx: data frames handed to the hardware in the period (not null frames)
 * @rx_uc: unicast data frames received from the AP in the period
 * @limit: periods without a transmitted data frame before the idle keep-alive
 * @awake: the station had not announced power save to the AP
 *
 * An idle link gets one null frame every limit + 1 periods. A link that was
 * receiving a flow and then neither receives nor transmits anything gets one
 * at once, and in the next periods while the silence lasts: the AP may be
 * waiting for the station to transmit, and the null frame is not known to
 * have arrived. A flow that ended on its own costs the same null frames.
 * Silence while the station is not awake is not a stopped flow; the flow is
 * remembered until it is awake again. The caller skips the periods in which a
 * scan has the radio.
 */
static inline enum rtw_ka_action rtw_ka_period(struct rtw_ka_state *k, u32 tx, u32 rx_uc, u8 limit,
					       bool awake)
{
	bool was_flow = k->flow;

	if (rx_uc >= RTW_KA_FLOW_MIN)
		k->flow = 2;
	else if (k->flow && awake)
		k->flow--;

	if (tx) {
		k->quiet = 0;
		k->owed = 0;
		return RTW_KA_NONE;
	}

	if (rx_uc || !awake) {
		k->owed = 0;
	} else if (was_flow) {
		k->owed = RTW_KA_FLOW_TRIES;
		k->flow = 0;
	}

	if (k->owed) {
		k->owed--;
		k->quiet = 0;
		return RTW_KA_FLOW_STOPPED;
	}

	if (k->quiet++ >= limit) {
		k->quiet = 0;
		return RTW_KA_PERIODIC;
	}

	return RTW_KA_NONE;
}

/*
 * rtw_ka_not_sent - the keep-alive rtw_ka_period() asked for was not attempted
 *
 * It is due again in the next period in which nothing is transmitted.
 */
static inline void rtw_ka_not_sent(struct rtw_ka_state *k, enum rtw_ka_action action)
{
	if (action == RTW_KA_PERIODIC)
		k->quiet = 0xff;
	else if (action == RTW_KA_FLOW_STOPPED)
		k->owed++;
}

/*
 * Leaving the operating channel and coming back (scan, remain-on-channel, an
 * RF calibration while linked): who ends an absence.
 *
 * An absence belongs to whoever asked for it last. An RF calibration (@rfk)
 * ends only an absence it began itself and that nobody took over: an
 * off-channel operation that starts in the middle of a calibration finds the
 * device away already and ends the absence when it is done, not when the
 * calibration is.
 *
 * @away: the device is away now
 * @by_rfk: kept by the caller across calls, under the lock that serializes them
 */

/* returns true if this call has to leave the channel */
static inline bool rtw_offch_leave(bool away, bool rfk, bool *by_rfk)
{
	bool leave = !away;

	*by_rfk = rfk && leave;
	return leave;
}

/* returns true if this call has to come back to the channel */
static inline bool rtw_offch_back(bool away, bool rfk, bool *by_rfk)
{
	bool back = away && (!rfk || *by_rfk);

	*by_rfk = false;
	return back;
}

#endif /* __RTW_STA_LIVENESS_H_ */
