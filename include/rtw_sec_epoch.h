/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_SEC_EPOCH_H__
#define __RTW_SEC_EPOCH_H__

/*
 * Whose settings an interface's security state holds.
 *
 * A link that ends has its security state reset, but not on the spot: the
 * reset is a command of its own, queued to the command thread behind what
 * that thread still has to do for the old link. A connect does not wait for
 * that command. It writes the next association's settings (WPA
 * version, AKM, ciphers, the RSN element) into the same state, and a reset
 * that runs after those writes clears them: the join goes out as an open
 * association and a protected AP refuses it.
 *
 * So the state carries a number that moves whenever its settings change
 * hands, and a queued reset carries the number it was queued under. When its
 * turn comes it clears the state only if the number has not moved.
 *
 * The number moves in two places:
 *
 * - A connect begins to write (rtw_sec_connect_begin()). The state is
 *   nobody's at that point, so a reset that is still owed runs right there,
 *   before the first write, instead of after it.
 * - A join is asked for or issued on the settings in place
 *   (rtw_sec_join_asked(), rtw_sec_join_issued()). A disconnect that is part
 *   of such a join (the station was still linked) has queued its reset after
 *   the settings were written; that reset is void, and the join goes out on
 *   the state a roam joins on: settings kept, and the join itself starts
 *   over what it starts over for a roam (rtw_joinbss_update_stainfo(): the
 *   group key, TKIP key and group handshake flags of an 802.1X association;
 *   not the management group key's).
 *
 * All under the interface's security_key_mutex.
 */
struct rtw_sec_epoch {
	u32 gen;	/* moves when the settings change hands */
	u32 join_gen;	/* gen when the last join was issued */
	u8 reset_owed;	/* a reset was queued under gen and has not run */
};

/* a disconnect queues the reset: returns the number its command carries */
static inline u32 rtw_sec_reset_queued(struct rtw_sec_epoch *e)
{
	e->reset_owed = 1;
	return e->gen;
}

/* the queued reset's turn has come: whether it clears the state */
static inline int rtw_sec_reset_due(struct rtw_sec_epoch *e, u32 stamp)
{
	if (stamp != e->gen)
		return 0;
	e->reset_owed = 0;
	return 1;
}

/* a connect is about to write the next association's settings: whether the state is cleared first */
static inline int rtw_sec_connect_begin(struct rtw_sec_epoch *e)
{
	int owed = e->reset_owed;

	e->reset_owed = 0;
	e->gen++;
	return owed;
}

/* a join is asked for on the settings in place: a reset queued before is void */
static inline void rtw_sec_join_asked(struct rtw_sec_epoch *e)
{
	e->reset_owed = 0;
	e->gen++;
}

/* the join command is issued: as rtw_sec_join_asked(), and the join is remembered */
static inline void rtw_sec_join_issued(struct rtw_sec_epoch *e)
{
	rtw_sec_join_asked(e);
	e->join_gen = e->gen;
}

/*
 * The join that was issued could not start: whether the state is still that
 * join's to clear (no connect has begun and no join was asked for since).
 */
static inline int rtw_sec_join_failed_due(struct rtw_sec_epoch *e)
{
	if (e->join_gen != e->gen)
		return 0;
	e->reset_owed = 0;
	return 1;
}

#endif /* __RTW_SEC_EPOCH_H__ */
