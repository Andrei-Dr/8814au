/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The dwell per channel a cfg80211 scan request names (cfg80211_rtw_scan()),
 * as the survey's channel timer takes it. No driver around it:
 * tools/scan-dwell-test runs it on the build host.
 *
 * nl80211 gives the dwell in TUs of 1024 us (NL80211_ATTR_MEASUREMENT_DURATION,
 * `iw scan duration N`); the survey takes ms in a u16
 * (struct sitesurvey_parm.duration, where 0 keeps the survey's own time per
 * channel, SURVEY_TO). The ms are rounded up, so a channel is never left
 * before the time asked, and a dwell whose ms do not fit the u16 is refused,
 * never clamped: the request then asked for something the survey cannot do.
 *
 * Needs u16 and u32 from the includer.
 */
#ifndef __RTW_SCAN_DWELL_H_
#define __RTW_SCAN_DWELL_H_

/* the longest dwell the survey's u16 of ms holds */
#define RTW_SCAN_DWELL_MS_MAX 0xffff

/*
 * rtw_scan_dwell_ms - the survey's dwell per channel for a request's dwell
 * @tu: the request's dwell in TUs (0: it names none)
 * @ms: gets the dwell in ms, rounded up (0 when @tu is 0)
 *
 * Returns 0, or -1 when the dwell does not fit the survey's u16 of ms
 * (@ms is left alone then).
 */
static inline int rtw_scan_dwell_ms(u16 tu, u16 *ms)
{
	u32 v = ((u32)tu * 1024 + 999) / 1000;

	if (v > RTW_SCAN_DWELL_MS_MAX)
		return -1;
	*ms = (u16)v;
	return 0;
}

/*
 * rtw_scan_unrun_aborted - the answer to a scan request that gets no survey
 * @refused: the request was refused inside a scan hold-off
 * @dwell_ms: the dwell per channel the request named, in ms (0: none)
 *
 * A request that named a dwell asked for that time on each channel: when no
 * channel is visited for it, it was not carried out, and the results of the
 * last survey are not its answer. A request that named none keeps the answer
 * it always had.
 *
 * Returns 1 when the request is reported aborted, 0 when it is reported
 * complete, with the results of the last survey.
 */
static inline int rtw_scan_unrun_aborted(int refused, u16 dwell_ms)
{
	return (refused || dwell_ms) ? 1 : 0;
}

/*
 * rtw_scan_bl_ms - the time on a channel of the survey's antenna-diversity
 * baseline pass
 * @scan_ms: the time on the channel the survey takes otherwise, in ms
 * @dwell_ms: the dwell per channel the request named, in ms (0: none)
 *
 * The baseline pass halves the survey's own time per channel; a dwell the
 * request named is the time it asked for, and is kept whole.
 */
static inline u16 rtw_scan_bl_ms(u16 scan_ms, u16 dwell_ms)
{
	return dwell_ms ? scan_ms : scan_ms / 2;
}

#endif /* __RTW_SCAN_DWELL_H_ */
