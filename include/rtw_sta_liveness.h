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

#endif /* __RTW_STA_LIVENESS_H_ */
