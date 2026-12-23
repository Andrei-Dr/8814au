// SPDX-License-Identifier: GPL-2.0
/*
 * The end of a station's link, as the command thread runs it: the disconnect
 * step (disconnect_hdl() from ../../core/rtw_mlme_ext.c) and the release of
 * the link's resources (free_assoc_resources_hdl() and rtw_disassoc_cmd()
 * from ../../core/rtw_cmd.c), with what says "a station is associated"
 * (is_client_associated_to_ap() from ../../core/rtw_wlan_util.c), compiled as
 * they are (assoc_end_extract.h) over
 * a model of the state they read. What they call is written to a trace, and
 * every case wants one trace exactly.
 *
 * A deauthentication to the AP is protected with what the AP's station entry
 * holds; sent with no entry it leaves in the clear, and an AP with
 * management frame protection drops it. The release frees that entry. So
 * the old link's deauthentication leaves while the entry is there, and the
 * MLME state says "associated" no longer than the entry lives: a later join
 * that still read "associated" would send that frame with no entry. The
 * disconnect command queued ahead of the release normally sees to both; it
 * may never run (taken back from a late command thread, or not allocated).
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned int u32;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define ETH_ALEN 6
#define H2C_SUCCESS 0

#define WIFI_FW_NULL_STATE 0x00
#define WIFI_FW_STATION_STATE 0x01
#define WIFI_FW_AP_STATE 0x02
#define WIFI_FW_ADHOC_STATE 0x03
#define WIFI_FW_ASSOC_SUCCESS 0x00004000

#define WLAN_REASON_DEAUTH_LEAVING 3
#define HW_VAR_BCN_FUNC 1

#define RTW_CMDF_DIRECTLY 0x01
#define RTW_CMDF_WAIT_ACK 0x02
#define _DisConnect_CMD_ 7

/* as the default build has them */
#define CONFIG_DFS 1

typedef struct {
	u8 MacAddress[ETH_ALEN];
} WLAN_BSSID_EX;

struct mlme_ext_info {
	u32 state;
	WLAN_BSSID_EX network;
};

struct mlme_ext_priv {
	struct mlme_ext_info mlmext_info;
};

struct rf_ctl_t {
	bool radar_detected;
	u8 csa_ch;
};

struct cmd_priv {
	int queued;
};

struct submit_ctx {
	int ms;
};

struct cmd_obj {
	struct submit_ctx *sctx;
	u8 *parm;
};

struct disconnect_parm {
	u32 deauth_timeout_ms;
};

typedef struct _ADAPTER {
	struct mlme_ext_priv mlmeextpriv;
	struct rf_ctl_t rfctl;
	struct cmd_priv cmdpriv;
	bool ap_entry;	/* the AP's station entry is in the table */
} _adapter;

enum rtw_cmd_next { RTW_CMD_MADE, RTW_CMD_NOT_MADE, RTW_CMD_NOT_RUN };

#define adapter_to_rfctl(adapter) (&(adapter)->rfctl)
#define IS_RADAR_DETECTED(rfctl) ((rfctl)->radar_detected)

/* --- the trace ------------------------------------------------------------ */

static char trace[512];
static int allocs, alloc_fails_from, live_allocs;

static void rec(const char *what)
{
	if (strlen(trace) + strlen(what) + 2 >= sizeof(trace))
		abort();
	if (trace[0])
		strcat(trace, " ");
	strcat(trace, what);
}

/* --- what the functions call --------------------------------------------- */

static void *rtw_zmalloc(u32 sz)
{
	if (alloc_fails_from >= 0 && allocs++ >= alloc_fails_from)
		return NULL;
	if (alloc_fails_from < 0)
		allocs++;
	live_allocs++;
	return calloc(1, sz);
}

static void rtw_mfree(u8 *p, u32 sz)
{
	live_allocs--;
	free(p);
}

static int issue_deauth_ex(_adapter *padapter, u8 *da, unsigned short reason, int try_cnt, int wait_ms)
{
	char what[64];

	snprintf(what, sizeof(what), "deauth(%s,%dx%d)", padapter->ap_entry ? "entry" : "NO ENTRY", try_cnt, wait_ms);
	rec(what);
	return _SUCCESS;
}

/* whether the radio is on the operating channel (core/rtw_xmit.c): a case sets it away */
static bool radio_away;
bool rtw_radio_on_oper_ch(_adapter *padapter)
{
	return radio_away ? _FALSE : _TRUE;
}

static void rtw_hal_set_hwreg(_adapter *padapter, u8 variable, u8 *val)
{
	rec("bcn_off");
}

