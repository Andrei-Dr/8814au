/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A user's transmit rate mask (nl80211 NL80211_CMD_SET_TX_BITRATE_MASK, `iw
 * dev <if> set bitrates`) in the layout of the firmware's rate mask, and what
 * it does to the rate mask phydm sends the firmware for a peer
 * (phydm_get_bb_mod_ra_mask()). Pure functions: the module and the host test
 * (tools/ra-mask-test) compile this header, not a copy.
 *
 * The layout is the one rtw_hal_update_sta_rate_mask() (hal/hal_com.c) builds
 * a peer's mask in: bits 0-3 the CCK rates (1, 2, 5.5 and 11 Mb/s), bits 4-11
 * the OFDM rates (6 to 54 Mb/s), and from bit 12 either the HT MCS (bit
 * 12 + MCS) of a peer without VHT or the VHT rates (bit 12 + 10 * stream +
 * MCS, stream counted from 0) of a VHT peer. A band's request so has two
 * masks: one for the peers of each kind.
 */
#ifndef __RTW_RA_MASK_H_
#define __RTW_RA_MASK_H_

#define RTW_RA_MASK_BANDS	2	/* 0: 2.4 GHz, 1: 5 GHz */
#define RTW_RA_MASK_HT_BYTES	4	/* HT MCS 0-31, bits 12-43 */
#define RTW_RA_MASK_VHT_NSS	4	/* 4 streams of 10 rates, bits 12-51 */
#define RTW_RA_MASK_MCS_SHIFT	12

struct rtw_ra_user_band {
	u64 ht;		/* the legacy rates and the HT MCS asked for */
	u64 vht;	/* the legacy rates and the VHT rates asked for */
	u8 lgi;		/* the long guard interval only */
};

/* all zero: no mask in force (an adapter's is zeroed at its allocation) */
struct rtw_ra_user_mask {
	u8 set;
	struct rtw_ra_user_band band[RTW_RA_MASK_BANDS];
};

/* The bit of a legacy rate (in units of 100 kb/s), or -1 for no rate of the layout. */
static inline int rtw_ra_mask_legacy_bit(u16 rate)
{
	(void)rate;
	return -1;	/* today: no user mask, no layout */
}

/*
 * One band of a request into B: LEGACY indexes RATES (the band's bitrates[],
 * N_RATES of them, in units of 100 kb/s, as cfg80211 indexes it), HT_MCS is the
 * request's HT MCS bitmap (MCS 8 * i + j is bit j of byte i, N_HT bytes),
 * VHT_MCS one word per stream (MCS j of stream i + 1 is bit j, N_VHT words),
 * LGI the long guard interval asked for. A rate the layout has no bit for (HT
 * MCS 32 and up, a fifth stream) is one the firmware cannot send: it is left
 * out. VHT_BAND: the band has VHT peers (its VHT capability). 0, or -1 when
 * the band's request keeps no rate for a peer without VHT, or (VHT_BAND) for
 * a VHT peer: B is then left untouched.
 */
static inline int rtw_ra_mask_band_from_user(struct rtw_ra_user_band *b,
	u32 legacy, const u16 *rates, int n_rates,
	const u8 *ht_mcs, int n_ht, const u16 *vht_mcs, int n_vht, u8 lgi, int vht_band)
{
	(void)b; (void)legacy; (void)rates; (void)n_rates; (void)ht_mcs; (void)n_ht;
	(void)vht_mcs; (void)n_vht; (void)lgi; (void)vht_band;
	return 0;	/* today: the request is taken and changes nothing */
}

/*
 * PEER (a peer's mask as phydm has cut it by mode, streams and width) with
 * the user's mask of BAND in force: the rates of both. A user mask that
 * leaves the peer no rate is not applied to it (the firmware takes no empty
 * mask): the peer keeps PEER.
 */
static inline u64 rtw_ra_mask_user_and(const struct rtw_ra_user_mask *m,
	int band, int vht, u64 peer)
{
	(void)m; (void)band; (void)vht;
	return peer;	/* today: no user mask reaches a peer */
}

/* The short guard interval may go to a peer of BAND that supports it. */
static inline int rtw_ra_mask_user_sgi(const struct rtw_ra_user_mask *m, int band, int peer_sgi)
{
	(void)m; (void)band;
	return peer_sgi;
}

/*
 * phydm's cut by signal level (AFTER, from BEFORE) when the user's mask has
 * cut the peer's (USER_CUT): it may not leave the peer without a rate; the
 * user asked for these rates, so the cut by level is dropped instead.
 */
static inline u64 rtw_ra_mask_rssi_guard(int user_cut, u64 before, u64 after)
{
	(void)user_cut; (void)before;
	return after;
}

#endif /* __RTW_RA_MASK_H_ */
