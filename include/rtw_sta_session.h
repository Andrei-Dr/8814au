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
 * station associates again without leaving its entry. Whoever acts on a station later records the number while it knows
 * the station is the one it means, and acts only if rtw_sta_session_same()
 * says it still is.
 *
 * Writers hold sta_hash_lock: the lock under which a station leaves the hash
 * and an entry is handed out. A reader under that lock compares exactly; a
 * reader outside it sees a number that can move on right after the look, and
 * needs its own reason why that is harmless (a cancel that follows, a lock
 * the session's end also takes).
 *
 * 32 bits and two steps per association: an entry would have to see 2^31
 * associations between a record and its comparison to be taken for the same.
 */

/* the entry is handed out; or its station associates again (one step ends the old session, one begins the new) */
static inline u32 rtw_sta_session_begin(u32 s)
{
	return (s & 1) ? s + 2 : s + 1;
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

#endif /* __RTW_STA_SESSION_H__ */
