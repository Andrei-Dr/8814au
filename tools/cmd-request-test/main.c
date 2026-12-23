// SPDX-License-Identifier: GPL-2.0
/*
 * Work handed to the command thread, against a model of the thread:
 *   - the thread is the primary adapter's; it wakes once per count of its
 *     semaphore, runs the requests of rtw_cmd_request() (rtw_cmd_run_requests())
 *     and then its queue, the way rtw_cmd_thread() does;
 *   - the allocator fails on demand (fault injection), the command filter
 *     refuses while the hardware is down or the thread is stopped.
 * The functions under test are the module's (extract.h).
 *
 * The monitor FCS-error update (rtw_cfg80211_mon_crc_err_sync()) must reach
 * the thread whatever the allocator does, once per burst, from either
 * adapter.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shim.h"

static struct {
	bool fail;		/* every allocation fails */
	long live;		/* allocations not freed */
} mem;
static bool hw_up = true, thread_running = true;
static struct dvobj_priv dvobj;
static _adapter primary = { .dvobj = &dvobj, .adapter_type = PRIMARY_ADAPTER, .name = "primary" };
static _adapter second = { .dvobj = &dvobj, .adapter_type = VIRTUAL_ADAPTER, .name = "second" };

/* what the thread ran, in order */
static const char *ran[64];
static _adapter *ran_on[64];
static int nran;

void *rtw_zmalloc(u32 sz)
{
	void *p;

	if (mem.fail)
		return NULL;
	p = calloc(1, sz);
	if (p)
		mem.live++;
	return p;
}

void rtw_mfree(void *p, u32 sz)
{
	(void)sz;
	if (p)
		mem.live--;
	free(p);
}

void rtw_free_cmd_obj(struct cmd_obj *pcmd)
{
	if (pcmd->parmbuf)
		rtw_mfree(pcmd->parmbuf, pcmd->cmdsz);
	rtw_mfree(pcmd, sizeof(*pcmd));
}

/* the module's filter: the hardware is up and the thread of this cmd_priv runs */
int rtw_cmd_filter(struct cmd_priv *pcmdpriv, struct cmd_obj *cmd_obj)
{
	(void)cmd_obj;
	return hw_up && thread_running && pcmdpriv == &primary.cmdpriv ? _SUCCESS : _FAIL;
}

int _rtw_enqueue_cmd(_queue *queue, struct cmd_obj *obj, bool to_head)
{
	(void)to_head;
	obj->next = NULL;
	if (queue->tail)
		queue->tail->next = obj;
	else
		queue->head = obj;
	queue->tail = obj;
	return _SUCCESS;
}

void _rtw_up_sema(int *sema)
{
	(*sema)++;
}

void rtw_set_bit(int nr, unsigned long *addr)
{
	*addr |= 1UL << nr;
}

int rtw_test_and_clear_bit(int nr, unsigned long *addr)
{
	int was = !!(*addr & (1UL << nr));

	*addr &= ~(1UL << nr);
	return was;
}

static void record(const char *what, _adapter *adapter)
{
	if (nran < 64) {
		ran[nran] = what;
		ran_on[nran] = adapter;
	}
	nran++;
}

void rtw_hal_mon_crc_err_update(_adapter *adapter)
{
	record("update", adapter);
}

/* the second halves of the station frees whose grace period passed, every interface's (rtw_sta_mgt.c) */
void rtw_sta_reap_ripe(_adapter *padapter)
{
	record("reap", padapter);
}

/* the thread is running work now; a change of the RCR outside it is the race of R-4 */
static bool in_thread;
static int rcr_outside;
u8 null_addr[6];

bool rtw_is_hw_init_completed(_adapter *adapter)
{
	(void)adapter;
	return hw_up;
}

u8 rtw_hal_set_hwreg(_adapter *padapter, u8 variable, u8 *val)
{
	(void)val;
	if (variable == HW_VAR_OFF_RCR_AM)
		record("am_off", padapter);
	if (!in_thread)
		rcr_outside++;
	return _SUCCESS;
}

/* the mode the handler was given last */
static int opmode = -1;
static bool hdl_fails;

