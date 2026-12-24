/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The firmware's rate-adaptation reports (C2H 0x0C) as running totals for
 * ethtool -S ra_*: how many came, the reason each gives for the last rate
 * decision, the spatial streams and the width of the rate each reports, and
 * the packet error ratio of the last one that carried it. Pure arithmetic,
 * shared with tools/ra-report-test; the record and its lock are in hal_com.h.
 */
#ifndef __RTW_RA_RPT_H_
#define __RTW_RA_RPT_H_

/* the reasons of byte 3 (phydm_c2h_ra_report_handler()), as indexes */
enum rtw_ra_rsn {
	RTW_RA_RSN_FIXED,	/* 0xff: a fixed rate */
	RTW_RA_RSN_TRY_OK,	/* 1: a try at a higher rate succeeded */
	RTW_RA_RSN_TRY_FAIL,	/* 2: a try failed, the firmware tries again */
	RTW_RA_RSN_RATE_BACK,	/* 3: back to a lower rate */
	RTW_RA_RSN_START_RSSI,	/* 4: the start rate, chosen by the RSSI */
	RTW_RA_RSN_TRY,		/* 5: a try rate */
	RTW_RA_RSN_NUM
};

/* streams 1 to 3, and the widths 20, 40 and 80 MHz (CHANNEL_WIDTH_20/40/80) */
#define RTW_RA_NSS_NUM 3
#define RTW_RA_BW_NUM 3
/* byte 5 or 6 absent (a report shorter than 7 bytes), and ra_per before any */
#define RTW_RA_NONE 0xff

struct rtw_ra_rpt_acc {
	u64 reports;
	u64 rsn[RTW_RA_RSN_NUM];
	u64 nss[RTW_RA_NSS_NUM];
	u64 bw[RTW_RA_BW_NUM];
	u8 per;
};

static inline void rtw_ra_rpt_init(struct rtw_ra_rpt_acc *a)
{
	*a = (struct rtw_ra_rpt_acc){ .per = RTW_RA_NONE };
}

/* the index of reason byte B, or -1 (0, or a value no reason has) */
static inline int rtw_ra_rsn_index(u8 b)
{
	switch (b) {
	case 0xff:
		return RTW_RA_RSN_FIXED;
	case 1:
		return RTW_RA_RSN_TRY_OK;
	case 2:
		return RTW_RA_RSN_TRY_FAIL;
	case 3:
		return RTW_RA_RSN_RATE_BACK;
	case 4:
		return RTW_RA_RSN_START_RSSI;
	case 5:
		return RTW_RA_RSN_TRY;
	default:
		return -1;
	}
}

/*
 * One report: REASON its byte 3, NSS the streams of its rate (1 for a legacy
 * rate), PER and BW its bytes 5 and 6 or RTW_RA_NONE.
 */
static inline void rtw_ra_rpt_add(struct rtw_ra_rpt_acc *a, u8 reason, u8 nss, u8 per, u8 bw)
{
	int r = rtw_ra_rsn_index(reason);

	a->reports++;
	if (r >= 0)
		a->rsn[r]++;
	if (nss >= 1 && nss <= RTW_RA_NSS_NUM)
		a->nss[nss - 1]++;
	if (bw < RTW_RA_BW_NUM)
		a->bw[bw]++;
	if (per != RTW_RA_NONE)
		a->per = per;
}

#endif /* __RTW_RA_RPT_H_ */
