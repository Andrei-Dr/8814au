// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of what a scan does with the channel set in force, on the
 * driver's own functions cut out of their source files (the Makefile):
 *
 *   sitesurvey_pick_ch_behavior()   the step of a scan: which channel, with
 *                                   which scan type, for a request and for an
 *                                   in-driver P2P scan, against a set that
 *                                   may have changed since the scan started;
 *   site_survey()                   a probe request goes out on an active
 *                                   step only;
 *   _rtw_set_chplan_cmd()           the result of a plan command that was
 *                                   queued: done, failed, or not done in time.
 *
 * rtw_scan_step() (include/rtw_chplan_rules.h) is the rule of one channel;
 * main.c has its truth table. This holds that the functions use it as they
 * must: the walk, the index, the scan type taken from the step, the probe.
 */
#include <stdio.h>

#include "scan_shim.h"
#include "rtw_chplan_rules.h"

int warn_on_count;
int give_up_warns;
static int probes, p2p_probes, hdl_calls, locked_calls, enqueues, enqueue_result = _SUCCESS, hdl_result = H2C_SUCCESS, sw_disabled;
static bool thread_runs;
/* rtw_cmd_wait(): how each wait for the queued command ends, in turn; the next step is the driver's own rule (rtw_cmd_after_wait()) */
static struct { enum rtw_cmd_wait_end end; bool unqueued; } wait_script[4];
static int waits;
static u8 set_ch;

int rtw_chset_search_ch(RT_CHANNEL_INFO *ch_set, const u32 ch)
{
	for (int i = 0; i < MAX_CHANNEL_NUM; i++)
		if (ch_set[i].ChannelNum == ch)
			return i;
	return -1;
}
void scan_abort_hdl(_adapter *a) { (void)a; }
void set_channel_bwmode(_adapter *a, u8 ch, int off, int bw) { (void)a; (void)off; (void)bw; set_ch = ch; }
bool rtw_cfg80211_is_p2p_scan(_adapter *a) { return a->is_p2p_scan; }
void issue_probereq_p2p(_adapter *a, NDIS_802_11_SSID *ssid) { (void)a; (void)ssid; p2p_probes++; }
void issue_probereq(_adapter *a, NDIS_802_11_SSID *ssid, u8 *da) { (void)a; (void)ssid; (void)da; probes++; }
void issue_probereq_ex(_adapter *a, NDIS_802_11_SSID *ssid, u8 *da, u8 ch, bool w, int t, int ms)
{
	(void)a; (void)ssid; (void)da; (void)ch; (void)w; (void)t; (void)ms;
	probes++;
}
u8 rtw_hal_is_disable_sw_channel_plan(_adapter *a) { (void)a; return sw_disabled; }
bool rtw_is_channel_plan_valid(u8 chplan) { return chplan < 0x80; }
void rtw_sctx_init(struct submit_ctx *sctx, int timeout_ms) { (void)timeout_ms; sctx->status = RTW_SCTX_SUBMITTED; }
/* the command is the queue's once handed over: the thread frees it when it runs or drops it, rtw_enqueue_cmd() when it refuses it */
u8 rtw_enqueue_cmd(struct cmd_priv *p, struct cmd_obj *c)
{
	(void)p;
	enqueues++;
	free(c->parmbuf);
	free(c);
	return enqueue_result;
}
static int thread_runs_asks_left = -1;
bool rtw_cmd_thread_runs(_adapter *a)
{
	bool r = thread_runs;

	(void)a;
	/* a thread that stops between two asks: asked about with a number of asks left, it runs for them and then it does not */
	if (thread_runs_asks_left == 0)
		r = false;
	else if (thread_runs_asks_left > 0)
		thread_runs_asks_left--;
	return r;
}
u8 set_chplan_locked(_adapter *a, u8 *pbuf) { (void)a; (void)pbuf; locked_calls++; return hdl_result; }
enum rtw_cmd_next rtw_cmd_wait(_adapter *adapter, struct cmd_obj *obj, struct submit_ctx *sctx, bool *taken_back)
{
	enum rtw_cmd_next next;

	(void)adapter; (void)obj; (void)sctx;
	next = rtw_cmd_after_wait(wait_script[waits].end, wait_script[waits].unqueued);
	if (taken_back)
		*taken_back = wait_script[waits].unqueued;
	waits++;
	return next;
}
u8 set_chplan_hdl(_adapter *a, u8 *pbuf) { (void)a; (void)pbuf; hdl_calls++; return hdl_result; }

