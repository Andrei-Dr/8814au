// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the debug commands of the "rrm" private ioctl (SIOCIWFIRSTPRIV +
 * 0x17, CONFIG_RTW_80211K builds), cut out of core/rtw_rm.c whole: from
 * rm_dbg_print(), the appender every reply goes through, to the end of
 * rm_dbg_cmd(), their entry.
 *
 * The handler hands rm_dbg_cmd() the block the ioctl declares (1024 bytes
 * both ways, the block the kernel allocates), with the command ended inside
 * its stated length (rtw_priv_set_str()); the reply is appended behind the
 * command in the same block. Here the block is a heap block of exactly that
 * size, so that ASan ends the run on a byte written or read past it. Every
 * command runs at every command length the block holds, with the stations
 * and measurements its reply lists: the reply is the command and what the
 * command appends to a short command, cut at the end of the block, and it
 * always ends inside the block.
 *
 * Built twice: with the commands (RM_SUPPORT_IWPRIV_DBG 1, as
 * include/rtw_rm_fsm.h sets it) and without them (0), where every command
 * gets one fixed reply.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef unsigned long _irqL;
typedef int _lock;

#ifndef RM_SUPPORT_IWPRIV_DBG
#define RM_SUPPORT_IWPRIV_DBG 1
#endif

#define __printf(a, b)	__attribute__((format(printf, a, b)))
#define _TRUE		1
#define _FALSE		0
#define _SUCCESS	1
#define _FAIL		0
#define ETH_ALEN	6
#define NUM_STA		64
#define MAC_FMT		"%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x)	((u8 *)(x))[0], ((u8 *)(x))[1], ((u8 *)(x))[2], ((u8 *)(x))[3], ((u8 *)(x))[4], ((u8 *)(x))[5]

/* the driver's list and lock primitives (osdep_service) */
typedef struct list_head {
	struct list_head *next, *prev;
} _list;
typedef struct {
	_list queue;
	_lock lock;
} _queue;
#define get_next(p)			((p)->next)
#define get_list_head(q)		(&(q)->queue)
#define rtw_end_of_queue_search(h, p)	((h) == (p))
#define LIST_CONTAINOR(p, t, m)		((t *)((char *)(p) - offsetof(t, m)))
#define _enter_critical_bh(l, i)	((void)(l), (void)(i))
#define _exit_critical_bh(l, i)		((void)(l), (void)(i))
#define _enter_critical(l, i)		((void)(l), (void)(i))
#define _exit_critical(l, i)		((void)(l), (void)(i))
typedef int ATOMIC_T;
#define ATOMIC_READ(p)			(*(p))

static void list_init(_list *l)
{
	l->next = l->prev = l;
}

static void list_add_tail(_list *n, _list *h)
{
	n->prev = h->prev;
	n->next = h;
	h->prev->next = n;
	h->prev = n;
}

static int _rtw_memcmp(const void *a, const void *b, u32 n)
{
	return memcmp(a, b, n) ? _FALSE : _TRUE;
}

/* unused by the commands now; kept so that a command freeing by hand still builds and is caught */
static __attribute__((unused)) void rtw_mfree(void *p, u32 n)
{
	(void)n;
	free(p);
}

/* include/rtw_rm_fsm.h, include/rtw_mlme_ext.h, include/ieee80211.h */
enum RM_STATE { RM_ST_IDLE, RM_ST_DO_MEAS, RM_ST_max };
enum { bcn_req = 5, ch_load_req = 3, noise_histo_req = 4 };
#define RM_MASTER			0x1
#define RM_ACT_RADIO_MEAS_REQ		0
#define RM_ACT_NB_REP_REQ		4
#define RM_ACT_LINK_MEAS_REQ		2
#define RTW_WLAN_CATEGORY_RADIO_MEAS	5
#define _MEAS_REQ_IE_			38

struct sta_info {
	u32 state;
	struct {
		u8 mac_addr[ETH_ALEN];
		u16 aid;
		u8 mac_id;
	} cmn;
	u8 rm_en_cap[5];
	_list hash_list;
};

