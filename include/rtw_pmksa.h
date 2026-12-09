/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_PMKSA_H__
#define __RTW_PMKSA_H__

/*
 * The PMKSA cache of an interface: the PMKIDs user space hands over, one per
 * BSSID, for the association request to name (struct security_priv:
 * PMKIDList[], and pmksa_clock, the stamp of the last store). Both
 * configuration interfaces, cfg80211 and wireless extensions, keep, remove
 * and flush entries through the functions here and nowhere else.
 */
#define NUM_PRE_AUTH_KEY 16
#define NUM_PMKID_CACHE NUM_PRE_AUTH_KEY

typedef struct _RT_PMKID_LIST {
	u8						bUsed;
	u8						Bssid[6];
	u8						PMKID[16];
	u8						SsidBuf[33];
	u8						*ssid_octet;
	u16						ssid_length;
	u32						stamp;	/* the clock of the last store into the entry */
} RT_PMKID_LIST, *PRT_PMKID_LIST;

/* The entry in use for bssid, or -1. An entry not in use names no BSSID. */
static inline int rtw_pmksa_find(const RT_PMKID_LIST *list, const u8 *bssid)
{
	int i;

	for (i = 0; i < NUM_PMKID_CACHE; i++)
		if (list[i].bUsed && !memcmp(list[i].Bssid, bssid, sizeof(list[i].Bssid)))
			return i;
	return -1;
}

/*
 * The entry a new BSSID takes: the first one not in use, never used or
 * removed. Only a full cache gives an entry up, the one stored longest ago:
 * its stamp is the farthest behind the clock, which the unsigned difference
 * measures across a wrap of the clock as well.
 */
static inline int rtw_pmksa_slot(const RT_PMKID_LIST *list, u32 clock)
{
	int i, oldest = 0;

	for (i = 0; i < NUM_PMKID_CACHE; i++) {
		if (!list[i].bUsed)
			return i;
		if (clock - list[i].stamp > clock - list[oldest].stamp)
			oldest = i;
	}
	return oldest;
}

/*
 * Keep the PMKID of a BSSID: in the entry that has the BSSID already, else
 * in the entry rtw_pmksa_slot() names. The entry is stamped with the clock
 * moved on by one, so a PMKSA stored again counts as the newest.
 */
static inline void rtw_pmksa_store(RT_PMKID_LIST *list, u32 *clock, const u8 *bssid, const u8 *pmkid)
{
	int i = rtw_pmksa_find(list, bssid);

	if (i < 0) {
		i = rtw_pmksa_slot(list, *clock);
		memcpy(list[i].Bssid, bssid, sizeof(list[i].Bssid));
	}
	memcpy(list[i].PMKID, pmkid, sizeof(list[i].PMKID));
	list[i].bUsed = 1;
	list[i].stamp = ++*clock;
}

/* Remove the PMKSA of a BSSID: the entry is zeroed and free. Its index, or -1 for none. */
static inline int rtw_pmksa_remove(RT_PMKID_LIST *list, const u8 *bssid)
{
	int i = rtw_pmksa_find(list, bssid);

	if (i >= 0)
		memset(&list[i], 0, sizeof(list[i]));
	return i;
}

/* Remove every PMKSA. */
static inline void rtw_pmksa_flush(RT_PMKID_LIST *list, u32 *clock)
{
	memset(list, 0, sizeof(*list) * NUM_PMKID_CACHE);
	*clock = 0;
}

#endif /* __RTW_PMKSA_H__ */
