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
	static const u16 legacy[12] = { 10, 20, 55, 110, 60, 90, 120, 180, 240, 360, 480, 540 };
	int i;

	for (i = 0; i < 12; i++)
		if (legacy[i] == rate)
			return i;
	return -1;
}

/*
 * HT (HT MCS at bits 12-43 of the layout) on the VHT rates of the same
 * streams: HT MCS 8 * s + n is VHT MCS n of stream s + 1, and VHT MCS 8 and 9
 * of a stream follow its MCS 7.
 */
static inline u64 rtw_ra_mask_ht_to_vht(u64 ht)
{
	u64 vht = 0, mcs;
	int s;

	for (s = 0; s < RTW_RA_MASK_HT_BYTES; s++) {
		mcs = (ht >> (RTW_RA_MASK_MCS_SHIFT + 8 * s)) & 0xff;
		if (mcs & 0x80)
			mcs |= 0x300;
		vht |= mcs << (RTW_RA_MASK_MCS_SHIFT + 10 * s);
	}
	return vht;
}

/*
 * One band of a request into B: LEGACY indexes RATES (the band's bitrates[],
 * N_RATES of them, in units of 100 kb/s, as cfg80211 indexes it), HT_MCS is the
 * request's HT MCS bitmap (MCS 8 * i + j is bit j of byte i, N_HT bytes),
 * VHT_MCS one word per stream (MCS j of stream i + 1 is bit j, N_VHT words),
 * LGI the long guard interval asked for. A rate the layout has no bit for (HT
 * MCS 32 and up, a fifth stream) is one the firmware cannot send: it is left
 * out. VHT_BAND: the band has VHT capability, and so VHT words in its
 * request. A band without has none, yet can have a VHT peer (a 2.4 GHz access
 * point that sends the VHT elements): that half is then the HT request on the
 * VHT rates of the same streams (rtw_ra_mask_ht_to_vht()). 0, or -1 when
 * the band's request names no rate at all (no legacy rate, no HT MCS and no
 * VHT rate): B is then left untouched. A request of one family is taken: a
 * peer of the kind it has no rate for keeps its own (rtw_ra_mask_user_and()).
 */
static inline int rtw_ra_mask_band_from_user(struct rtw_ra_user_band *b,
	u32 legacy, const u16 *rates, int n_rates,
	const u8 *ht_mcs, int n_ht, const u16 *vht_mcs, int n_vht, u8 lgi, int vht_band)
{
	u64 leg = 0, ht = 0, vht = 0;
	int i, bit;

	for (i = 0; i < n_rates && i < 32; i++) {
		if (!(legacy & ((u32)1 << i)))
			continue;
		bit = rtw_ra_mask_legacy_bit(rates[i]);
		if (bit >= 0)
			leg |= (u64)1 << bit;
	}
	for (i = 0; i < n_ht && i < RTW_RA_MASK_HT_BYTES; i++)
		ht |= (u64)ht_mcs[i] << (RTW_RA_MASK_MCS_SHIFT + 8 * i);
	for (i = 0; i < n_vht && i < RTW_RA_MASK_VHT_NSS; i++)
		vht |=(u64)(vht_mcs[i] & 0x3ff) << (RTW_RA_MASK_MCS_SHIFT + 10 * i);
	if (!vht_band)
		vht = rtw_ra_mask_ht_to_vht(ht);

	if (!(leg | ht | vht))
		return -1;
	b->ht = leg | ht;
	b->vht = leg | vht;
	b->lgi = lgi ? 1 : 0;
	return 0;
}

/*
 * Whether one band of a request takes a rate away: 0 when it asks for every
 * rate the band can send and the default guard interval, which is what
 * nl80211 makes of a request that names no rate for the band (`iw dev <if>
 * set bitrates` with nothing after it clears the mask that way). LEGACY and
 * N_RATES as above; HT_MCS against HT_RX (the band's HT receive mask, N_HT
 * bytes); VHT_BAND: the band has VHT, and then each of the N_VHT words of
 * VHT_MCS against the rates its VHT TX MCS map VHT_TX_MAP gives the stream
 * (two bits a stream: 0 MCS 0-7, 1 MCS 0-8, 2 MCS 0-9, 3 none); GI the guard
 * interval asked for (0 the default).
 */
static inline int rtw_ra_mask_band_cuts(u32 legacy, int n_rates,
	const u8 *ht_mcs, const u8 *ht_rx, int n_ht,
	int vht_band, const u16 *vht_mcs, u16 vht_tx_map, int n_vht, int gi)
{
	static const u16 vht_rates[4] = { 0x0ff, 0x1ff, 0x3ff, 0 };
	u32 all = n_rates >= 32 ? 0xffffffff : ((u32)1 << n_rates) - 1;
	int i;

	if (gi || (legacy & all) != all)
		return 1;
	for (i = 0; i < n_ht; i++)
		if ((ht_mcs[i] & ht_rx[i]) != ht_rx[i])
			return 1;
	for (i = 0; vht_band && i < n_vht && i < 8; i++) {
		u16 want = vht_rates[(vht_tx_map >> (2 * i)) & 3];

		if ((vht_mcs[i] & want) != want)
			return 1;
	}
	return 0;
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
	u64 r;

	if (!m->set || band < 0 || band >= RTW_RA_MASK_BANDS)
		return peer;
	r = peer & (vht ? m->band[band].vht : m->band[band].ht);
	return r ? r : peer;
}

/* The short guard interval may go to a peer of BAND that supports it. */
static inline int rtw_ra_mask_user_sgi(const struct rtw_ra_user_mask *m, int band, int peer_sgi)
{
	if (!m->set || band < 0 || band >= RTW_RA_MASK_BANDS)
		return peer_sgi;
	return peer_sgi && !m->band[band].lgi;
}

/*
 * phydm's cut by signal level (AFTER, from BEFORE) when the user's mask has
 * cut the peer's (USER_CUT): it may not leave the peer without a rate; the
 * user asked for these rates, so the cut by level is dropped instead.
 */
static inline u64 rtw_ra_mask_rssi_guard(int user_cut, u64 before, u64 after)
{
	if (user_cut && !after)
		return before;
	return after;
}

#endif /* __RTW_RA_MASK_H_ */
