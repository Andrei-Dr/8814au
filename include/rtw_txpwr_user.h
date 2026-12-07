/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_TXPWR_USER_H__
#define __RTW_TXPWR_USER_H__

/*
 * The TX power a user asks for (cfg80211 set_tx_power: `iw dev <if> set
 * txpower auto | limit <mBm> | fixed <mBm>`) and what it does to the power
 * index of one rate.
 *
 * The chip takes an index per path and rate:
 *
 *	index = pg + offset
 *
 * pg is the calibrated index of the rate's section (CCK, OFDM, HT or VHT by
 * stream count) from the adapter's EEPROM: the index at which the path
 * delivers the section's base power. The base power comes from the chip's
 * power-by-rate table and is kept in index steps (pdbm steps per dB, 2 for
 * the RTL8814A). An index offset therefore is a power difference to the
 * base, and a power in dBm is the offset "that power in steps - base".
 *
 * Three things decide the offset:
 *
 *  by_rate  what the power-by-rate table gives this rate over or under the
 *           base; 0 when the table is not applied
 *  limit    the regulatory limit of the rate on this channel as an offset
 *           to the base. Where no limit applies the caller passes the
 *           chip's highest index, which bounds nothing an index can reach.
 *  the request
 *    automatic   the table's power plus the default's steps:
 *                min(by_rate, limit) + RTW_TXPWR_AUTO_BOOST
 *    limit N     the same, but no rate above N: min(that, N - base)
 *    fixed N     N for every rate, whatever the table gives it, under the
 *                regulatory limit: min(N - base, limit)
 *
 * The default's steps go on top of the regulatory limit, as this driver has
 * always added them: with the limit tables on, an automatic power and a
 * limit request above it are 1 dB over the limit. Only a fixed request
 * stays under it.
 *
 * The power is per transmit path, as the calibration and the limit tables
 * count it. Without a base power (no table loaded) a power in dBm cannot be
 * mapped, and the table's power is used.
 *
 * It uses no driver or kernel API on purpose: tools/txpwr-user-test compiles
 * this same file in user space.
 */
enum {
	RTW_TXPWR_AUTO = 0,	/* the state of a zeroed request */
	RTW_TXPWR_LIMITED,
	RTW_TXPWR_FIXED,
};

struct rtw_txpwr_user {
	u8 type;
	s32 mbm;	/* for RTW_TXPWR_LIMITED and RTW_TXPWR_FIXED */
};

/*
 * Index steps an automatic power is set above the table's: the default this
 * driver has always had (1 dB at 2 steps per dB), on top of the regulatory
 * limit.
 */
#define RTW_TXPWR_AUTO_BOOST	2

/* an offset is bounded to this many steps either way, far outside any index */
#define RTW_TXPWR_OFFSET_MAX	127

/* mBm to index steps, rounded down */
static inline s32 rtw_txpwr_mbm_to_steps(s32 mbm, u8 pdbm)
{
	s32 v = mbm * pdbm;

	return v >= 0 ? v / 100 : -((-v + 99) / 100);
}

static inline s32 rtw_txpwr_steps_to_mbm(s32 steps, u8 pdbm)
{
	return steps * 100 / pdbm;
}

/* the offset of a rate over its section's calibrated index: see above */
static inline s16 rtw_txpwr_offset(const struct rtw_txpwr_user *u, s16 by_rate, s16 limit,
	s16 base, int has_base, u8 pdbm)
{
	s32 table = (by_rate < limit ? by_rate : limit) + RTW_TXPWR_AUTO_BOOST;
	s32 cap, off;

	if (u->type == RTW_TXPWR_AUTO || !has_base)
		return (s16)table;

	cap = rtw_txpwr_mbm_to_steps(u->mbm, pdbm) - base;
	if (u->type == RTW_TXPWR_LIMITED)
		off = cap < table ? cap : table;
	else
		off = cap < limit ? cap : limit;

	if (off > RTW_TXPWR_OFFSET_MAX)
		off = RTW_TXPWR_OFFSET_MAX;
	if (off < -RTW_TXPWR_OFFSET_MAX)
		off = -RTW_TXPWR_OFFSET_MAX;
	return (s16)off;
}

#endif /* __RTW_TXPWR_USER_H__ */