static void rtw_mlmeext_disconnect(_adapter *padapter)
{
	rec("mlmeext");
	padapter->mlmeextpriv.mlmext_info.state = WIFI_FW_NULL_STATE;
}

static void rtw_free_uc_swdec_pending_queue(_adapter *padapter)
{
	rec("swdec");
}

static void rtw_sta_mstatus_report(_adapter *padapter)
{
	rec("rpt");
}

static void rtw_free_assoc_resources(_adapter *padapter, u8 lock_scanned_queue)
{
	rec("free");
	padapter->ap_entry = false;
}

static void init_h2fwcmd_w_parm_no_rsp(struct cmd_obj *cmd, void *parm, int code)
{
	cmd->parm = parm;
}

static void rtw_sctx_init(struct submit_ctx *sctx, int ms)
{
	sctx->ms = ms;
}

/* the queue keeps the command; the test frees it, as the thread would */
static struct cmd_obj *queued_cmd;

static u8 rtw_enqueue_cmd(struct cmd_priv *cmdpriv, struct cmd_obj *cmd)
{
	rec("queued");
	queued_cmd = cmd;
	return _SUCCESS;
}

/*
 * The command thread is late: the wait takes the command back out of the
 * queue and frees it, and it never runs (rtw_cmd_wait()).
 */
static bool thread_late;

static enum rtw_cmd_next rtw_cmd_wait(_adapter *adapter, struct cmd_obj *obj, struct submit_ctx *sctx, bool *taken_back)
{
	if (thread_late) {
		rec("taken_back");
		if (obj != queued_cmd)
			abort();
		rtw_mfree(obj->parm, sizeof(struct disconnect_parm));
		rtw_mfree((u8 *)obj, sizeof(*obj));
		queued_cmd = NULL;
		return RTW_CMD_NOT_RUN;
	}
	rec("wait");
	return RTW_CMD_MADE;
}

int is_client_associated_to_ap(_adapter *padapter);
u8 disconnect_hdl(_adapter *padapter, unsigned char *pbuf);

#include "assoc_end_extract.h"

/* --- the cases ------------------------------------------------------------ */

static _adapter ad;
static int failed;

static void setup(u32 state, bool ap_entry)
{
	memset(&ad, 0, sizeof(ad));
	ad.mlmeextpriv.mlmext_info.state = state;
	ad.ap_entry = ap_entry;
	trace[0] = 0;
	allocs = 0;
	alloc_fails_from = -1;
	live_allocs = 0;
	queued_cmd = NULL;
	thread_late = false;
	radio_away = false;
}

static void want(const char *name, const char *trace_wanted, u32 state_wanted)
{
	if (queued_cmd) {
		rtw_mfree(queued_cmd->parm, sizeof(struct disconnect_parm));
		rtw_mfree((u8 *)queued_cmd, sizeof(*queued_cmd));
		queued_cmd = NULL;
	}
	if (strcmp(trace, trace_wanted) || ad.mlmeextpriv.mlmext_info.state != state_wanted || live_allocs) {
		printf("FAIL %s\n     want \"%s\" state 0x%x\n     got  \"%s\" state 0x%x%s\n", name, trace_wanted,
		       state_wanted, trace, ad.mlmeextpriv.mlmext_info.state, live_allocs ? " (an allocation leaked)" : "");
		failed++;
	} else
		printf("ok   %s\n", name);
}

#define LINKED (WIFI_FW_STATION_STATE | WIFI_FW_ASSOC_SUCCESS)
#define DISCONNECT "mlmeext swdec rpt"