u8 setopmode_hdl(_adapter *padapter, u8 *pbuf)
{
	opmode = ((struct setopmode_parm *)pbuf)->mode;
	record("opmode", padapter);
	return hdl_fails ? 1 : H2C_SUCCESS;
}

void rtw_sctx_init(struct submit_ctx *sctx, int timeout_ms)
{
	(void)timeout_ms;
	sctx->status = RTW_SCTX_SUBMITTED;
}

int rtw_sctx_wait(struct submit_ctx *sctx, const char *msg)
{
	(void)sctx;
	(void)msg;
	return _SUCCESS;
}

/*
 * rtw_cmd_wait(): no thread runs while a caller waits here, so a queued
 * command is still in the queue when the wait ends: the driver takes it
 * back and the caller reports it as not done. No check reaches a wait yet.
 */
enum rtw_cmd_next rtw_cmd_wait(_adapter *adapter, struct cmd_obj *obj, struct submit_ctx *sctx, bool *taken_back)
{
	(void)adapter;
	(void)obj;
	rtw_sctx_wait(sctx, __func__);
	if (taken_back)
		*taken_back = true;
	return RTW_CMD_NOT_RUN;
}

#include "extract.h"

static struct cmd_obj *dequeue(struct cmd_priv *pcmdpriv)
{
	struct cmd_obj *c = pcmdpriv->cmd_queue.head;

	if (c) {
		pcmdpriv->cmd_queue.head = c->next;
		if (!c->next)
			pcmdpriv->cmd_queue.tail = NULL;
	}
	return c;
}

/* rtw_cmd_thread(): one wake per count of the semaphore; requests ahead of every command */
static void thread_runs(void)
{
	struct cmd_priv *pcmdpriv = &primary.cmdpriv;
	struct cmd_obj *c;

	if (!thread_running)
		return;
	in_thread = true;
	while (pcmdpriv->cmd_queue_sema > 0) {
		pcmdpriv->cmd_queue_sema--;
		for (;;) {
#ifdef HAVE_CMD_REQUEST
			rtw_cmd_run_requests(&primary, pcmdpriv);
#endif
			c = dequeue(pcmdpriv);
			if (!c)
				break;
			if (c->cmdcode == _RunInThreadCMD) {
				struct RunInThread_param *p = (struct RunInThread_param *)c->parmbuf;

				p->func(p->context);
			} else if (c->cmdcode == _SetOpMode_CMD_) {
				setopmode_hdl(c->padapter, c->parmbuf);
			}
			rtw_free_cmd_obj(c);
		}
	}
	in_thread = false;
}

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
		failures++; \
	} \
} while (0)

static void reset(void)
{
	memset(&primary.cmdpriv, 0, sizeof(primary.cmdpriv));
	memset(&second.cmdpriv, 0, sizeof(second.cmdpriv));
	primary.cmdpriv.padapter = &primary;
	second.cmdpriv.padapter = &second;
	mem.fail = false;
	hw_up = thread_running = true;
	nran = 0;
	rcr_outside = 0;
	primary.securitypriv.dot11PrivacyAlgrthm = second.securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
}

static int updates(void)
{
	int i, n = 0;

	for (i = 0; i < nran && i < 64; i++)
		n += !strcmp(ran[i], "update");
	return n;
}

static void probe_cmd(void *ctx)
{
	record("probe", ctx);
}

/* R-1: the allocator fails while the hardware is up; the update must still run */
static void case_allocation_fails(void)
{
	reset();
	mem.fail = true;
	rtw_cfg80211_mon_crc_err_sync(&primary);
	mem.fail = false;
	thread_runs();
	CHECK(updates() == 1, "with every allocation failing the update ran %d times, want once", updates());
}

/* a burst of requests before the thread runs makes one update */
static void case_burst(void)
{
	int i;

	reset();
	for (i = 0; i < 5; i++)
		rtw_cfg80211_mon_crc_err_sync(&primary);
	thread_runs();
	CHECK(updates() == 1, "five requests before the thread ran made %d updates, want 1", updates());
	thread_runs();
	rtw_cfg80211_mon_crc_err_sync(&primary);
	thread_runs();
	CHECK(updates() == 2, "a request after the run made %d updates in all, want 2", updates());
}

