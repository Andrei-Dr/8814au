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
 * floors are their caller's (rtw_ap_sta_evict()), in the unit of the clock.
 *
 * Never: an entry whose pairwise key is installed; an associated station of
 * a BSS without key management (it is complete as it is); the AP's own
 * entry and the entry of the group addresses.
 *
 * The functions here are the rule alone, over facts their caller reads
 * under its locks (rtw_ap_sta_evict(), core/rtw_ap.c); tools/ap-auth-test
 * runs them and the caller.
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

/* whether an entry may give way, and in which turn */
static inline enum rtw_sta_evict_tier rtw_sta_evict_tier(const struct rtw_sta_evict_facts *f)
{
	if (f->own || f->group)
		return RTW_STA_EVICT_NEVER;
	if (f->key_installed)
		return RTW_STA_EVICT_NEVER;
	/* an association counts before anything else the entry is: without key management it is complete */
	if (f->on_asoc_list)
		return f->bss_keyed ? RTW_STA_EVICT_NOKEY : RTW_STA_EVICT_NEVER;
	if (f->on_auth_list)
		return RTW_STA_EVICT_AUTH;
	return RTW_STA_EVICT_NEVER;
}

/*
 * How long ago the time of an entry was: now and seen are readings of one
 * clock that wraps, so the difference is taken, never the two compared.
 */
static inline unsigned long rtw_sta_evict_age(unsigned long now, unsigned long seen)
{
	return now - seen;
}

/*
 * Whether an entry goes before the one chosen so far (best is
 * RTW_STA_EVICT_NEVER while none is chosen). First the floor of the entry's
 * own turn, auth_floor for a station that only authenticated and nokey_floor
 * for an association without its key: an entry whose age is below it is not
 * chosen, whatever is chosen so far and whatever turn that one has. Then the
 * turn, then the greater age. Of two entries of one turn and one age the one
 * met first stays chosen.
 */
static inline bool rtw_sta_evict_before(enum rtw_sta_evict_tier tier, unsigned long age,
					unsigned long auth_floor, unsigned long nokey_floor,
					enum rtw_sta_evict_tier best, unsigned long best_age)
{
	if (tier == RTW_STA_EVICT_NEVER)
		return false;
	if (age < (tier == RTW_STA_EVICT_AUTH ? auth_floor : nokey_floor))
		return false;
	if (tier != best)
		return tier > best;
	return age > best_age;
}

#endif /* __RTW_STA_EVICT_H__ */
