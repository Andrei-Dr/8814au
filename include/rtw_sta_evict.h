/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_STA_EVICT_H__
#define __RTW_STA_EVICT_H__

/*
 * Which entry of an AP's full station table gives way to a station that
 * comes new.
 *
 * An Authentication frame from an address the table does not hold takes an
 * entry, before any key and whatever network the AP runs, and the entry
 * stays until the station associates or its time on the authentication list
 * runs out. A table that hands out its last entry that way refuses every
 * station that comes after. So when no entry is free, one that holds no key
 * and has not completed gives way:
 *
 * - first an entry on the authentication list (it authenticated, or began
 *   to, and is not associated);
 * - then an association of a BSS with key management whose pairwise key is
 *   not installed: its handshake has not ended.
 *
 * Within each, the entry whose time is longest ago: a station that is in the
 * middle of joining is younger than the entries that never went on. That
 * time is the one the entry was handed out at for the first turn, and the one
 * its association was last accepted at for the second.
 *
 * No entry gives way before the floor of its turn has elapsed since that
 * time, whatever else the table holds: a station that joins is left the time
 * its next step takes, and a station that comes new while every entry is
 * younger than that is refused, as a full table refused it before. The
 * floors are their caller's, in the unit of the clock.
 *
 * Never: an entry whose pairwise key is installed; an associated station of
 * a BSS without key management (it is complete as it is); the AP's own
 * entry and the entry of the group addresses.
 *
 * The functions here are the rule alone, over facts their caller reads
 * under its locks; tools/ap-auth-test runs them.
 */

enum rtw_sta_evict_tier {
	RTW_STA_EVICT_NEVER = 0,	/* stays, whatever comes */
	RTW_STA_EVICT_NOKEY,		/* associated in a BSS with key management, no pairwise key yet */
	RTW_STA_EVICT_AUTH,		/* on the authentication list: not associated */
};

struct rtw_sta_evict_facts {
	bool own;		/* the AP's own entry */
	bool group;		/* the entry of the group addresses */
	bool on_auth_list;	/* on the table's authentication list */
	bool on_asoc_list;	/* on the table's association list */
	bool bss_keyed;		/* the BSS has key management (rtw_ap_bss_keyed()) */
	bool key_installed;	/* the entry's pairwise key is installed */
};

/* whether an entry may give way, and in which turn: none does yet */
static inline enum rtw_sta_evict_tier rtw_sta_evict_tier(const struct rtw_sta_evict_facts *f)
{
	(void)f;
	return RTW_STA_EVICT_NEVER;
}

/* how long ago the time of an entry was: no entry keeps a time yet */
static inline unsigned long rtw_sta_evict_age(unsigned long now, unsigned long seen)
{
	(void)now;
	(void)seen;
	return 0;
}

/* whether an entry goes before the one chosen so far: none is chosen yet */
static inline bool rtw_sta_evict_before(enum rtw_sta_evict_tier tier, unsigned long age,
					unsigned long auth_floor, unsigned long nokey_floor,
					enum rtw_sta_evict_tier best, unsigned long best_age)
{
	(void)tier;
	(void)age;
	(void)auth_floor;
	(void)nokey_floor;
	(void)best;
	(void)best_age;
	return false;
}

#endif /* __RTW_STA_EVICT_H__ */
