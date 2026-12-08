/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_PMKSA_H__
#define __RTW_PMKSA_H__

/*
 * The PMKSA cache of an interface: the PMKIDs user space hands over, one per
 * BSSID, for the association request to name (struct security_priv:
 * PMKIDList[] and PMKIDIndex, the entry the next new BSSID takes). Both
 * configuration interfaces, cfg80211 and wireless extensions, store through
 * rtw_pmksa_store().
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
} RT_PMKID_LIST, *PRT_PMKID_LIST;

/*
 * The entry an index names. PMKIDIndex is kept below NUM_PMKID_CACHE by
 * every store; an index is still reduced where it is used, so that no value
 * of it names an entry outside the cache.
 */
static inline u8 rtw_pmksa_entry(unsigned int index)
{
	return index % NUM_PMKID_CACHE;
}

/*
 * Keep the PMKID of a BSSID: in the entry that has the BSSID already, else in
 * the entry *next names. *next then names the entry after the one written,
 * the first one after the last.
 */
static inline void rtw_pmksa_store(RT_PMKID_LIST *list, u8 *next, const u8 *bssid, const u8 *pmkid)
{
	u8 i;

	for (i = 0; i < NUM_PMKID_CACHE; i++)
		if (!memcmp(list[i].Bssid, bssid, sizeof(list[i].Bssid)))
			break;
	if (i == NUM_PMKID_CACHE) {
		i = rtw_pmksa_entry(*next);
		memcpy(list[i].Bssid, bssid, sizeof(list[i].Bssid));
	}
	memcpy(list[i].PMKID, pmkid, sizeof(list[i].PMKID));
	list[i].bUsed = 1;
	*next = rtw_pmksa_entry(i + 1);
}

#endif /* __RTW_PMKSA_H__ */