struct rm_clock {
	ATOMIC_T counter;
};

struct rm_obj {
	u32 rmid;
	enum RM_STATE state;
	struct sta_info *psta;
	struct rm_clock *pclock;
	struct rm_clock clock;
	struct {
		u8 category, action_code, diag_token, m_token, e_id, m_type, rpt, ch_num, op_class;
	} q;
	struct {
		u8 rpt;
	} p;
	_list list;
	int queued;
};

struct sta_priv {
	_list sta_hash[NUM_STA];
	_lock sta_hash_lock;
};

struct rm_priv {
	_queue rm_queue;
	void *prm_sel;
};

struct mlme_ext_info {
	u8 dialogToken;
};

struct mlme_ext_priv {
	u8 cur_channel;
	struct mlme_ext_info mlmext_info;
};

typedef struct _ADAPTER {
	struct sta_priv stapriv;
	struct rm_priv rmpriv;
	struct mlme_ext_priv mlmeextpriv;
} _adapter;

static const char *rm_event_name(int evid)
{
	return evid & 1 ? "RM_EV_delay_timer_expire" : "RM_EV_state_in";
}

static const char *rm_state_name(enum RM_STATE state)
{
	return state == RM_ST_IDLE ? "RM_ST_IDLE" : "RM_ST_DO_MEAS";
}

static const char *rm_type_req_name(u8 meas_type)
{
	return meas_type == bcn_req ? "bcn_req" : "ch_load_req";
}

static u8 rm_get_oper_class_via_ch(u8 ch)
{
	return ch > 14 ? 115 : 81;
}

/* the measurements alive: each one allocated and not yet freed, its clock with it */
static int live_rm;

static struct rm_obj *rm_alloc_rmobj(_adapter *a)
{
	struct rm_obj *prm = calloc(1, sizeof(*prm));

	(void)a;
	if (prm) {
		prm->pclock = &prm->clock;
		list_init(&prm->list);
		live_rm++;
	}
	return prm;
}

static void rm_free_rmobj(struct rm_obj *prm)
{
	if (prm->queued) {
		prm->list.prev->next = prm->list.next;
		prm->list.next->prev = prm->list.prev;
	}
	live_rm--;
	free(prm);
}

static int rm_enqueue_rmobj(_adapter *a, struct rm_obj *prm, int to_head)
{
	(void)to_head;
	list_add_tail(&prm->list, &a->rmpriv.rm_queue.queue);
	prm->queued = 1;
	return _SUCCESS;
}

static struct rm_obj *rm_get_rmobj(_adapter *a, u32 rmid)
{
	_list *h = &a->rmpriv.rm_queue.queue, *p;

	for (p = h->next; p != h; p = p->next) {
		struct rm_obj *prm = LIST_CONTAINOR(p, struct rm_obj, list);

		if (prm->rmid == rmid)
			return prm;
	}
	return NULL;
}

static int rm_post_event(_adapter *a, u32 rmid, int evid)
{
	(void)a; (void)rmid; (void)evid;
	return _SUCCESS;
}

static int nb_reqs;

static u8 rm_add_nb_req(_adapter *a, struct sta_info *psta)
{
	(void)a; (void)psta;
	nb_reqs++;
	return _SUCCESS;
}

/* the cut: rm_dbg_print() to the end of rm_dbg_cmd() */
#include "rrm_dbg_extract.h"

/* the size the "rrm" private ioctl declares both ways (checked in the source) */
#define BLOCK 1024

static int checks;

static void fail(const char *what, const char *cmd, size_t len)
{
	fprintf(stderr, "FAIL %s: command \"%.20s...\" of %zu bytes\n", what, cmd, len);
	exit(1);
}

static _adapter adapter;
static struct sta_info stations[NUM_STA];