int main(void)
{
	u8 res;

	/* the release, in its turn on the command thread */
	setup(WIFI_FW_NULL_STATE, true);
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: behind a disconnect that ran, only the release", "free", WIFI_FW_NULL_STATE);

	setup(LINKED, true);
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: behind a disconnect that never ran, the deauthentication leaves while the AP's entry is there",
	     "deauth(entry,1x100) " DISCONNECT " free", WIFI_FW_NULL_STATE);

	setup(LINKED, true);
	ad.rfctl.csa_ch = 100;
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: with a channel switch pending nothing is sent, and the association still ends", DISCONNECT " free",
	     WIFI_FW_NULL_STATE);

	setup(LINKED, true);
	ad.rfctl.radar_detected = true;
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: with radar detected nothing is sent, and the association still ends", DISCONNECT " free",
	     WIFI_FW_NULL_STATE);

	setup(LINKED, true);
	radio_away = true;
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: with the radio away from the operating channel nothing is sent, and the association still ends",
	     DISCONNECT " free", WIFI_FW_NULL_STATE);

	setup(WIFI_FW_AP_STATE | WIFI_FW_ASSOC_SUCCESS, false);
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: an AP's state is not a station's link, only the release", "free",
	     WIFI_FW_AP_STATE | WIFI_FW_ASSOC_SUCCESS);

	setup(WIFI_FW_ADHOC_STATE | WIFI_FW_ASSOC_SUCCESS, false);
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: an IBSS's state is not a station's link, only the release", "free",
	     WIFI_FW_ADHOC_STATE | WIFI_FW_ASSOC_SUCCESS);

	setup(WIFI_FW_STATION_STATE, true);
	free_assoc_resources_hdl(&ad, _TRUE);
	want("release: a station that is not associated, only the release", "free", WIFI_FW_STATION_STATE);

	/* the disconnect run where it is asked for */
	setup(LINKED, true);
	res = rtw_disassoc_cmd(&ad, 500, RTW_CMDF_DIRECTLY);
	want("direct disconnect: runs with the caller's timeout", "deauth(entry,5x100) " DISCONNECT, WIFI_FW_NULL_STATE);
	if (res != _SUCCESS || allocs)
		printf("FAIL direct disconnect: result %u, %d allocation(s)\n", res, allocs), failed++;

	setup(LINKED, true);
	radio_away = true;
	res = rtw_disassoc_cmd(&ad, 500, RTW_CMDF_DIRECTLY);
	want("direct disconnect: with the radio away from the operating channel nothing is sent, the link still ends",
	     DISCONNECT, WIFI_FW_NULL_STATE);
	if (res != _SUCCESS)
		printf("FAIL direct disconnect away: result %u\n", res), failed++;

	setup(LINKED, true);
	alloc_fails_from = 0;
	res = rtw_disassoc_cmd(&ad, 500, RTW_CMDF_DIRECTLY);
	want("direct disconnect: runs with no memory to be had", "deauth(entry,5x100) " DISCONNECT, WIFI_FW_NULL_STATE);
	if (res != _SUCCESS)
		printf("FAIL direct disconnect: failed with no memory to be had\n"), failed++;

	/* the disconnect queued */
	setup(LINKED, true);
	res = rtw_disassoc_cmd(&ad, 500, 0);
	want("queued disconnect: queued, nothing run here", "queued", LINKED);
	if (res != _SUCCESS)
		printf("FAIL queued disconnect: result %u\n", res), failed++;

	setup(LINKED, true);
	res = rtw_disassoc_cmd(&ad, 500, RTW_CMDF_WAIT_ACK);
	want("queued disconnect: waited for when asked to", "queued wait", LINKED);
	if (res != _SUCCESS)
		printf("FAIL queued disconnect: waited, result %u\n", res), failed++;

	/* a disconnect waited for (cfg80211's), with the command thread more than the wait late */
	setup(LINKED, true);
	thread_late = true;
	res = rtw_disassoc_cmd(&ad, 500, RTW_CMDF_WAIT_ACK);
	if (res != _FAIL)
		printf("FAIL queued disconnect: taken back, result %u\n", res), failed++;
	if (ad.mlmeextpriv.mlmext_info.state != LINKED || !ad.ap_entry)
		printf("FAIL queued disconnect: taken back, yet something of the link ended\n"), failed++;
	free_assoc_resources_hdl(&ad, _TRUE);
	want("queued disconnect: taken back from a late command thread, the release behind it ends the association",
	     "queued taken_back deauth(entry,1x100) " DISCONNECT " free", WIFI_FW_NULL_STATE);

	setup(LINKED, true);
	alloc_fails_from = 0;
	res = rtw_disassoc_cmd(&ad, 500, 0);
	if (res != _FAIL)
		printf("FAIL queued disconnect: no parameter, result %u\n", res), failed++;
	free_assoc_resources_hdl(&ad, _TRUE);
	want("queued disconnect: with no memory for it, the release behind it ends the association",
	     "deauth(entry,1x100) " DISCONNECT " free", WIFI_FW_NULL_STATE);

	setup(LINKED, true);
	alloc_fails_from = 1;
	res = rtw_disassoc_cmd(&ad, 500, 0);
	if (res != _FAIL)
		printf("FAIL queued disconnect: no command object, result %u\n", res), failed++;
	free_assoc_resources_hdl(&ad, _TRUE);
	want("queued disconnect: with no memory for its command, the release behind it ends the association",
	     "deauth(entry,1x100) " DISCONNECT " free", WIFI_FW_NULL_STATE);

	if (failed) {
		printf("%d case(s) failed\n", failed);
		return 1;
	}
	printf("all cases passed\n");
	return 0;
}
