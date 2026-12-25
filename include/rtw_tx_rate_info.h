/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The rate a station's data frames go out at, decoded from the code the chip
 * uses in TX descriptors and in the firmware's rate-adaptation report, so
 * that it can be reported as legacy rate or MCS, streams, width and guard
 * interval; and the rate of the last data frame received from one, from the
 * code in the RX descriptor. No driver around it: tools/sta-info-test runs
 * it on the build host.
 *
 * Needs u8, u16 and bool from the includer.
 */
#ifndef __RTW_TX_RATE_INFO_H_
#define __RTW_TX_RATE_INFO_H_

/* rate codes (DESC_RATE* in hal_com.h) */
#define RTW_TXR_CODE_OFDM_FIRST	0x04	/* 6M; below it CCK 1M..11M */
#define RTW_TXR_CODE_HT_FIRST	0x0c	/* MCS0..MCS31 */
#define RTW_TXR_CODE_VHT_FIRST	0x2c	/* 1SS MCS0..9, 2SS, 3SS, 4SS */
#define RTW_TXR_CODE_LAST	0x53	/* VHT 4SS MCS9 */

/* bit 7 beside the rate code: short guard interval */
#define RTW_TXR_SGI		0x80
#define RTW_TXR_CODE_MASK	0x7f

/* widths, numbered as enum channel_width */
#define RTW_TXR_BW_20		0
#define RTW_TXR_BW_40		1
#define RTW_TXR_BW_80		2
#define RTW_TXR_BW_160		3
#define RTW_TXR_BW_80_80	4

enum rtw_tx_rate_kind {
	RTW_TXR_LEGACY = 0,
	RTW_TXR_HT,
	RTW_TXR_VHT,
};

struct rtw_tx_rate_info {
	u8 kind;	/* enum rtw_tx_rate_kind */
	u8 mcs;		/* HT: 0..31, VHT: 0..9; 0 for a legacy rate */
	u8 nss;		/* spatial streams, 1..4 */
	u8 bw;		/* RTW_TXR_BW_20..RTW_TXR_BW_160 */
	u8 sgi;		/* short guard interval */
	u16 legacy;	/* legacy rate in 100 kbit/s; 0 for an MCS */
};

/* where the rate of a station's data frames is taken from */
enum rtw_tx_rate_src {
	RTW_TXR_SRC_NONE = 0,	/* not known */
	RTW_TXR_SRC_FIXED,	/* the rate the user fixed */
	RTW_TXR_SRC_INITIAL,	/* the driver's initial rate for the MAC ID */
	RTW_TXR_SRC_REPORT,	/* the firmware's last rate-adaptation report */
};

/*
 * rtw_tx_rate_source - which rate a data frame to a station is sent at
 * @fixed: the user fixed a rate
 * @fw_adapts: the firmware adapts the rate
 * @macid_ok: the station's MAC ID has an initial rate
 * @reported: the firmware has reported a rate for the station
 *
 * The order the TX descriptor is filled in: a fixed rate before anything,
 * else the initial rate while the firmware does not adapt, else the report.
 */
static inline u8 rtw_tx_rate_source(bool fixed, bool fw_adapts, bool macid_ok,
				    bool reported)
{
	if (fixed)
		return RTW_TXR_SRC_FIXED;
	if (!fw_adapts)
		return macid_ok ? RTW_TXR_SRC_INITIAL : RTW_TXR_SRC_NONE;

	return reported ? RTW_TXR_SRC_REPORT : RTW_TXR_SRC_NONE;
}

/* a width as RTW_TXR_BW_20..160: 80+80 counts as 160, anything else as 20 */
static inline u8 rtw_tx_rate_bw_norm(u8 bw)
{
	if (bw <= RTW_TXR_BW_160)
		return bw;
	return bw == RTW_TXR_BW_80_80 ? RTW_TXR_BW_160 : RTW_TXR_BW_20;
}