/* n stations, one per hash bucket in order; m measurements queued, one selected */
static void setup(int n, int m, int sel)
{
	int i;

	memset(&adapter, 0, sizeof(adapter));
	memset(stations, 0, sizeof(stations));
	adapter.mlmeextpriv.cur_channel = 36;
	for (i = 0; i < NUM_STA; i++)
		list_init(&adapter.stapriv.sta_hash[i]);
	list_init(&adapter.rmpriv.rm_queue.queue);
	for (i = 0; i < n; i++) {
		struct sta_info *psta = &stations[i];

		psta->state = 0x11 + i;
		psta->cmn.aid = (u16)(i + 1);
		psta->cmn.mac_id = (u8)i;
		memset(psta->cmn.mac_addr, 0xa0 + i, ETH_ALEN);
		memset(psta->rm_en_cap, 0x70 + i, sizeof(psta->rm_en_cap));
		list_add_tail(&psta->hash_list, &adapter.stapriv.sta_hash[i]);
	}
	for (i = 0; i < m + sel; i++) {
		struct rm_obj *prm = rm_alloc_rmobj(&adapter);

		if (!prm)
			fail("setup: out of memory", "", 0);
		prm->rmid = 0x10000u * (u32)(i + 1) + 0x100u * (u32)i + RM_MASTER;
		prm->psta = n ? &stations[i % n] : NULL;
		prm->q.action_code = i % 3 ? RM_ACT_RADIO_MEAS_REQ : RM_ACT_NB_REP_REQ;
		prm->q.m_type = bcn_req;
		prm->q.rpt = (u8)i;
		prm->clock.counter = 1000 * i;
		if (i < m)
			rm_enqueue_rmobj(&adapter, prm, _FALSE);
		else
			adapter.rmpriv.prm_sel = prm;
	}
}

static void teardown(void)
{
	_list *h = &adapter.rmpriv.rm_queue.queue;

	while (h->next != h)
		rm_free_rmobj(LIST_CONTAINOR(h->next, struct rm_obj, list));
	if (adapter.rmpriv.prm_sel)
		rm_free_rmobj(adapter.rmpriv.prm_sel);
	adapter.rmpriv.prm_sel = NULL;
	/* a command that dropped a measurement without freeing it */
	if (live_rm)
		fail("a measurement was dropped and not freed", "", 0);
}

/*
 * The command as the handler leaves it: the first len bytes of the block,
 * ended there; the bytes behind it are not zero. The reply is copied out
 * of the block, which must hold its terminator.
 */
static char reply[BLOCK];

static const char *run(const char *cmd, size_t len)
{
	char *b = malloc(BLOCK);

	if (!b)
		fail("out of memory", cmd, len);
	memset(b, 'Z', BLOCK);
	memcpy(b, cmd, len);
	b[len] = '\0';
	rm_dbg_cmd(&adapter, b);
	if (!memchr(b, '\0', BLOCK))
		fail("the reply does not end inside the block", cmd, len);
	strcpy(reply, b);
	free(b);
	checks++;
	return reply;
}

/* a command of len bytes: the verb, then padding the commands do not parse */
static char cmdbuf[BLOCK];

static const char *command(const char *verb, size_t len)
{
	size_t v = strlen(verb);

	memset(cmdbuf, 'x', len);
	memcpy(cmdbuf, verb, v < len ? v : len);
	if (len > v)
		cmdbuf[v] = ' ';
	cmdbuf[len] = '\0';
	return cmdbuf;
}

/*
 * What the command appends to its shortest form, behind every longer form:
 * the reply is the command and that, cut at the end of the block.
 */
static char tail[BLOCK];

