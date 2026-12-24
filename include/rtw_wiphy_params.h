/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What cfg80211's set_wiphy_params may ask of this driver (`iw phy <phy> set
 * retry|rts|frag|distance`), and the values the driver keeps for it. Pure
 * functions: the module (cfg80211_rtw_set_wiphy_params(), the retry limit's
 * one writer rtw_hal_write_retry_limit()) and the host test
 * (tools/wiphy-params-test) compile this header, not a copy.
 *
 * cfg80211 writes the values asked for into the wiphy before it asks the
 * driver, and puts the old ones back when the driver refuses: a request is
 * taken whole or not at all.
 */
#ifndef __RTW_WIPHY_PARAMS_H_
#define __RTW_WIPHY_PARAMS_H_

/* the short and the long retry limit of REG_RETRY_LIMIT are 6 bits each */
#define RTW_RETRY_LIMIT_MAX	0x3f
/* the RTS threshold kept for "off": no frame is that long */
#define RTW_RTS_THRESH_OFF	0xffff
/* cfg80211's "off" of a threshold */
#define RTW_WIPHY_THRESH_OFF	0xffffffffU

/* one request: which values it changes (SET_*), the values, and whether it asks anything else (OTHER) */
struct rtw_wiphy_params {
	u8 set_retry_short, set_retry_long, set_rts, set_frag, other;
	u8 retry_short, retry_long;
	u32 rts, frag;
};

/*
 * 0, or the error that refuses the whole request. -EOPNOTSUPP: a change the
 * driver cannot carry out (the coverage class, dynamic ACK, the TXQ limits,
 * any it does not know), and a fragmentation threshold below FRAG_MAX (every
 * frame goes as one MPDU in one transfer: the driver has no working
 * fragmentation, as its wext setter says). -EINVAL: a retry limit the 6-bit
 * fields cannot hold (0, or above 63), an RTS threshold that is neither off
 * nor one the driver can keep, a fragmentation threshold above FRAG_MAX.
 */
static inline int rtw_wiphy_params_check(const struct rtw_wiphy_params *p, u32 frag_max)
{
	if (p->other)
		return -EOPNOTSUPP;
	if (p->set_retry_short && (p->retry_short < 1 || p->retry_short > RTW_RETRY_LIMIT_MAX))
		return -EINVAL;
	if (p->set_retry_long && (p->retry_long < 1 || p->retry_long > RTW_RETRY_LIMIT_MAX))
		return -EINVAL;
	if (p->set_rts && p->rts != RTW_WIPHY_THRESH_OFF && p->rts > RTW_RTS_THRESH_OFF)
		return -EINVAL;
	if (p->set_frag && p->frag != RTW_WIPHY_THRESH_OFF) {
		if (p->frag < frag_max)
			return -EOPNOTSUPP;
		if (p->frag > frag_max)
			return -EINVAL;
	}
	return 0;
}

/* the RTS threshold the transmit path compares a frame's length with, for cfg80211's RTS */
static inline u16 rtw_rts_thresh_from_wiphy(u32 rts)
{
	return rts == RTW_WIPHY_THRESH_OFF ? RTW_RTS_THRESH_OFF : (u16)rts;
}

/*
 * The wiphy's RTS threshold for the one the transmit path keeps: off when it
 * is above FRAME_MAX, the longest frame (MAX_FRAG_THRESHOLD), which it adds
 * RTS to none of: the module's default, 2347, reads off as before the driver
 * published its value.
 */
static inline u32 rtw_rts_thresh_to_wiphy(u16 thresh, u32 frame_max)
{
	return thresh > frame_max ? RTW_WIPHY_THRESH_OFF : thresh;
}

/*
 * The retry limit in force: the one the user set (USER, 0 for none) wins
 * over DFLT, the one the driver's state asks for.
 */
static inline u8 rtw_retry_limit_pick(u8 user, u8 dflt)
{
	return user ? user : dflt;
}

#endif /* __RTW_WIPHY_PARAMS_H_ */
