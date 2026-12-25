// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_ps_state.h: whether power save can run on an
 * interface, as ethtool -S power_save reports it. See the Makefile.
 */
#include <stdio.h>

#include "rtw_ps_state.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

int main(void)
{
	int built, leisure, requested, station;

	/* every combination: 1 with all four, 0 with any one missing */
	for (built = 0; built <= 1; built++)
		for (leisure = 0; leisure <= 1; leisure++)
			for (requested = 0; requested <= 1; requested++)
				for (station = 0; station <= 1; station++) {
					int want = built + leisure + requested + station == 4;

					CHECK(rtw_ps_can_run(built, leisure, requested, station) == want);
				}

	/* each condition alone decides, with the other three there */
	CHECK(rtw_ps_can_run(1, 1, 1, 1) == 1);
	CHECK(rtw_ps_can_run(0, 1, 1, 1) == 0);	/* a build without LPS: nothing sleeps, whatever was asked */
	CHECK(rtw_ps_can_run(1, 0, 1, 1) == 0);	/* loaded with power save off */
	CHECK(rtw_ps_can_run(1, 1, 0, 1) == 0);	/* power save turned off on the interface */
	CHECK(rtw_ps_can_run(1, 1, 1, 0) == 0);	/* an AP, a monitor, an ad hoc interface */

	/* the inputs are words of the driver, not 0 and 1: a state mask, a u8 */
	CHECK(rtw_ps_can_run(1, 0x80, 1, 0x08) == 1);

	/* the build's own input, and the row of each build with everything else there */
#ifdef CONFIG_LPS
	CHECK(RTW_PS_LPS_BUILT == 1);
	CHECK(rtw_ps_can_run(RTW_PS_LPS_BUILT, 1, 1, 1) == 1);
#else
	CHECK(RTW_PS_LPS_BUILT == 0);
	CHECK(rtw_ps_can_run(RTW_PS_LPS_BUILT, 1, 1, 1) == 0);
#endif

	printf("ps-state-test (%s): %lu checks, %lu failures\n",
	       RTW_PS_LPS_BUILT ? "a build with LPS" : "a build without LPS", t_checks, t_failures);
	return t_failures != 0;
}