static void sweep(const char *verb, int n, int m, int sel)
{
	size_t v = strlen(verb), len, want;
	const char *r;
	char *expect;

	setup(n, m, sel);
	r = run(verb, v);
	teardown();
	if (strncmp(r, verb, v) || strlen(r) == v)
		fail("a short command gets no reply", verb, v);
	if (strlen(r) == BLOCK - 1)
		fail("the reply to the short command fills the block (the sweep needs it whole)", verb, v);
	strcpy(tail, r + v);

	expect = malloc(2 * BLOCK);
	if (!expect)
		fail("out of memory", verb, v);
	for (len = v; len < BLOCK; len++) {
		const char *c = command(verb, len);

		snprintf(expect, 2 * BLOCK, "%s%s", c, tail);
		want = strlen(expect) < BLOCK - 1 ? strlen(expect) : BLOCK - 1;
		setup(n, m, sel);
		r = run(c, len);
		teardown();
		if (strlen(r) != want || memcmp(r, expect, want))
			fail("the reply is not the command and its reply cut at the block", c, len);
	}
	free(expect);
}

/* a reply longer than the block: it fills the block to its last byte, ended there */
static void fill(const char *verb, int n, int m, int sel, const char *starts)
{
	const char *r;

	setup(n, m, sel);
	r = run(verb, strlen(verb));
	teardown();
	if (strlen(r) != BLOCK - 1)
		fail("a reply longer than the block does not fill it", verb, strlen(verb));
	if (strncmp(r, starts, strlen(starts)))
		fail("a reply longer than the block does not start as the shorter one", verb, strlen(verb));
}

int main(void)
{
	char *head;

#if RM_SUPPORT_IWPRIV_DBG
	/* help: the commands and every event */
	sweep("help", 0, 0, 0);

	/* list_sta: up to 6 stations fit; 64 do not */
	sweep("list_sta", 0, 0, 0);
	sweep("list_sta", 1, 0, 0);
	sweep("list_sta", 6, 0, 0);
	setup(6, 0, 0);
	head = strdup(run("list_sta", 8));
	teardown();
	if (!head)
		fail("out of memory", "", 0);
	head[strlen(head) - 1] = '\0';	/* less the closing rule: 64 stations list more */
	strrchr(head, '\n')[1] = '\0';
	fill("list_sta", NUM_STA, 0, 0, head);
	free(head);

	/* list_meas: none, a few queued and one selected; then too many */
	sweep("list_meas", 0, 0, 0);
	sweep("list_meas", 2, 0, 1);
	sweep("list_meas", 4, 4, 1);
	fill("list_meas", 8, 40, 1, "list_meas\n");

	/* add_meas that activates: its own reply, then the activation's */
	sweep("add_meas act m=bcn aid=1", 2, 0, 0);
	sweep("add_meas act m=bcn aid=1", 2, 0, 1);
	sweep("add_meas m=nhm aid=2", 2, 0, 0);
	sweep("add_meas m=nb mac=zz:00", 2, 0, 0);

	/* activate, run_meas: the error replies and a posted event */
	sweep("activate", 2, 0, 0);
	sweep("activate", 2, 0, 1);
	sweep("run_meas", 2, 1, 0);
	sweep("run_meas rmid=10001 evid=3", 2, 1, 0);
	sweep("run_meas rmid=10001 evid=99", 2, 1, 0);
	sweep("run_meas rmid=77 evid=1", 2, 1, 0);

	/* del_meas: the selected measurement freed, clock and all; none selected */
	setup(2, 1, 1);
	run("del_meas", 8);
	if (adapter.rmpriv.prm_sel || live_rm != 1)
		fail("del_meas does not free the selected measurement alone", "del_meas", 8);
	teardown();
	sweep("del_meas", 2, 1, 1);
	sweep("del_meas", 2, 0, 0);

	/* nb: a neighbor request to the station, and no reply */
	setup(2, 0, 0);
	if (strcmp(run("nb aid=2", 8), "nb aid=2") || nb_reqs != 1)
		fail("nb does not request once without a reply", "nb aid=2", 8);
	teardown();
#else
	(void)head;
	(void)fill;
	sweep("help", 0, 0, 0);
	sweep("list_sta", 6, 0, 0);
#endif
	printf("rrm_dbg_test: %d commands, every reply ended inside the %d-byte block (RM_SUPPORT_IWPRIV_DBG %d)\n",
	       checks, BLOCK, RM_SUPPORT_IWPRIV_DBG);
	return 0;
}