/*
 * rtw_tx_rate_decode - decode a rate code
 * @rate: the code, with RTW_TXR_SGI
 * @rpt_bw: the width reported with the rate (enum channel_width), or any
 *          value above RTW_TXR_BW_160 if none was reported
 * @link_bw: the width data frames to this peer are sent at when nothing
 *           lowers it (enum channel_width)
 *
 * The reported width is used only up to the link's: no frame is sent wider
 * than that. A legacy rate is 20 MHz with the long guard interval, an HT
 * rate at most 40 MHz. Returns false, with @out untouched, for a code that
 * is not a rate.
 */
static inline bool rtw_tx_rate_decode(u8 rate, u8 rpt_bw, u8 link_bw,
				      struct rtw_tx_rate_info *out)
{
	static const u16 legacy[] = {
		10, 20, 55, 110,			/* CCK */
		60, 90, 120, 180, 240, 360, 480, 540,	/* OFDM */
	};
	u8 code = rate & RTW_TXR_CODE_MASK;
	u8 bw = rtw_tx_rate_bw_norm(link_bw);
	u8 idx;

	if (code > RTW_TXR_CODE_LAST)
		return false;

	/* bw is at most 160 here, so "none reported" never passes */
	if (rpt_bw < bw)
		bw = rpt_bw;

	out->sgi = !!(rate & RTW_TXR_SGI);
	out->legacy = 0;
	out->mcs = 0;
	out->nss = 1;

	if (code < RTW_TXR_CODE_HT_FIRST) {
		out->kind = RTW_TXR_LEGACY;
		out->legacy = legacy[code];
		out->sgi = 0;
		bw = RTW_TXR_BW_20;
	} else if (code < RTW_TXR_CODE_VHT_FIRST) {
		out->kind = RTW_TXR_HT;
		out->mcs = code - RTW_TXR_CODE_HT_FIRST;
		out->nss = out->mcs / 8 + 1;
		if (bw > RTW_TXR_BW_40)
			bw = RTW_TXR_BW_40;
	} else {
		idx = code - RTW_TXR_CODE_VHT_FIRST;
		out->kind = RTW_TXR_VHT;
		out->mcs = idx % 10;
		out->nss = idx / 10 + 1;
	}
	out->bw = bw;

	return true;
}

/*
 * The rate of a station's last unicast data frame received, with the width
 * its phy status gave, kept in one word that the receive path writes with
 * one store: a reader never pairs one frame's rate with another's width.
 * The receive path, which runs per frame, only puts the two bytes side by
 * side as they came; whether they are a rate at a known width is worked out
 * when a station dump asks (rtw_rx_rate_decode()). The chip's receive status
 * names no guard interval, so a received rate decodes with the long one.
 */

/*
 * The word for a frame's rate @rate at width @bw (enum channel_width), both
 * as received. The width is kept plus one, so that the word of an entry no
 * frame was kept for, 0, is no pair (0 and 0 are CCK 1M at 20 MHz); width
 * 0xff, which is no width, wraps to that empty word.
 */
static inline u16 rtw_rx_rate_raw(u8 rate, u8 bw)
{
	return (u16)(((bw + 1) << 8) | rate);
}

/*
 * Decode a word rtw_rx_rate_raw() made; false, with @out untouched, for the
 * empty word, a code that is no rate, or a width that is not known (a frame
 * with no phy status: CHANNEL_WIDTH_MAX).
 */
static inline bool rtw_rx_rate_decode(u16 w, struct rtw_tx_rate_info *out)
{
	u8 code = w & RTW_TXR_CODE_MASK;
	/* the empty word's width comes out as 0xff: not known, as CHANNEL_WIDTH_MAX */
	u8 bw = (u8)((w >> 8) - 1);

	if (code > RTW_TXR_CODE_LAST || bw > RTW_TXR_BW_80_80)
		return false;
	return rtw_tx_rate_decode(code, bw, bw, out);
}

#endif /* __RTW_TX_RATE_INFO_H_ */