/* a request while the thread is stopped waits for it */
static void case_thread_stopped(void)
{
	reset();
	thread_running = false;
	rtw_cfg80211_mon_crc_err_sync(&primary);
	thread_runs();
	CHECK(updates() == 0, "the update ran with the thread stopped");
	thread_running = true;
	thread_runs();
	CHECK(updates() == 1, "the request made while the thread was stopped ran %d times when it started, want once",
	      updates());
}

/* the request runs ahead of a command queued after it */
static void case_order(void)
{
	reset();
	rtw_cfg80211_mon_crc_err_sync(&primary);
	rtw_run_in_thread_cmd(&primary, probe_cmd, &primary);
	thread_runs();
	CHECK(nran == 2 && !strcmp(ran[0], "update") && !strcmp(ran[1], "probe"),
	      "a request and a command after it ran as %s, %s", nran > 0 ? ran[0] : "-", nran > 1 ? ran[1] : "-");
}

/*
 * The reap of the station table's work: on the primary's thread, ahead of a
 * command queued after it, once for a burst, beside the other request, and
 * from an interface that has no thread of its own.
 */
static void case_sta_reap(void)
{
	int i, reaps = 0;

	reset();
	rtw_cmd_request(&primary, RTW_CMD_REQ_STA_REAP);
	rtw_cmd_request(&second, RTW_CMD_REQ_STA_REAP);
	rtw_cfg80211_mon_crc_err_sync(&primary);
	rtw_run_in_thread_cmd(&primary, probe_cmd, &primary);
	thread_runs();
	for (i = 0; i < nran && i < 64; i++)
		reaps += !strcmp(ran[i], "reap");
	CHECK(reaps == 1 && updates() == 1 && nran == 3 && !strcmp(ran[2], "probe"),
	      "two reap requests and an update before a command ran %d reaps and %d updates in %d runs", reaps, updates(), nran);
	for (i = 0; i < nran && i < 64; i++)
		if (!strcmp(ran[i], "reap"))
			CHECK(ran_on[i] == &primary, "the reap ran for another adapter than the primary");
	CHECK(primary.cmdpriv.requests == 0 && second.cmdpriv.requests == 0, "a request still set after the run");
}

#ifdef CONFIG_CONCURRENT_MODE
/* the second adapter's request reaches the primary's thread, and the update is for the device */
static void case_second_adapter(void)
{
	reset();
	mem.fail = true;
	rtw_cfg80211_mon_crc_err_sync(&second);
	mem.fail = false;
	CHECK(second.cmdpriv.requests == 0 && second.cmdpriv.cmd_queue_sema == 0,
	      "the second adapter's request stayed in its own cmd_priv, which has no thread");
	thread_runs();
	CHECK(updates() == 1, "the second adapter's request made %d updates, want 1", updates());
}
#endif

/*
 * R-1's restore path: the mode set that rtw_hal_init_opmode() runs in place
 * after every init must not depend on an allocation, or an interface in
 * monitor mode keeps the init's station filter
 */
static void case_direct_opmode(void)
{
	reset();
	opmode = -1;
	mem.fail = true;
	CHECK(rtw_setopmode_cmd(&primary, Ndis802_11Monitor, RTW_CMDF_DIRECTLY) == _SUCCESS,
	      "the direct mode set failed with the allocator failing");
	mem.fail = false;
	CHECK(opmode == Ndis802_11Monitor && nran == 1, "the direct mode set ran the handler %d times with mode %d", nran,
	      opmode);
	CHECK(primary.cmdpriv.cmd_queue_sema == 0, "the direct mode set queued a command");
	hdl_fails = true;
	CHECK(rtw_setopmode_cmd(&primary, Ndis802_11Monitor, RTW_CMDF_DIRECTLY) == _FAIL,
	      "the direct mode set reported success for a handler that failed");
	hdl_fails = false;

	/* the queued one is as it was: it runs in the thread, and fails honestly when it cannot allocate */
	reset();
	opmode = -1;
	CHECK(rtw_setopmode_cmd(&primary, Ndis802_11Infrastructure, 0) == _SUCCESS, "the queued mode set failed");
	CHECK(nran == 0, "the queued mode set ran in the caller");
	thread_runs();
	CHECK(opmode == Ndis802_11Infrastructure && nran == 1, "the queued mode set ran %d times with mode %d", nran, opmode);
	reset();
	mem.fail = true;
	CHECK(rtw_setopmode_cmd(&primary, Ndis802_11Infrastructure, RTW_CMDF_WAIT_ACK) == _FAIL,
	      "a queued mode set that could not allocate reported success");
	mem.fail = false;
}

