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
 * Keep the PMKID of a BSSID: in the entry that has the BSSID already, else in
 * the entry *next names. *next then names the entry after the one written.
 */
static inline void rtw_pmksa_store(RT_PMKID_LIST *list, u8 *next, const u8 *bssid, const u8 *pmkid)
{
	u8 i;

	for (i = 0; i < NUM_PMKID_CACHE; i++)
		if (!memcmp(list[i].Bssid, bssid, sizeof(list[i].Bssid)))
			break;
	if (i < NUM_PMKID_CACHE) {
		memcpy(list[i].PMKID, pmkid, sizeof(list[i].PMKID));
		list[i].bUsed = 1;
		*next = i + 1;
		return;
	}

	memcpy(list[*next].Bssid, bssid, sizeof(list[*next].Bssid));
	memcpy(list[*next].PMKID, pmkid, sizeof(list[*next].PMKID));
	list[*next].bUsed = 1;
	(*next)++;
	if (*next == 16)
		*next = 0;
}

#endif /* __RTW_PMKSA_H__ */
