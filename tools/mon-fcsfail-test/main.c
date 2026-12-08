// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of who gets a frame with an FCS error in monitor mode. It
 * compiles the header the module is built from (include/rtw_mon_flags.h) and
 * runs its three rules over every input.
 *
 * What it holds:
 *   - the MAC is asked for such frames only for an adapter whose interface
 *     is in monitor mode and that has a request, from the interface or from
 *     its vif; never for a station or an AP, whatever flag the vif carries;
 *   - each interface gets such a frame by its own flag only: the adapter's
 *     interface by its flag, the monitor vif by its own;
 *   - a frame with a good FCS goes to every monitor interface, flag or not;
 *   - the flag of an interface follows the requests of cfg80211 as it does on
 *     a mac80211 driver: given flags replace the old ones, a request without
 *     flags leaves a monitor interface as it is, an interface that becomes a
 *     monitor interface starts without it, and any other type has none.
 */
#include <stdbool.h>
#include <stdio.h>

#include "rtw_mon_flags.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

#define BOTH (RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF)

/* the MAC's receive filter: frames with an FCS error only for an adapter in monitor mode with a request */
static void test_accept(void)
{
	unsigned int f;

	for (f = 0; f <= BOTH; f++) {
		CHECK(!rtw_mon_accept_crc_err(false, f), "flags 0x%x: a station's or an AP's receive filter takes FCS-error frames", f);
		CHECK(rtw_mon_accept_crc_err(true, f) == (f != 0), "flags 0x%x: monitor mode, the MAC %s", f,
		      f ? "is not asked for FCS-error frames" : "is asked for FCS-error frames nobody wants");
	}
}

static void test_wanted(void)
{
	unsigned int f;

	CHECK(RTW_MON_FCSFAIL_IF && RTW_MON_FCSFAIL_VIF && !(RTW_MON_FCSFAIL_IF & RTW_MON_FCSFAIL_VIF), "the two flags share a bit");
	for (f = 0; f <= BOTH; f++) {
		CHECK(rtw_mon_fcs_wanted(f, RTW_MON_FCSFAIL_IF, false) && rtw_mon_fcs_wanted(f, RTW_MON_FCSFAIL_VIF, false),
		      "flags 0x%x: a good frame is kept from an interface", f);
		CHECK(rtw_mon_fcs_wanted(f, RTW_MON_FCSFAIL_IF, true) == !!(f & RTW_MON_FCSFAIL_IF),
		      "flags 0x%x: the interface and FCS-error frames", f);
		CHECK(rtw_mon_fcs_wanted(f, RTW_MON_FCSFAIL_VIF, true) == !!(f & RTW_MON_FCSFAIL_VIF),
		      "flags 0x%x: the vif and FCS-error frames", f);
	}
}

static void test_next(void)
{
	int cur, was, given, fcsfail;

	for (cur = 0; cur < 2; cur++)
		for (was = 0; was < 2; was++)
			for (given = 0; given < 2; given++)
				for (fcsfail = 0; fcsfail < 2; fcsfail++) {
					bool want = given ? fcsfail : (was && cur);

					CHECK(!rtw_mon_fcsfail_next(cur, false, was, given, fcsfail),
					      "cur %d was %d given %d fcsfail %d: an interface that is not a monitor interface has the flag",
					      cur, was, given, fcsfail);
					CHECK(rtw_mon_fcsfail_next(cur, true, was, given, fcsfail) == want,
					      "cur %d was %d given %d fcsfail %d: flag %d, want %d",
					      cur, was, given, fcsfail, !want, want);
				}
}

/* the requests a user makes, in a row, on one interface */
static void test_session(void)
{
	bool f = false, mon = false;

#define REQ(monitor, given, fcsfail, want, what) do { \
	f = rtw_mon_fcsfail_next(f, monitor, mon, given, fcsfail); \
	mon = monitor; \
	CHECK(f == (want), "%s: flag %d", what, f); \
} while (0)

	REQ(true, false, false, false, "set type monitor");
	REQ(true, true, true, true, "set monitor fcsfail");
	REQ(true, false, false, true, "set type monitor again");
	REQ(true, true, false, false, "set monitor control");
	REQ(true, true, true, true, "set monitor fcsfail control");
	REQ(false, false, false, false, "set type managed");
	REQ(true, false, false, false, "set type monitor after managed");
	REQ(true, true, true, true, "set monitor fcsfail");
	REQ(false, true, true, false, "a type that is not monitor, with flags");
#undef REQ
}

int main(void)
{
	test_accept();
	test_wanted();
	test_next();
	test_session();

	if (failures) {
		printf("mon-fcsfail-test: %d checks failed\n", failures);
		return 1;
	}
	printf("mon-fcsfail-test: the three rules over every input, one session of requests: ok\n");
	return 0;
}