/*
 * R-4: the clear of RCR_AM in a WPA connect (cfg80211 and wext) runs in the
 * command thread, with the monitor update and every other change of the
 * RCR, ahead of the join the connect queues after it
 */
static void am_case(int (*tail)(_adapter *), const char *which, _adapter *a)
{
	static const u32 algs[] = { _TKIP_, _TKIP_WTMIC_, _AES_ };
	unsigned int i;
	int ret;

	for (i = 0; i < 3; i++) {
		reset();
		a->securitypriv.dot11PrivacyAlgrthm = algs[i];
		rtw_cfg80211_mon_crc_err_sync(a);
		ret = tail(a);
		rtw_run_in_thread_cmd(a, probe_cmd, a);	/* the join the connect queues next */
		CHECK(ret == 0, "%s %s: the request failed (%d)", which, a->name, ret);
		CHECK(rcr_outside == 0, "%s %s: RCR_AM cleared in the caller's thread", which, a->name);
		thread_runs();
		CHECK(nran == 3 && !strcmp(ran[0], "update") && !strcmp(ran[1], "am_off") && ran_on[1] == a
		      && !strcmp(ran[2], "probe"),
		      "%s %s (cipher %u): the thread ran %d items: %s, %s, %s", which, a->name, algs[i], nran,
		      nran > 0 ? ran[0] : "-", nran > 1 ? ran[1] : "-", nran > 2 ? ran[2] : "-");
		CHECK(rcr_outside == 0, "%s %s: a change of the RCR outside the thread", which, a->name);
	}

	/* an open or WEP connect keeps multicast */
	reset();
	a->securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	CHECK(tail(a) == 0, "%s: a WEP request failed", which);
	thread_runs();
	CHECK(nran == 0, "%s: a WEP connect cleared RCR_AM", which);

	/* the command cannot be queued: the request fails instead of leaving multicast on unasked */
	reset();
	a->securitypriv.dot11PrivacyAlgrthm = _AES_;
	mem.fail = true;
	ret = tail(a);
	mem.fail = false;
	CHECK(ret == -ENOMEM, "%s: a clear that could not be queued returned %d, want -ENOMEM", which, ret);
	CHECK(rcr_outside == 0, "%s: a clear that could not be queued ran in the caller's thread", which);

	/* the hardware is down (IPS): no filter to change, the request goes on */
	reset();
	a->securitypriv.dot11PrivacyAlgrthm = _AES_;
	hw_up = false;
	ret = tail(a);
	hw_up = true;
	CHECK(ret == 0 && rcr_outside == 0, "%s: with the hardware down the request returned %d", which, ret);
}

static void case_rcr_am(void)
{
	am_case(am_tail_cfg, "rtw_cfg80211_set_wpa_ie", &primary);
	am_case(am_tail_wext, "rtw_set_wpa_ie", &primary);
#ifdef CONFIG_CONCURRENT_MODE
	am_case(am_tail_cfg, "rtw_cfg80211_set_wpa_ie", &second);
	am_case(am_tail_wext, "rtw_set_wpa_ie", &second);
#endif
}

int main(void)
{
	dvobj.padapters[0] = &primary;
	dvobj.padapters[1] = &second;

	case_allocation_fails();
	case_burst();
	case_thread_stopped();
	case_order();
	case_sta_reap();
	case_direct_opmode();
	case_rcr_am();
#ifdef CONFIG_CONCURRENT_MODE
	case_second_adapter();
#endif

	/* nothing the queue took is left behind */
	reset();
	thread_runs();
	CHECK(mem.live == 0, "%ld allocations left", mem.live);

	if (failures) {
		printf("cmd-request-test: %d failures\n", failures);
		return 1;
	}
#ifdef CONFIG_CONCURRENT_MODE
	printf("cmd-request-test: every case passes (CONFIG_CONCURRENT_MODE)\n");
#else
	printf("cmd-request-test: every case passes\n");
#endif
	return 0;
}
