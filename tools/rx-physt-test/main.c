// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of whether a received PPDU's PHY status is worked out. It
 * compiles the header the module is built from (include/rtw_rx_physt.h) and
 * runs its rule over its inputs.
 *
 * What it holds:
 *   - a station on a busy link keeps the PHY status of the first
 *     RTW_RX_PHYST_KEEP data PPDUs of a window, then of one in four; a new
 *     window starts over, also across a wrap of the tick counter and on the
 *     first frame ever (window 0);
 *   - while a monitor vif beside the station takes a copy of each frame,
 *     every data PPDU keeps its PHY status, busy link or not, and none of
 *     them counts toward the window; once the vif closes (the drain after
 *     the close included) the window applies again where it was;
 *   - every frame that is not a data frame, every frame for an adapter that
 *     is not a station (an AP), in monitor mode or in MP mode keeps it and
 *     counts toward no window, whatever the vif does.
 */
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtw_rx_physt.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

#define SPAN	25UL	/* a window of 100 ms at HZ 250 */

enum mode { STA, AP, MONITOR, MP };
static const char *const mode_name[] = { "station", "AP", "monitor", "MP" };
static const enum rtw_mon_sniff_rx sniffs[] = {
	RTW_MON_SNIFF_RX_OFF, RTW_MON_SNIFF_RX_COPY, RTW_MON_SNIFF_RX_DRAIN,
};
static const char *const sniff_name[] = { "no vif", "vif open", "vif draining" };

static bool wanted(enum mode m, bool data, enum rtw_mon_sniff_rx sniff, struct rtw_rx_physt_win *w,
		   unsigned long now)
{
	/* a station in name in monitor and MP mode too: those decide alone */
	return rtw_rx_physt_wanted(data, m != AP, m == MONITOR, m == MP, sniff, w, now, SPAN);
}

/* what the window keeps of the n-th data PPDU in it (from 1) */
static bool window_keeps(unsigned int n)
{
	return n <= RTW_RX_PHYST_KEEP || n % 4 == 0;
}

/* a busy link: 64 data PPDUs in one window keep 16 + 12 */
static void test_station_busy(void)
{
	struct rtw_rx_physt_win w;
	unsigned int n, kept = 0;
	bool k;

	memset(&w, 0, sizeof(w));
	for (n = 1; n <= 64; n++) {
		k = wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, 1000);
		CHECK(k == window_keeps(n), "data PPDU %u of a window: kept %d", n, k);
		kept += k;
	}
	CHECK(kept == 28, "64 data PPDUs in a window keep %u, not 28", kept);
	CHECK(w.cnt == 64, "the window counted %u, not 64", w.cnt);
}

/* an idle link: a few PPDUs per window, each window starts over, all kept */
static void test_station_idle(void)
{
	struct rtw_rx_physt_win w;
	unsigned long now = 5000;
	unsigned int i, n;

	memset(&w, 0, sizeof(w));
	for (i = 0; i < 40; i++, now += SPAN) {
		for (n = 0; n < 4; n++)
			CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, now + n),
			      "an idle window %u drops PPDU %u", i, n);
		CHECK(w.cnt == 4 && w.start == now, "window %u: count %u start %lu", i, w.cnt, w.start);
	}
}

/* the window ends at exactly SPAN, not before */
static void test_window_edge(void)
{
	struct rtw_rx_physt_win w;
	unsigned int n;

	memset(&w, 0, sizeof(w));
	for (n = 1; n <= 20; n++)
		wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, 100);
	/* the last tick of the window still counts in it: the 21st is dropped */
	CHECK(!wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, 100 + SPAN - 1), "PPDU 21 one tick before the end");
	CHECK(w.cnt == 21 && w.start == 100, "count %u start %lu", w.cnt, w.start);
	/* at SPAN a new window: kept, counted 1 */
	CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, 100 + SPAN), "first PPDU of a new window dropped");
	CHECK(w.cnt == 1 && w.start == 100 + SPAN, "new window: count %u start %lu", w.cnt, w.start);
}

