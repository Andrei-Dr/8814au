// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the survey a radio measurement request starts, on the driver's
 * own rm_sitesurvey() cut out of core/rtw_rm.c (the Makefile): usage rm_test.
 *
 * The duration such a request names comes from a peer. The survey's channel
 * timer runs for struct sitesurvey_parm.duration, the dwell a user's scan
 * request names, so the measurement must leave that 0 whatever the peer
 * named, and hand its own duration over in the field the scan's timeout
 * estimate alone reads.
 */
#include <stdio.h>

#include "rm_shim.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 40) \
				fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static struct sitesurvey_parm got;
static int surveys;

u8 rm_get_oper_class_via_ch(u8 ch) { (void)ch; return 81; }

int rm_get_ch_set(struct rtw_ieee80211_channel *pch_set, u8 op_class, u8 ch_num)
{
	(void)op_class;
	pch_set[0].hw_value = ch_num ? ch_num : 1;
	return 1;
}

u8 rtw_sitesurvey_cmd(_adapter *padapter, struct sitesurvey_parm *pparm)
{
	(void)padapter;
	got = *pparm;
	surveys++;
	return _SUCCESS;
}

#include "rm_extract.h"

static void measure(u16 meas_dur)
{
	static _adapter adapter;
	static struct sta_info sta = { .padapter = &adapter };
	struct rm_obj rm;

	memset(&rm, 0, sizeof(rm));
	memset(&got, 0xa5, sizeof(got));
	rm.rmid = 0x1234;
	rm.psta = &sta;
	rm.q.ch_num = 6;
	rm.q.m_mode = 1;
	rm.q.meas_dur = meas_dur;
	surveys = 0;
	CHECK(rm_sitesurvey(&rm) == _SUCCESS);
	CHECK(surveys == 1);
	CHECK(got.token == 0x1234 && got.ch_num == 1 && got.ssid_num == 1);
}

int main(void)
{
	static const u16 durs[] = { 0, 1, 20, 100, 1000, 5000, 0x7fff, 0xffff };
	unsigned i;

	for (i = 0; i < sizeof(durs) / sizeof(durs[0]); i++) {
		measure(durs[i]);
		/* the channel timer's dwell is not the peer's to name */
		CHECK(got.duration == 0);
		/* the timeout estimate still gets the measurement's duration */
		CHECK(got.meas_duration == durs[i]);
	}
	if (t_failures) {
		fprintf(stderr, "scan-dwell-test (rm): %lu of %lu checks FAILED\n", t_failures, t_checks);
		return 1;
	}
	printf("scan-dwell-test (rm): %lu checks passed\n", t_checks);
	return 0;
}
