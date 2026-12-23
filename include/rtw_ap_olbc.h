/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_AP_OLBC_H__
#define __RTW_AP_OLBC_H__

/*
 * How long a legacy BSS seen in a scan keeps an AP's BSS from 40 MHz.
 *
 * When an AP starts or its beacon changes, rtw_ap_check_scan() walks the
 * scan results: a BSS on a channel of the plan, in the band, with an SSID
 * and without an HT capabilities element is a legacy (b/g) BSS, and it
 * sets olbc and olbc_ht, which narrow the BSS on 2.4 GHz to 20 MHz
 * (update_bcn_htinfo_ie()) and put the legacy protection into the HT
 * operation mode (rtw_ht_operation_update()). Nothing cleared them before
 * the AP restarted: one beacon, from a real neighbor that has since gone
 * or from any device in range, kept the legacy protection and the
 * driver's way back to 40 MHz shut for as long as the AP ran.
 *
 * So the check keeps the time of the newest sighting, an entry's own
 * last_scanned: a rescan that still sees a legacy BSS refreshes it, one
 * that no longer sees it does not. Both flags are whether that sighting
 * is younger than the hold, asked at each check; the first check after
 * the hold ran out lets them go. A check runs when user space hands in
 * beacon data (the AP starts or its beacon changes): with no timer and no
 * scan of its own, a BSS whose beacon does not change after the hold
 * keeps the flags until it does.
 *
 * The hold is the delay IEEE Std 802.11 gives a 20/40 BSS before it
 * returns to 40 MHz after the last reason to stay at 20 MHz: the BSS width
 * trigger scan interval times the BSS width channel transition delay
 * factor, two named constants here.
 * - The factor is 5, the default hostapd fills in for it (hostapd 2.10,
 *   src/ap/ieee802_11_ht.c, "IEEE Std 802.11-2012, 8.4.2.61 and MIB
 *   defval"; OVERLAPPING_BSS_TRANS_DELAY_FACTOR 5 in
 *   src/common/ieee802_11_defs.h).
 * - The interval is 300 s: recalled as the default of
 *   dot11BSSWidthTriggerScanInterval, NOT read from the standard's text.
 *   hostapd takes the interval from its configuration (obss_interval,
 *   default 0: it then returns at once when the last 40 MHz intolerant
 *   station leaves, and schedules no return after a coexistence report).
 * The hold comes to 25 minutes; what the fix rests on is that it ends,
 * not its exact length.
 *
 * Which entries count is unchanged. With wifi_spec set the vendor's own
 * tracking stays as it was (flags set by a sighting and by received
 * beacons, cleared by its watchdog), and this hold is not used.
 *
 * The caller provides systime, rtw_time_after() and
 * rtw_get_passing_time_ms(); the host test drives them from a clock of
 * its own.
 */
#define RTW_AP_OBSS_TRANS_DELAY_FACTOR 5U
#define RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S 300U
#define RTW_AP_LEGACY_BSS_HOLD_MS (RTW_AP_OBSS_TRANS_DELAY_FACTOR * RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S * 1000U)

struct rtw_legacy_bss_hold {
	u8 seen;	/* a legacy BSS was sighted, newest at newest */
	systime newest;	/* the newest last_scanned of a legacy BSS a check counted */
};

/* the AP starts: nothing sighted yet */
static inline void rtw_legacy_bss_hold_clear(struct rtw_legacy_bss_hold *h)
{
	h->seen = 0;
	h->newest = 0;
}

/* a check counts a legacy BSS whose entry was last scanned at last_scanned */
static inline void rtw_legacy_bss_sighted(struct rtw_legacy_bss_hold *h, systime last_scanned)
{
	if (!h->seen || rtw_time_after(last_scanned, h->newest))
		h->newest = last_scanned;
	h->seen = 1;
}

/*
 * After a check's walk: whether a legacy BSS still holds the BSS, the
 * newest sighting younger than the hold. A hold that ran out is let go at
 * that check, and only a new sighting holds again. The age is a u32 of
 * milliseconds: a hold the AP does not check for about 49 days after it
 * ran out reads young again at that check and holds once more, for at
 * most the hold.
 */
static inline u8 rtw_legacy_bss_held(struct rtw_legacy_bss_hold *h)
{
	if (h->seen && rtw_get_passing_time_ms(h->newest) >= RTW_AP_LEGACY_BSS_HOLD_MS)
		h->seen = 0;
	return h->seen;
}

#endif /* __RTW_AP_OLBC_H__ */
