/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the cut-out abort, wait, timer and request functions need of the driver
 * to compile on the host (main.c): the types and calls they name. The functions
 * themselves are cut out of core/rtw_mlme.c, core/rtw_mlme_ext.c and
 * core/rtw_cmd.c whole (see the Makefile), not copied.
 *
 * Configuration: none of CONFIG_P2P, CONFIG_LPS, CONFIG_P2P_PS. They add
 * branches that do not change when an abort ends a survey.
 * CONFIG_CONCURRENT_MODE is the second build of the Makefile: an interface
 * whose request rides a buddy's survey.
 */
#ifndef SCAN_ABORT_SHIM_H
#define SCAN_ABORT_SHIM_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef u32 systime;
typedef int _irqL;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define inline
#define RTW_INFO(...) ((void)0)

#define _FW_UNDER_SURVEY 0x0800
#define SURVEY_TO 100
#define LED_CTL_SITE_SURVEY 1

enum { SCAN_DISABLE = 0, SCAN_START, SCAN_PROCESS, SCAN_COMPLETE };

/* a timer of the host clock: armed or not, and when it fires */
typedef struct {
	bool armed;
	u32 at;
} _timer;

struct sitesurvey_parm {
	int scan_mode;
	u16 duration;
};

struct cmd_obj {
	int cmdcode;
	u8 *parmbuf;
};

struct cmd_priv { int unused; };

struct ss_res {
	int channel_idx;
	int ch_num;
	u16 duration;
	u32 scan_timeout_ms;
};

/* the lock is a count of its holders: one at most (main.c) */
struct mlme_priv {
	u32 fw_state;
	int lock;
#ifdef CONFIG_CONCURRENT_MODE
	u8 scanning_via_buddy_intf;	/* its request rides a buddy's survey: under survey, with none of its own */
#endif
	int scan_mode;
	systime scan_start_time;
	_timer scan_to_timer;
};

struct mlme_ext_priv {
	u8 scan_abort;
	/* the survey was ended by an abort: what its end answers the request with */
	u8 scan_aborted;
	u32 survey_seq;
	int scan_state;
	struct ss_res sitesurvey_res;
	_timer survey_timer;
};

typedef struct _ADAPTER {
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct cmd_priv cmdpriv;
	void *pnetdev;
	void *cmdThread;
	bool cannot_run;
} _adapter;

/* one adapter, the primary; the task that runs is the command thread or it is not */
#define GET_PRIMARY_ADAPTER(a) (a)
void *sim_current(void);
#define current sim_current()

/*
 * The two tests the abort's wait makes are where another CPU gets in: each is
 * a point at which main.c lets one act, when this one holds no lock.
 */
bool sim_cannot_run(_adapter *a);
bool sim_check_fwstate(struct mlme_priv *m, u32 s);
#define RTW_CANNOT_RUN(a) sim_cannot_run(a)
#define check_fwstate(m, s) sim_check_fwstate((m), (s))
void sim_lock(int *l);
void sim_unlock(int *l);
#define _enter_critical_bh(l, irql) do { (void)(irql); sim_lock(l); } while (0)
#define _exit_critical_bh(l, irql) do { (void)(irql); sim_unlock(l); } while (0)
#define set_fwstate(m, s) ((m)->fw_state |= (s))
#define _clr_fwstate_(m, s) ((m)->fw_state &= ~(u32)(s))
#define mlmeext_scan_state(e) ((e)->scan_state)
#define rtw_warn_on(x) ((void)(x))
#define rtw_zmalloc(sz) calloc(1, (sz))
#define rtw_mfree(p, sz) free(p)
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))

#define _SiteSurvey_CMD_ 1
#define GEN_CMD_CODE(cmd) cmd ## _CMD_
#define init_h2fwcmd_w_parm_no_rsp(pcmd, pparm, code) \
	do { (pcmd)->parmbuf = (u8 *)(pparm); (pcmd)->cmdcode = (code); } while (0)

void sim_set_timer(_timer *t, u32 ms);
void sim_set_timer_pending(_timer *t, u32 ms);

/* as include/rtw_mlme_ext.h and include/rtw_mlme.h have them, on the host timer */
#define set_survey_timer(mlmeext, ms) sim_set_timer(&(mlmeext)->survey_timer, (ms))
/* moves an armed timer only: the kernel's mod_timer_pending() */
#define kick_survey_timer(mlmeext) sim_set_timer_pending(&(mlmeext)->survey_timer, 0)
#define mlme_set_scan_to_timer(mlme, ms) sim_set_timer(&(mlme)->scan_to_timer, (ms))

systime rtw_get_current_time(void);
u32 rtw_get_passing_time_ms(systime start);
void rtw_msleep_os(int ms);
void rtw_indicate_scan_done(_adapter *padapter, bool aborted);
u8 rtw_enqueue_cmd(struct cmd_priv *pcmdpriv, struct cmd_obj *cmd);
void rtw_free_network_queue(_adapter *padapter, u8 isfreeall);
u32 rtw_scan_timeout_decision(_adapter *padapter, u16 duration);
void rtw_led_control(_adapter *padapter, int action);

#endif