/* the first frame ever (window 0) and a wrap of the counter start a window */
static void test_wrap(void)
{
	struct rtw_rx_physt_win w;
	unsigned long t0 = ULONG_MAX - 3;
	unsigned int n;

	memset(&w, 0, sizeof(w));
	w.cnt = 100;		/* left over: the first frame must not take it */
	CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, 0 + SPAN), "the first frame ever is dropped");
	CHECK(w.cnt == 1, "the first frame ever counts %u", w.cnt);

	memset(&w, 0, sizeof(w));
	w.start = t0;
	w.cnt = 30;
	/* before the wrap t0 + 1 is in the window; by value it is past t0 + SPAN, which wrapped */
	CHECK(!wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, t0 + 1), "inside a window before the wrap");
	CHECK(w.cnt == 31 && w.start == t0, "before the wrap: count %u start %lu", w.cnt, w.start);
	w.cnt = 30;
	/* t0 + SPAN - 1 wraps past 0 and is still in the window: PPDU 31 is dropped */
	CHECK(!wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, t0 + SPAN - 1), "inside a window across the wrap");
	CHECK(w.cnt == 31 && w.start == t0, "across the wrap: count %u start %lu", w.cnt, w.start);
	CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, t0 + SPAN), "a window that ended across the wrap");
	CHECK(w.cnt == 1 && w.start == t0 + SPAN, "after the wrap: count %u start %lu", w.cnt, w.start);
	for (n = 2; n <= RTW_RX_PHYST_KEEP; n++)
		CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, t0 + SPAN), "PPDU %u after the wrap", n);
}

/* a vif open beside a busy station: every data PPDU kept, none counted */
static void test_vif_open(void)
{
	struct rtw_rx_physt_win w;
	unsigned int n;

	memset(&w, 0, sizeof(w));
	w.start = 1000;
	w.cnt = 40;		/* a busy window already past its first 16 */
	for (n = 0; n < 200; n++)
		CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_COPY, &w, 1000 + n % SPAN),
		      "vif open: data PPDU %u dropped", n);
	CHECK(w.cnt == 40 && w.start == 1000, "vif open moved the window: count %u start %lu", w.cnt, w.start);

	/* closed (draining) in the same window: it goes on from 40 */
	for (n = 41; n <= 48; n++)
		CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_DRAIN, &w, 1010) == window_keeps(n),
		      "vif draining: data PPDU %u", n);
	/* closed for good: the same */
	for (n = 49; n <= 56; n++)
		CHECK(wanted(STA, true, RTW_MON_SNIFF_RX_OFF, &w, 1011) == window_keeps(n),
		      "vif closed: data PPDU %u", n);
	CHECK(w.cnt == 56, "after the vif: count %u", w.cnt);
}

/*
 * The whole matrix: vif off/open/draining x busy/idle window x data/not x
 * station/AP/monitor/MP. Busy: the window is past its first 16 and the next
 * count is not a multiple of four, so the window alone drops the frame.
 */
static void test_matrix(void)
{
	unsigned int m, s, busy, data;
	struct rtw_rx_physt_win w;
	bool want, got, counts;

	for (m = STA; m <= MP; m++)
		for (s = 0; s < 3; s++)
			for (busy = 0; busy < 2; busy++)
				for (data = 0; data < 2; data++) {
					w.start = 7000;
					w.cnt = busy ? 40 : 3;	/* the next is 41 or 4 */
					counts = m == STA && data && sniffs[s] != RTW_MON_SNIFF_RX_COPY;
					want = !counts || !busy;
					got = wanted((enum mode)m, data, sniffs[s], &w, 7001);
					CHECK(got == want, "%s, %s, %s window, %s: kept %d, want %d",
					      mode_name[m], sniff_name[s], busy ? "busy" : "idle",
					      data ? "data" : "not data", got, want);
					CHECK(w.cnt == (busy ? 40u : 3u) + counts && w.start == 7000,
					      "%s, %s, %s window, %s: count %u start %lu", mode_name[m],
					      sniff_name[s], busy ? "busy" : "idle", data ? "data" : "not data",
					      w.cnt, w.start);
				}
}

int main(void)
{
	test_station_busy();
	test_station_idle();
	test_window_edge();
	test_wrap();
	test_vif_open();
	test_matrix();

	if (failures) {
		printf("%d failure(s)\n", failures);
		return 1;
	}
	printf("rx-physt-test: all checks passed\n");
	return 0;
}
