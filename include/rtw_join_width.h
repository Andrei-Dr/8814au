/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_JOIN_WIDTH_H__
#define __RTW_JOIN_WIDTH_H__

/*
 * How wide the radio is tuned while a station waits for the first beacon of
 * the AP it joins.
 *
 * A join used to tune the AP's full width (40 or 80 MHz) at once and then
 * wait, up to six seconds, for one beacon of the AP before it sends
 * anything. A beacon is a 20 MHz frame on the AP's primary channel. A
 * receiver that is tuned wider takes in two or four times the noise and
 * whatever the neighboring channels carry, and near the edge of an AP's
 * range that is the difference between hearing the beacon and not: a scan,
 * which tunes 20 MHz per channel, kept finding an AP whose join then waited
 * its whole time without one beacon.
 *
 * So the wait is done the way the scan listens: 20 MHz wide on the primary
 * channel. When the first beacon is in, the radio is tuned to the AP's
 * width, calibrated there, and the join goes on as before: the
 * authentication, the association and everything after them run at the full
 * width, and nothing about the link changes. A join that hears no beacon
 * fails as it did. The calibration (IQK) is done once, for the width the
 * link uses; the narrow wait is not calibrated, like a scan's channels.
 *
 * Only a station that joins an AP by itself does this. An ad hoc join does
 * not wait for a beacon, and neither does a fast-transition roam, which
 * authenticates at once: with no first beacon to widen at, it would stay
 * narrow and uncalibrated through the whole join. With another interface on the radio (an AP, a
 * second link) the channel and width are that interface's too and stay as
 * they are. An AP that is 20 MHz wide has nothing to widen to.
 *
 * The first beacon arrives where frames are received, and tuning sleeps: so
 * the widening is handed to the command thread, and the authentication
 * starts from there when it is done. Three states:
 *
 *   RTW_JOIN_WIDE      tuned as the link will be: the beacon starts the
 *                      authentication directly, as it always did.
 *   RTW_JOIN_NARROW    tuned 20 MHz, no beacon yet.
 *   RTW_JOIN_WIDENING  the beacon is in and the widening is queued. More
 *                      beacons change nothing. The queued step widens and
 *                      starts the authentication if the join still waits for
 *                      it (it may have been aborted or have timed out, or
 *                      another join may have begun: that one starts over
 *                      from its own state).
 *
 * No driver or kernel API on purpose: tools/join-width-test compiles this
 * same file in user space.
 */
enum {
	RTW_JOIN_WIDE,
	RTW_JOIN_NARROW,
	RTW_JOIN_WIDENING,
};

/* what the receiver of a beacon does for a join that waits for its first one */
enum {
	RTW_JOIN_BCN_AUTH,	/* start the authentication */
	RTW_JOIN_BCN_WIDEN,	/* queue the widening; it starts the authentication */
	RTW_JOIN_BCN_NONE,	/* nothing: the widening is queued already */
};

/* widths, numbered as the driver's enum channel_width numbers them */
#define RTW_JOIN_BW_20	0

/*
 * Whether a join waits for its first beacon 20 MHz wide. option: the module
 * option. ess_sta: a station joining an AP in a join that waits for the
 * AP's beacon (not an ad hoc network, not a fast-transition roam). alone:
 * no other interface holds the radio's channel. bw: the width the link will
 * have.
 */
static inline int rtw_join_starts_narrow(int option, int ess_sta, int alone, u8 bw)
{
	return option && ess_sta && alone && bw != RTW_JOIN_BW_20;
}

/* the first state of a join */
static inline u8 rtw_join_begin(int narrow)
{
	return narrow ? RTW_JOIN_NARROW : RTW_JOIN_WIDE;
}

/* a beacon of the AP is in while the join waits for one: what to do, and the state after it */
static inline int rtw_join_on_beacon(u8 *state)
{
	switch (*state) {
	case RTW_JOIN_NARROW:
		*state = RTW_JOIN_WIDENING;
		return RTW_JOIN_BCN_WIDEN;
	case RTW_JOIN_WIDENING:
		return RTW_JOIN_BCN_NONE;
	default:
		return RTW_JOIN_BCN_AUTH;
	}
}

/* the widening could not be queued: the join is back to waiting, and the next beacon asks again */
static inline void rtw_join_widen_not_queued(u8 *state)
{
	if (*state == RTW_JOIN_WIDENING)
		*state = RTW_JOIN_NARROW;
}

/*
 * The queued widening's turn has come: whether it tunes. Only for a join
 * that asked for it and still waits (waiting: the join is in the state of
 * waiting for its first beacon and was not aborted). A step queued by a
 * join that is over finds the next join's state: nothing to do while that
 * one has no beacon, and its own widening if it has.
 */
static inline int rtw_join_widen_due(u8 state, int waiting)
{
	return state == RTW_JOIN_WIDENING && waiting;
}

/*
 * The widening is done: the state after it, and whether the authentication
 * starts (still_waiting: looked at again after the tuning, which takes a
 * calibration's time; the join may have timed out or been aborted in it).
 */
static inline int rtw_join_widened(u8 *state, int still_waiting)
{
	*state = RTW_JOIN_WIDE;
	return still_waiting;
}

#endif /* __RTW_JOIN_WIDTH_H__ */