#include "pick_extract.h"
#include "survey_extract.h"
#include "chplancmd_extract.h"

static int failures, checks;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static void set_set(_adapter *a, const u8 *chs, const RT_SCAN_TYPE *types, int n)
{
	memset(a->rfctl.channel_set, 0, sizeof(a->rfctl.channel_set));
	for (int i = 0; i < MAX_CHANNEL_NUM; i++)
		a->rfctl.channel_set[i].ChannelNum = 0;
	for (int i = 0; i < n; i++) {
		a->rfctl.channel_set[i].ChannelNum = chs[i];
		a->rfctl.channel_set[i].ScanType = types[i];
	}
}

static void set_req(_adapter *a, const u8 *chs, const u32 *flags, int n)
{
	struct ss_res *ss = &a->mlmeextpriv.sitesurvey_res;

	memset(ss, 0, sizeof(*ss));
	for (int i = 0; i < n; i++) {
		ss->ch[i].hw_value = chs[i];
		ss->ch[i].flags = flags ? flags[i] : 0;
	}
	ss->ch_num = n;
}

/* ---- the step of a scan that was asked for channels ---- */
static void test_request_steps(void)
{
	static _adapter a;
	struct ss_res *ss = &a.mlmeextpriv.sitesurvey_res;
	u8 ch;
	RT_SCAN_TYPE type;
	u8 req[] = { 1, 6, 11 };
	u8 set[] = { 1, 6, 11 };
	RT_SCAN_TYPE act[] = { SCAN_ACTIVE, SCAN_ACTIVE, SCAN_ACTIVE };
	RT_SCAN_TYPE pas[] = { SCAN_ACTIVE, SCAN_PASSIVE, SCAN_ACTIVE };
	u32 flg_none[] = { 0, 0, 0 };
	u32 flg_pas[] = { 0, RTW_IEEE80211_CHAN_PASSIVE_SCAN, 0 };
	u8 r;

	memset(&a, 0, sizeof(a));
	set_set(&a, set, act, 3);
	set_req(&a, req, flg_none, 3);
	r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
	CHECK(r == SCAN_PROCESS && ch == 1 && type == SCAN_ACTIVE, "an active channel of the set: step %d ch %d type %d", r, ch, type);

	/* the scan type is the set's, not the request's: the set scans channel 6 passively now */
	set_set(&a, set, pas, 3);
	ss->channel_idx = 1;
	r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
	CHECK(r == SCAN_PROCESS && ch == 6 && type == SCAN_PASSIVE,
	      "a channel the set scans passively, asked for as active: ch %d type %d", ch, type);

	/* and the request's mark holds where the set says active */
	set_set(&a, set, act, 3);
	set_req(&a, req, flg_pas, 3);
	ss->channel_idx = 1;
	r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
	CHECK(r == SCAN_PROCESS && ch == 6 && type == SCAN_PASSIVE,
	      "a channel asked for as passive: ch %d type %d", ch, type);

	/* an active step stays active: the request is not passive, the set is not */
	set_req(&a, req, flg_none, 3);
	ss->channel_idx = 2;
	r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
	CHECK(r == SCAN_PROCESS && ch == 11 && type == SCAN_ACTIVE, "the last active channel: ch %d type %d", ch, type);

	/* a channel the set lost is passed over, the next one is the step */
	{
		u8 lost[] = { 1, 11 };
		RT_SCAN_TYPE lt[] = { SCAN_ACTIVE, SCAN_ACTIVE };

		set_set(&a, lost, lt, 2);
		ss->channel_idx = 1;
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_PROCESS && ch == 11 && ss->channel_idx == 2, "a lost channel is passed over: ch %d idx %d", ch, ss->channel_idx);
	}

	/* every channel left is lost: the scan is complete */
	{
		u8 none[] = { 36 };
		RT_SCAN_TYPE nt[] = { SCAN_ACTIVE };

		set_set(&a, none, nt, 1);
		ss->channel_idx = 0;
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_COMPLETE && ch == 0, "no channel left: step %d ch %d", r, ch);
	}
}

