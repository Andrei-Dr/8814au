// SPDX-License-Identifier: GPL-2.0
/*
 * Host test: a scan abort ends a survey whatever its dwell.
 *
 * The driver's own functions, cut out of their files (the Makefile):
 *
 *   _rtw_wait_scan_done() and its five entry points   the abort, the wait
 *   scan_abort_hdl()                                  the survey sees the abort
 *   survey_timer_hdl()                                timer -> one survey command
 *   rtw_sitesurvey_cmd()                              a survey is asked for
 *
 * run against a clock of 1 ms ticks, the survey's timer, the scan timeout
 * timer and the command queue. The survey's state machine and its end are a
 * model of sitesurvey_cmd_hdl() and rtw_surveydone_event_callback(), reduced
 * to what an abort meets: a step counts its channel, asks scan_abort_hdl()
 * first as the channel pick does, and arms the survey timer for the dwell; the
 * end clears _FW_UNDER_SURVEY and answers the request with what the abort
 * handler left (scan_aborted). Steps and the end run on the command thread: a
 * caller that is the command thread itself sees none of them while it waits.
 */
#include <stdio.h>

#include "shim.h"

#define N_CH 5
#define EVT_SURVEY_DONE 2
#define QMAX 16

static _adapter adapter;
static u32 now;
static bool on_cmd_thread;	/* the caller is the command thread: nothing is taken off the queue meanwhile */
static struct cmd_obj *queue[QMAX];
static int qlen;
static int starts, visits, indications, answers, answered_alive, last_aborted;
static bool request_pending;
static void (*mid_step)(_adapter *a);	/* runs once inside a step, after its abort check and before it arms the timer */
static int checks, failed;

#define CHECK(name, cond) \
	do { checks++; if (!(cond)) { failed++; printf("FAIL: %s: %s (line %d)\n", scenario, name, __LINE__); } } while (0)
static const char *scenario;

void sim_set_timer(_timer *t, u32 ms)
{
	t->armed = true;
	t->at = now + ms;
}

void sim_set_timer_pending(_timer *t, u32 ms)
{
	if (t->armed)
		t->at = now + ms;
}

systime rtw_get_current_time(void) { return now; }
u32 rtw_get_passing_time_ms(systime start) { return now - start; }
void rtw_free_network_queue(_adapter *a, u8 all) { (void)a; (void)all; }
void rtw_led_control(_adapter *a, int action) { (void)a; (void)action; }

u32 rtw_scan_timeout_decision(_adapter *a, u16 duration)
{
	struct ss_res *ss = &a->mlmeextpriv.sitesurvey_res;

	ss->scan_timeout_ms = (u32)(duration ? duration : SURVEY_TO) * N_CH + 2000;
	return ss->scan_timeout_ms;
}

u8 rtw_enqueue_cmd(struct cmd_priv *p, struct cmd_obj *cmd)
{
	(void)p;
	if (qlen == QMAX)
		abort();
	queue[qlen++] = cmd;
	return _SUCCESS;
}

/* cfg80211 holds one request: only a pending one is answered, once */
void rtw_indicate_scan_done(_adapter *a, bool aborted)
{
	indications++;
	if (!request_pending)
		return;
	request_pending = false;
	answers++;
	last_aborted = aborted;
	if (a->mlmeextpriv.scan_state != SCAN_DISABLE)
		answered_alive++;
}

#include "wait_extract.h"
#include "hdl_extract.h"
#include "cmd_extract.h"

static void model_survey_step(_adapter *a, struct sitesurvey_parm *parm)
{
	struct mlme_ext_priv *e = &a->mlmeextpriv;
	struct ss_res *ss = &e->sitesurvey_res;
	struct cmd_obj *evt;

	if (e->scan_state == SCAN_PROCESS)
		ss->channel_idx++;
	if (e->scan_state == SCAN_DISABLE) {
		/* a command that meets no survey starts one, on whatever parameters it carries */
		starts++;
		ss->channel_idx = 0;
		ss->ch_num = N_CH;
		ss->duration = parm->duration;
		e->scan_state = SCAN_PROCESS;
	}

	scan_abort_hdl(a);

	if (ss->channel_idx >= ss->ch_num) {
		e->scan_state = SCAN_DISABLE;
		evt = calloc(1, sizeof(*evt));
		evt->cmdcode = EVT_SURVEY_DONE;
		rtw_enqueue_cmd(&a->cmdpriv, evt);
		return;
	}

	visits++;
	if (mid_step) {
		void (*hook)(_adapter *) = mid_step;

		mid_step = NULL;
		hook(a);
	}
	set_survey_timer(e, ss->duration ? ss->duration : SURVEY_TO);
	/* as the SCAN_PROCESS arm of sitesurvey_cmd_hdl() does after it arms the dwell */
	if (e->scan_abort)
		kick_survey_timer(e);
}

