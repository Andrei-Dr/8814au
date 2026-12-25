// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the survey a radio measurement request starts, on the driver's
 * own rm_sitesurvey() and the rtw_sitesurvey_cmd() it asks, cut out of
 * core/rtw_rm.c and core/rtw_cmd.c (the Makefile): usage rm_test.
 *
 * The duration such a request names comes from a peer, and the survey does
 * not run for it: its channel timer runs for struct sitesurvey_parm.duration,
 * the dwell a user's scan request names, which the measurement leaves 0. So
 * no timer takes the peer's number: the scan's timeout is worked out from the
 * time per channel the survey will really take.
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
static int surveys, estimates, lock_at_ask;
static _adapter adapter;
static u16 est_duration;

u8 rm_get_oper_class_via_ch(u8 ch) { (void)ch; return 81; }

int rm_get_ch_set(struct rtw_ieee80211_channel *pch_set, u8 op_class, u8 ch_num)
{
	(void)op_class;
	pch_set[0].hw_value = ch_num ? ch_num : 1;
	return 1;
}

void rtw_free_network_queue(_adapter *a, u8 all) { (void)a; (void)all; }
void rtw_led_control(_adapter *a, int action) { (void)a; (void)action; }
systime rtw_get_current_time(void) { return 1000; }

/* the survey command as the command thread would get it */
u8 rtw_enqueue_cmd(struct cmd_priv *p, struct cmd_obj *cmd)
{
	(void)p;
	got = *(struct sitesurvey_parm *)cmd->parmbuf;
	lock_at_ask = adapter.mlmepriv.lock;
	surveys++;
	free(cmd->parmbuf);
	free(cmd);
	return _SUCCESS;
}

/* what the scan timeout timer and the wait for the survey's end are given */
u32 rtw_scan_timeout_decision(_adapter *a, u16 duration)
{
	(void)a;
	estimates++;
	est_duration = duration;
	return 2000;
}

#include "cmd_extract.h"
#include "rm_extract.h"

static void measure(u16 meas_dur)
{
	static struct sta_info sta = { .padapter = &adapter };
	struct rm_obj rm;

	memset(&rm, 0, sizeof(rm));
	memset(&got, 0xa5, sizeof(got));
	memset(&adapter, 0, sizeof(adapter));
	rm.rmid = 0x1234;
	rm.psta = &sta;
	rm.q.ch_num = 6;
	rm.q.m_mode = 1;
	rm.q.meas_dur = meas_dur;
	surveys = estimates = 0;
	lock_at_ask = -1;
	est_duration = 0xa5a5;
	CHECK(rm_sitesurvey(&rm) == _SUCCESS);
	CHECK(surveys == 1);
	CHECK(got.token == 0x1234 && got.ch_num == 1 && got.ssid_num == 1);
	/* asked for under the lock an abort raises its flag under, as every survey is */
	CHECK(lock_at_ask == 1);
	CHECK(adapter.mlmepriv.lock == 0);
}

int main(void)
{
	static const u16 durs[] = { 0, 1, 20, 100, 1000, 5000, 0x7fff, 0xffff };
	unsigned i;

	for (i = 0; i < sizeof(durs) / sizeof(durs[0]); i++) {
		measure(durs[i]);
		/* the channel timer's dwell is not the peer's to name */
		CHECK(got.duration == 0);
		/* nor is the scan's timeout: it is of the time the survey takes */
		CHECK(estimates == 1 && est_duration == 0);
	}
	if (t_failures) {
		fprintf(stderr, "scan-dwell-test (rm): %lu of %lu checks FAILED\n", t_failures, t_checks);
		return 1;
	}
	printf("scan-dwell-test (rm): %lu checks passed\n", t_checks);
	return 0;
}