/* ---- the step of an in-driver P2P scan ---- */
static void test_p2p_steps(void)
{
	static _adapter a;
	struct ss_res *ss = &a.mlmeextpriv.sitesurvey_res;
	u8 ch;
	RT_SCAN_TYPE type;
	u8 req[] = { 1 };
	u8 r;

	memset(&a, 0, sizeof(a));
	set_req(&a, req, NULL, 1);
	a.wdinfo.p2p_info.scan_op_ch_only = 1;
	a.wdinfo.p2p_info.operation_ch[0] = 6;
	a.wdinfo.p2p_info.operation_ch[1] = 11;
	a.wdinfo.p2p_info.operation_ch[2] = 0;

	{
		u8 set[] = { 6, 11 };
		RT_SCAN_TYPE t[] = { SCAN_ACTIVE, SCAN_ACTIVE };

		set_set(&a, set, t, 2);
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_PROCESS && ch == 6 && type == SCAN_ACTIVE && ss->channel_idx == 0,
		      "the first channel of the list is the step, and the index stays: ch %d idx %d", ch, ss->channel_idx);

		/* the step after it: the second channel, the index points at it, and the step stops there */
		ss->channel_idx = 1;
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_PROCESS && ch == 11 && ss->channel_idx == 1,
		      "the step at index 1 is the second channel: ch %d idx %d", ch, ss->channel_idx);
	}

	/* the set lost the first channel: the next one of the list is the step, the index moved to it */
	{
		u8 set[] = { 11 };
		RT_SCAN_TYPE t[] = { SCAN_ACTIVE };

		set_set(&a, set, t, 1);
		ss->channel_idx = 0;
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_PROCESS && ch == 11 && ss->channel_idx == 1,
		      "a channel the set lost is passed over: ch %d idx %d", ch, ss->channel_idx);
	}

	/* a set that scans the channel passively gives a passive step, whatever the list */
	{
		u8 set[] = { 6, 11 };
		RT_SCAN_TYPE t[] = { SCAN_PASSIVE, SCAN_ACTIVE };

		set_set(&a, set, t, 2);
		ss->channel_idx = 0;
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_PROCESS && ch == 6 && type == SCAN_PASSIVE, "a passive channel of the set: ch %d type %d", ch, type);
	}

	/* the social channels while the driver is in the find phase */
	memset(&a, 0, sizeof(a));
	set_req(&a, req, NULL, 1);
	a.wdinfo.findphase_social = 1;
	a.wdinfo.social_chan[0] = 1;
	a.wdinfo.social_chan[1] = 6;
	a.wdinfo.social_chan[2] = 11;
	a.wdinfo.social_chan[3] = 0;
	{
		u8 set[] = { 1, 6, 11 };
		RT_SCAN_TYPE t[] = { SCAN_ACTIVE, SCAN_ACTIVE, SCAN_ACTIVE };

		set_set(&a, set, t, 3);
		ss->channel_idx = 2;
		r = sitesurvey_pick_ch_behavior(&a, &ch, &type);
		CHECK(r == SCAN_PROCESS && ch == 11 && ss->channel_idx == 2, "the third social channel: ch %d idx %d", ch, ss->channel_idx);
	}
}

/* ---- a probe request on an active step only ---- */
static void test_probe(void)
{
	static _adapter a;
	struct ss_res *ss = &a.mlmeextpriv.sitesurvey_res;

	memset(&a, 0, sizeof(a));
	ss->scan_mode = SCAN_ACTIVE;
	ss->ssid_num = 1;
	ss->ssid[0].SsidLength = 4;

	probes = p2p_probes = 0;
	site_survey(&a, 6, SCAN_PASSIVE);
	CHECK(probes == 0 && p2p_probes == 0 && set_ch == 6,
	      "a passive step sends no probe request: %d, %d (P2P)", probes, p2p_probes);

	probes = p2p_probes = 0;
	site_survey(&a, 6, SCAN_ACTIVE);
	CHECK(probes > 0 && p2p_probes == 0, "an active step sends probe requests: %d", probes);

	probes = p2p_probes = 0;
	a.is_p2p_scan = 1;
	site_survey(&a, 6, SCAN_PASSIVE);
	CHECK(probes == 0 && p2p_probes == 0, "a passive step of a P2P scan sends no probe request: %d, %d", probes, p2p_probes);
	site_survey(&a, 6, SCAN_ACTIVE);
	CHECK(p2p_probes > 0, "an active step of a P2P scan sends P2P probe requests: %d", p2p_probes);

	warn_on_count = 0;
	site_survey(&a, 0, SCAN_ACTIVE);
	CHECK(warn_on_count == 1, "channel 0 is a warning");
}

/* ---- the result of a plan command that waits for the command thread ---- */
static void test_plan_cmd(void)
{
	static _adapter a;
	u8 r;

	memset(&a, 0, sizeof(a));

#define PLAN(flags, plan, sw) (hdl_calls = locked_calls = enqueues = waits = give_up_warns = 0, \
		_rtw_set_chplan_cmd(&a, (flags), (plan), NULL, (sw)))