static void model_survey_done(_adapter *a)
{
	struct mlme_ext_priv *e = &a->mlmeextpriv;
	bool aborted;

	_clr_fwstate_(&a->mlmepriv, _FW_UNDER_SURVEY);
	a->mlmepriv.scan_to_timer.armed = false;
	aborted = e->scan_aborted;
	e->scan_aborted = _FALSE;
	rtw_indicate_scan_done(a, aborted);
}

/* the scan timeout: the state is cleared and the request answered; the state machine is not stopped */
static void model_scan_timeout(_adapter *a)
{
	_clr_fwstate_(&a->mlmepriv, _FW_UNDER_SURVEY);
	rtw_indicate_scan_done(a, _TRUE);
}

static void drain(void)
{
	while (qlen) {
		struct cmd_obj *cmd = queue[0];

		memmove(queue, queue + 1, sizeof(queue[0]) * (size_t)--qlen);
		if (cmd->cmdcode == _SiteSurvey_CMD_)
			model_survey_step(&adapter, (struct sitesurvey_parm *)cmd->parmbuf);
		else
			model_survey_done(&adapter);
		free(cmd->parmbuf);
		free(cmd);
	}
}

static void tick(void)
{
	now++;
	if (adapter.mlmeextpriv.survey_timer.armed && adapter.mlmeextpriv.survey_timer.at <= now) {
		adapter.mlmeextpriv.survey_timer.armed = false;
		survey_timer_hdl(&adapter);
	}
	if (adapter.mlmepriv.scan_to_timer.armed && adapter.mlmepriv.scan_to_timer.at <= now) {
		adapter.mlmepriv.scan_to_timer.armed = false;
		model_scan_timeout(&adapter);
	}
	if (!on_cmd_thread)
		drain();
}

static void advance(int ms)
{
	while (ms-- > 0)
		tick();
}

void rtw_msleep_os(int ms) { advance(ms); }

static void drop_queue(void)
{
	while (qlen) {
		free(queue[--qlen]->parmbuf);
		free(queue[qlen]);
	}
}

static void reset(const char *name)
{
	drop_queue();
	memset(&adapter, 0, sizeof(adapter));
	now = 1000;
	on_cmd_thread = false;
	starts = visits = indications = answers = answered_alive = last_aborted = 0;
	request_pending = false;
	mid_step = NULL;
	scenario = name;
}

static void start_survey(u16 dwell)
{
	struct sitesurvey_parm parm = { .duration = dwell };

	request_pending = true;
	if (rtw_sitesurvey_cmd(&adapter, &parm) != _SUCCESS)
		abort();
	if (!on_cmd_thread)
		drain();
}

static bool under_survey(void) { return check_fwstate(&adapter.mlmepriv, _FW_UNDER_SURVEY); }

static void abort_no_wait_hook(_adapter *a) { rtw_scan_abort_no_wait(a); }

