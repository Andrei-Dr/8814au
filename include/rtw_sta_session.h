/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_STA_SESSION_H__
#define __RTW_STA_SESSION_H__

/*
 * The session number of a station pool entry.
 *
 * A struct sta_info is one of NUM_STA entries of a pool. A station that
 * leaves gives its entry back, and the next allocation zeroes the entry and
 * hands it to whoever comes next: often the same peer, associating again. A
 * timer, the command thread or a caller that sleeps can hold the pointer
 * across that. "Same address, same pointer" does not tell such a holder that
 * the station is still the one it meant.
 *
 * So every entry carries a number that the zeroing leaves alone
 * (rtw_stainfo_zero()). It is odd while the entry is a station's and even
 * while the entry is free, and for the moment a join that keeps the entry
 * zeroes the station's pairwise key (rtw_sta_pairwise_key_forget(): the
 * entry stays hashed, its session is over until the key is gone). It moves
 * on when the entry is handed out, when it is given back, and when a
 * station associates again without leaving its entry. Whoever acts on a
 * station later records the number while it knows the station is the one it
 * means, and acts only if rtw_sta_session_same() says it still is.
 *
 * A live number is the POOL's, not the entry's: every session that begins
 * takes the next number of the pool's counter (rtw_sta_session_issue() on
 * struct sta_priv's session_last), so no two associations of a pool, in the
 * same entry or in two, hold the same live number. A holder often compares
 * with whatever entry the ADDRESS leads to now (set_stakey_hdl(),
 * rtw_tx_key_in_hw()), and a station that leaves and comes back lands in
 * another entry (the free list hands out its head and takes entries back at
 * its tail): with a counter per entry, the next entry has taken as many
 * steps as the last and holds the same number, and the holder would act on
 * an association it never recorded. Numbers are compared within one pool
 * only: a command or a timer carries its adapter, whose pool it looks in.
 *
 * Writers hold sta_hash_lock: the lock under which a station leaves the hash
 * and an entry is handed out, and under which the pool's counter moves. A
 * reader under that lock compares exactly; a reader outside it sees a number
 * that can move on right after the look, and needs its own reason why that
 * is harmless (a cancel that follows, a lock the session's end also takes).
 *
 * 32 bits and two steps per association: a pool would have to begin 2^31
 * sessions between a record and its comparison to take one for another.
 */

/* the entry is handed out; or its station associates again (one step ends the old session, one begins the new) */
static inline u32 rtw_sta_session_begin(u32 s)
{
	return (s & 1) ? s + 2 : s + 1;
}

/*
 * A session begins: the pool's next number. last is the pool's counter, the
 * number it handed out last (0 before the first); the entry takes the
 * result. Every session that begins takes one: a hand-out, an association
 * again in place, the begin after a forgotten key.
 */
static inline u32 rtw_sta_session_issue(u32 *last)
{
	*last = rtw_sta_session_begin(*last);
	return *last;
}

/* the entry is given back; an entry that is already free stays as it is */
static inline u32 rtw_sta_session_end(u32 s)
{
	return (s & 1) ? s + 1 : s;
}

/* the entry is a station's */
static inline int rtw_sta_session_live(u32 s)
{
	return (int)(s & 1);
}

/* then was recorded from a station, and now is still that station's session */
static inline int rtw_sta_session_same(u32 now, u32 then)
{
	return now == then && rtw_sta_session_live(then);
}

/*
 * Whether a request that took a station's pairwise key away ("none"), for
 * the association whose session its lookup recorded, is done: its set-key
 * command was made (made), and takes the key out of the CAM; or that
 * association no longer stands (there), and its key is no longer the
 * request's to take: its CAM entry goes with the station's entry
 * (ap_free_sta(), the CAM flush of a station's disconnect), and an entry
 * that stays for a next association gets that association's key from its
 * own handshake, which a retry would take away. A command that was not made
 * for an association that stands left the key in the CAM: the caller asks
 * again.
 */
static inline int rtw_sta_key_removal_done(int made, int there)
{
	return made || !there;
}

#endif /* __RTW_STA_SESSION_H__ */