#define WAIT(n, e, u) (wait_script[n].end = (e), wait_script[n].unqueued = (u))

	/* a thread that runs: the command is queued and waited for, the handler is not run here */
	thread_runs = true; enqueue_result = _SUCCESS; WAIT(0, RTW_CMD_WAIT_DONE, false);
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 0);
	CHECK(r == _SUCCESS && hdl_calls == 0 && locked_calls == 0 && enqueues == 1 && waits == 1,
	      "a command done by the thread: %d, handler run here %d, %d times queued", r, hdl_calls + locked_calls, enqueues);

	/* ended otherwise by the thread: not made, and not asked for again */
	WAIT(0, RTW_CMD_WAIT_REFUSED, false);
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 0);
	CHECK(r == _FAIL && locked_calls == 0 && enqueues == 1 && waits == 1, "a command that failed: %d, %d times queued", r, enqueues);

	/* queued without waiting for the thread: the result of queueing */
	r = PLAN(0, 1, 0);
	CHECK(r == _SUCCESS && enqueues == 1 && waits == 0 && locked_calls == 0, "a command queued, not waited for: %d, %d waits", r, waits);

	/* the queue refuses it (the thread ends): reported as not made, once */
	enqueue_result = _FAIL;
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 0);
	CHECK(r == _FAIL && enqueues == 1 && waits == 0 && locked_calls == 0, "a command refused at the queue: %d", r);
	enqueue_result = _SUCCESS;

	/* dropped by a stopping thread: asked for again; the thread has stopped, so it is made here, once */
	WAIT(0, RTW_CMD_WAIT_DROPPED, false);
	{
		/* the thread runs for the first ask, and not for the second */
		thread_runs = true;
		hdl_result = H2C_SUCCESS;
		hdl_calls = locked_calls = enqueues = waits = give_up_warns = 0;
		/* the shim flips the thread off once it is asked about it twice */
		thread_runs_asks_left = 1;
		r = _rtw_set_chplan_cmd(&a, RTW_CMDF_WAIT_ACK, 1, NULL, 0);
		CHECK(r == _SUCCESS && enqueues == 1 && waits == 1 && locked_calls == 1 && hdl_calls == 0,
		      "a command dropped by a stopping thread: %d, queued %d, made here %d times", r, enqueues, locked_calls);
		thread_runs_asks_left = -1;
	}

	/* taken back late: never queued again; the plan in force stays, and it is said */
	thread_runs = true;
	WAIT(0, RTW_CMD_WAIT_LATE, true);
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 0);
	CHECK(r == _FAIL && enqueues == 1 && waits == 1 && locked_calls == 0 && give_up_warns == 1,
	      "a command taken back late: %d, queued %d times, made here %d times, warned %d times", r, enqueues, locked_calls, give_up_warns);

	/* no thread: made here, under the mutex, never queued */
	thread_runs = false; hdl_result = H2C_SUCCESS;
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 0);
	CHECK(r == _SUCCESS && enqueues == 0 && locked_calls == 1 && hdl_calls == 0, "no thread: %d, queued %d, made here %d times", r, enqueues, locked_calls);

	hdl_result = 1;
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 0);
	CHECK(r == _FAIL && enqueues == 0 && locked_calls == 1, "no thread, the handler fails: %d", r);
	hdl_result = H2C_SUCCESS;

	/* an invalid plan and a refused software configuration never reach the queue or the handler */
	thread_runs = true;
	r = PLAN(RTW_CMDF_WAIT_ACK, 0x90, 0);
	CHECK(r == _FAIL && enqueues == 0 && locked_calls == 0 && hdl_calls == 0, "an invalid plan: %d", r);
	sw_disabled = 1;
	r = PLAN(RTW_CMDF_WAIT_ACK, 1, 1);
	CHECK(r == _FAIL && enqueues == 0 && locked_calls == 0, "a software configuration the chip refuses: %d", r);
	sw_disabled = 0;

	/* directly: the handler, here, and its result */
	hdl_calls = 0;
	r = _rtw_set_chplan_cmd(&a, RTW_CMDF_DIRECTLY, 1, NULL, 0);
	CHECK(r == _SUCCESS && hdl_calls == 1, "a command run directly: %d, %d", r, hdl_calls);
}

int main(void)
{
	test_request_steps();
	test_p2p_steps();
	test_probe();
	test_plan_cmd();
	printf("scan test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