int main(void)
{
	struct mlme_ext_priv *e = &adapter.mlmeextpriv;
	u32 pass;

	reset("abort in a 100 ms dwell");
	start_survey(0);
	advance(30);
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("the wait ends inside its 200 ms", pass <= 200);
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("no channel after the abort", visits == 1);
	CHECK("the request is answered once", answers == 1);
	CHECK("the answer is complete, as without a named dwell it always was", !last_aborted);
	CHECK("the flag is down", !e->scan_abort);

	reset("abort without a wait in a 100 ms dwell");
	start_survey(0);
	advance(30);
	rtw_scan_abort_no_wait(&adapter);
	advance(2);
	CHECK("ended, answered once, complete", !under_survey() && answers == 1 && indications == 1 && !last_aborted);

	reset("abort by the command thread in a 100 ms dwell");
	start_survey(0);
	advance(30);
	on_cmd_thread = true;
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("the wait runs out", pass >= 200 && under_survey());
	CHECK("not answered before the survey ends", answers == 0 && indications == 0);
	on_cmd_thread = false;
	drain();
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("answered once, aborted, as a wait that ran out always was", answers == 1 && indications == 1 && last_aborted);
	CHECK("no channel after the abort", visits == 1);
	start_survey(0);
	advance(SURVEY_TO * N_CH + 50);
	CHECK("the next survey is answered complete", answers == 2 && !last_aborted && visits == 1 + N_CH);

	reset("abort in a 5000 ms dwell");
	start_survey(5000);
	advance(1000);
	CHECK("one channel so far", visits == 1 && under_survey());
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("the survey ends within one turn of the wait", pass <= 40);
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("no channel after the abort", visits == 1);
	CHECK("the request is answered once", answers == 1 && indications == 1);
	CHECK("the answer is aborted", last_aborted);
	CHECK("not answered while the survey ran", answered_alive == 0);
	CHECK("the flag is down", !e->scan_abort);
	advance(20000);
	CHECK("nothing runs on after it", visits == 1 && starts == 1 && answers == 1);

	reset("abort without a wait in a 5000 ms dwell");
	start_survey(5000);
	advance(1000);
	rtw_scan_abort_no_wait(&adapter);
	advance(2);
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("answered once, aborted", answers == 1 && last_aborted && answered_alive == 0);
	CHECK("no channel after the abort", visits == 1);

	reset("abort by the command thread in a 5000 ms dwell");
	start_survey(5000);
	advance(1000);
	on_cmd_thread = true;
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("the wait runs out: the survey cannot move meanwhile", pass >= 200 && under_survey());
	CHECK("not answered before the survey ends", answers == 0 && indications == 0);
	CHECK("the flag stays up for the survey to see", e->scan_abort);
	CHECK("one step waits on the queue, none added", qlen == 1);
	on_cmd_thread = false;
	drain();
	CHECK("the survey ends with the next command", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("answered once, aborted", answers == 1 && last_aborted && answered_alive == 0);
	CHECK("no channel after the abort", visits == 1);
	advance(20000);
	CHECK("nothing runs on after it", visits == 1 && starts == 1 && answers == 1);

	reset("a wait that aborts nothing leaves an abort alone");
	start_survey(5000);
	advance(1000);
	on_cmd_thread = true;
	rtw_scan_abort_no_wait(&adapter);
	e->sitesurvey_res.scan_timeout_ms = 60;
	rtw_scan_wait_completed(&adapter);
	CHECK("the flag is still up", e->scan_abort);
	on_cmd_thread = false;
	drain();
	advance(2);
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("answered once, aborted", answers == 1 && last_aborted);
	CHECK("no channel after the abort", visits == 1);

	reset("abort that lands inside a step");
	mid_step = abort_no_wait_hook;
	start_survey(5000);
	CHECK("the step armed its dwell after the abort", e->survey_timer.armed && under_survey());
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("the survey ends within two turns of the wait", pass <= 60);
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("answered once, aborted", answers == 1 && last_aborted && answered_alive == 0);
	advance(20000);
	CHECK("no second survey", starts == 1 && visits == 1);

	reset("abort without a wait that lands inside a step");
	mid_step = abort_no_wait_hook;
	start_survey(5000);
	advance(2);
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	CHECK("answered once, aborted", answers == 1 && last_aborted && answered_alive == 0);
	advance(20000);
	CHECK("no second survey", starts == 1 && visits == 1);

	reset("a long wait does not cut the survey after the one it aborted");
	start_survey(5000);
	advance(1000);
	on_cmd_thread = true;
	rtw_scan_abort_no_wait(&adapter);
	advance(1);
	on_cmd_thread = false;
	drain();
	CHECK("the first survey has ended", !under_survey() && answers == 1);
	start_survey(5000);
	pass = rtw_scan_abort_timeout(&adapter, 0);
	CHECK("that abort ended the second at once or left its flag", pass <= 20);

	reset("abort after the timer has queued the step");
	start_survey(5000);
	advance(4999);
	on_cmd_thread = true;
	advance(1);
	CHECK("the step is on the queue", qlen == 1 && !e->survey_timer.armed);
	rtw_scan_abort_no_wait(&adapter);
	advance(5);
	CHECK("no step is added", qlen == 1);
	on_cmd_thread = false;
	drain();
	CHECK("the survey has ended", !under_survey() && e->scan_state == SCAN_DISABLE);
	advance(20000);
	CHECK("no second survey", starts == 1 && visits == 1 && answers == 1);

	reset("abort on a device that cannot run");
	start_survey(5000);
	advance(1000);
	adapter.cannot_run = true;
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("no wait", pass == 0);
	CHECK("answered at once, aborted: nothing else would", answers == 1 && last_aborted);
	CHECK("the flag is down", !e->scan_abort);

	reset("abort with no survey");
	pass = rtw_scan_abort_timeout(&adapter, 200);
	CHECK("no wait, no answer, flag down", pass == 0 && indications == 0 && !e->scan_abort);

	reset("the survey after an aborted one");
	start_survey(5000);
	advance(1000);
	rtw_scan_abort_timeout(&adapter, 200);
	start_survey(0);
	advance(SURVEY_TO * N_CH + 50);
	CHECK("every channel is visited", visits == 1 + N_CH);
	CHECK("answered complete", answers == 2 && !last_aborted && !under_survey());

	reset("an abort whose survey was ended without its state machine");
	start_survey(5000);
	advance(1000);
	on_cmd_thread = true;
	rtw_scan_abort_timeout(&adapter, 200);
	/* as a suspend does: the state cleared, the request answered, timers and queue stopped */
	_clr_fwstate_(&adapter.mlmepriv, _FW_UNDER_SURVEY);
	rtw_indicate_scan_done(&adapter, _TRUE);
	drop_queue();
	e->survey_timer.armed = false;
	adapter.mlmepriv.scan_to_timer.armed = false;
	e->scan_state = SCAN_DISABLE;
	on_cmd_thread = false;
	start_survey(0);
	advance(SURVEY_TO * N_CH + 50);
	CHECK("the next survey visits every channel", visits == 1 + N_CH);
	CHECK("answered complete", answers == 2 && !last_aborted && !under_survey());

	drop_queue();
	printf("scan-abort-test: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
