// SPDX-License-Identifier: GPL-2.0
/*
 * The steps of the adapter's software init that allocate, each run until one
 * of its allocations fails: _rtw_init_cmd_priv(), _rtw_init_evt_priv(),
 * _rtw_init_recv_priv() with usb_init_recv_priv(), _rtw_init_xmit_priv(),
 * _rtw_init_sta_priv(), rtw_init_bcmc_stainfo() (its station from the table
 * counts as an allocation), rtw_init_pwrctrl_priv() (its workqueue), and the
 * buffer functions they call, cut out of the driver's own source files
 * (steps_extract.h), against stand-ins for the types and an allocator that
 * counts.
 *
 * A step that goes on without an allocation it needs is an error: it
 * succeeds only when the allocations that failed are optional ones.
 * Who gets _FAIL from a step frees nothing of it (rtw_init_drv_sw()), so
 * the step has to take back what it allocated itself, and only that: the
 * adapter of a virtual interface starts as a byte copy of the primary's,
 * and what the step has not written yet is still the primary's.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef int sint;
typedef unsigned int uint;
typedef uintptr_t SIZE_PTR;

#define _SUCCESS 1
#define _FAIL 0
#define _TRUE 1
#define _FALSE 0
#define GFP_KERNEL 0

/* the build the module has: USB, the skb receive path with preallocated skbs; and the interrupt endpoint, for its two allocations */
#define CONFIG_USB_HCI
#define PLATFORM_LINUX
#define CONFIG_NEW_SIGNAL_STAT_PROCESS
#define CONFIG_PREALLOC_RECV_SKB
#define CONFIG_USB_INTERRUPT_IN_PIPE
/* and the station table of an access point, with the MAC address lists (include/sta_info.h) */
#define CONFIG_AP_MODE
#define CONFIG_RTW_MACADDR_ACL 1
#define CONFIG_RTW_PRE_LINK_STA 0
#define RTW_ACL_PERIOD_NUM 2
/* and the queue of C2H events, on by default (include/rtw_cmd.h) */
#define CONFIG_C2H_WK
#define C2H_QUEUE_MAX_LEN 10
/* and the build that makes the power control's own workqueue, with a second interface (include/drv_conf.h) */
#define CONFIG_RESUME_IN_WORKQUEUE
#define CONFIG_CONCURRENT_MODE

/* small pools: every allocation is failed in turn */
#define NR_XMITFRAME 4
#define NR_XMITBUFF 3
#define NR_XMIT_EXTBUFF 2
#define CMDBUF_MAX 2
#define NR_RECVFRAME 4
#define NR_RECVBUFF 3
#define NR_PREALLOC_RECV_SKB 2
#define HWXMIT_ENTRY 5
#define NUM_STA 4
#define MACID_NUM 8

#define MAX_XMITBUF_SZ 64
#define XMIT_EXTBUF_SHARE_SZ 48
/* one frame's room in such a buffer, no more than the buffer (include/rtw_xmit.h) */
#define XMIT_EXTBUF_ALLOC_SZ 32
#define MAX_CMDBUF_SZ 32
#define XMITBUF_ALIGN_SZ 8
#define MAX_RECVBUF_SZ 64
#define RECVBUFF_ALIGN_SZ 8
#define RXFRAME_ALIGN_SZ 8
#define MAX_CMDSZ 40
#define CMDBUFF_ALIGN_SZ 8
#define MAX_RSPSZ 24
#define MAX_FRAG_THRESHOLD 2346
#define NULL_FRAMETAG 0
#define XMITBUF_DATA 0
#define XMITBUF_MGNT 1
#define XMITBUF_CMD 2
#define XMIT_VO_QUEUE 0
#define RTW_MON_AGG_CLOSED 0

#define N_BYTE_ALIGMENT(v, a) ((((v) + (a) - 1) / (a)) * (a))
/* as include/basic_types.h and include/sta_info.h */
#define MEM_ALIGNMENT_OFFSET (sizeof(SIZE_PTR))
#define MEM_ALIGNMENT_PADDING (sizeof(SIZE_PTR) - 1)
#define AID_BMP_LEN(max_aid) ((max_aid + 1) / 8 + (((max_aid + 1) % 8) ? 1 : 0))
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			printf("FAIL: "); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while (0)

/*
 * The allocator. Every block is on record with its size, its kind (memory,
 * URB, skb) and its owner: the primary adapter that is set up, or the
 * adapter whose init is made to fail. A free of a block that is not on
 * record, that is the other owner's, or with another size than it was
 * allocated with counts as an error and frees nothing.
 */
enum { PRIMARY = 1, OTHER = 2 };

struct blk {
	void *p;
	size_t sz;
	int kind, owner;
};

static struct blk blks[256];
static unsigned int nblk;
static int owner;
static unsigned long alloc_no, fail_from, fail_once, bad_frees;

static void *t_alloc(size_t sz, int kind)
{
	void *p;

	alloc_no++;
	if ((fail_from && alloc_no >= fail_from) || alloc_no == fail_once)
		return NULL;
	if (nblk == sizeof(blks) / sizeof(blks[0])) {
		printf("the table of allocations is full\n");
		exit(2);
	}
	p = calloc(1, sz ? sz : 1);
	if (!p)
		exit(2);
	blks[nblk++] = (struct blk){ p, sz, kind, owner };
	return p;
}

static void t_free(void *p, size_t sz, int kind)
{
	unsigned int i;

	if (!p)
		return;
	for (i = 0; i < nblk; i++) {
		if (blks[i].p != p)
			continue;
		if (blks[i].owner != owner || blks[i].kind != kind || (kind == 'm' && blks[i].sz != sz)) {
			bad_frees++;
			return;
		}
		free(p);
		blks[i] = blks[--nblk];
		return;
	}
	bad_frees++;
}

static unsigned long live(int who)
{
	unsigned long n = 0;
	unsigned int i;

	for (i = 0; i < nblk; i++)
		n += blks[i].owner == who;
	return n;
}

static void release(int who)
{
	unsigned int i = 0;

	while (i < nblk) {
		if (blks[i].owner == who) {
			free(blks[i].p);
			blks[i] = blks[--nblk];
		} else {
			i++;
		}
	}
}

#define rtw_zvmalloc(sz) ((u8 *)t_alloc((sz), 'm'))
#define rtw_zmalloc(sz) t_alloc((sz), 'm')
#define rtw_vmfree(p, sz) t_free((p), (sz), 'm')
#define rtw_mfree(p, sz) t_free((p), (sz), 'm')
#define usb_alloc_urb(n, gfp) t_alloc(1, 'u')
#define usb_free_urb(u) t_free((u), 0, 'u')
#define rtw_skb_alloc(sz) ((struct sk_buff *)t_alloc(sizeof(struct sk_buff), 's'))
#define rtw_skb_free(s) t_free((s), 0, 's')
/* as os_dep/osdep_service.c: the ring and its slots in one block */
#define rtw_cbuf_alloc(n) ((struct rtw_cbuf *)t_alloc(sizeof(struct rtw_cbuf) + sizeof(void *) * (n), 'm'))
#define _init_workitem(w, fn, ctx) ((void)(w))

/* the rest of the kernel and of the driver: nothing these steps are judged by */
#define RTW_INFO(...) ((void)0)
#define _rtw_spinlock_init(l) ((void)(l))
#define _rtw_init_sema(s, v) ((void)(s))
#define _rtw_mutex_init(m) ((void)(m))
#define ATOMIC_SET(a, v) (*(a) = (v))
#define rtw_msleep_os(ms) ((void)0)
#define tasklet_init(t, fn, arg) ((void)(t))
#define skb_queue_head_init(q) ((void)(q))
#define skb_queue_tail(q, s) ((void)(q))
#define skb_reserve(s, n) ((void)(s))
#define rtw_init_timer(t, a, fn, ctx) ((void)(t))
#define rtw_set_signal_stat_timer(r) ((void)(r))
#define rtw_os_recv_resource_init(r, a) ((void)(r))
#define rtw_os_recv_resource_alloc(a, f) ((void)(f))
#define rtw_init_xmit_block(a) ((void)(a))
#define rtw_hal_init_xmit_priv(a) ((void)(a))

typedef struct list_head {
	struct list_head *next, *prev;
} _list;

typedef struct {
	_list queue;
	int lock;
} _queue;

static void _rtw_init_listhead(_list *l)
{
	l->next = l->prev = l;
}

static void rtw_list_insert_tail(_list *n, _list *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}

#define _rtw_init_queue(q) _rtw_init_listhead(&(q)->queue)

typedef struct adapter _adapter;

struct sk_buff {
	void *dev;
	unsigned char *data;
};

struct rtw_cbuf {
	u32 write, read, size;
};

struct evt_priv {
	int event_seq, c2h_wk;
	u32 evt_done_cnt;
	u8 c2h_wk_alive;
	struct rtw_cbuf *c2h_queue;
};

struct cmd_priv {
	int cmd_queue_sema, start_cmdthread_sema, sctx_mutex, c2h_pending, hiq_chk_pending;
	_queue cmd_queue;
	u8 cmd_seq;
	u8 *cmd_buf, *cmd_allocated_buf, *rsp_buf, *rsp_allocated_buf;
	u32 cmd_issued_cnt, cmd_done_cnt, rsp_cnt;
};

struct xmit_buf {
	_list list;
	_adapter *padapter;
	void *priv_data;
	u8 *pallocated_buf, *pbuf;
	void *pxmit_urb[8];
	u16 buf_tag, flags;
	u32 alloc_sz;
};

struct xmit_frame {
	_list list;
	_adapter *padapter;
	void *pkt, *pxmitbuf;
	u8 *buf_addr;
	int frame_tag;
	u8 ext_tag;
};

struct hw_xmit {
	int accnt;
};

struct xmit_priv {
	int lock, lock_sctx, mon_agg_lock, xmit_sema, tx_retevt, mon_agg_over;
	void *mon_agg_first;
	int mon_agg_open, mon_agg_inflight, mon_ext_inflight, mon_pend;
	_adapter *adapter;
	_queue be_pending, bk_pending, vi_pending, vo_pending, bm_pending;
	_queue free_xmit_queue, free_xmitbuf_queue, pending_xmitbuf_queue;
	_queue free_xframe_ext_queue, free_xmit_extbuf_queue;
	u8 *pallocated_frame_buf, *pxmit_frame_buf;
	u8 *pallocated_xmitbuf, *pxmitbuf;
	u8 *xframe_ext_alloc_addr, *xframe_ext;
	u8 *pallocated_xmit_extbuf, *pxmit_extbuf;
	uint free_xmitframe_cnt, free_xmitbuf_cnt, free_xframe_ext_cnt, free_xmit_extbuf_cnt, frag_len;
	u32 mgnt_frame_room;
	struct xmit_buf pcmd_xmitbuf[CMDBUF_MAX];
	struct hw_xmit *hwxmits;
	u8 hwxmit_entry;
	u8 wmm_para_seq[4];
	int txirp_cnt, beq_cnt, bkq_cnt, viq_cnt, voq_cnt;
	int tx_frag_drop;	/* ATOMIC_T in the driver; ATOMIC_SET here is a plain store */
	int tx_inject_req_ignored;
	int tx_urb_err_transient, tx_urb_err_stall;	/* ATOMIC_T in the driver */
	unsigned int tx_urb_err_last;
};

struct recv_buf {
	_list list;
	int recvbuf_lock;
	u32 alloc_sz, ref_cnt, transfer_len, len;
	_adapter *adapter;
	u8 irp_pending;
	void *purb;
	struct sk_buff *pskb;
	u8 *pallocated_buf, *pbuf, *pdata, *phead, *ptail, *pend;
};

union recv_frame {
	union {
		_list list;
		struct {
			_list list;
			uint len;
			_adapter *adapter;
		} hdr;
	} u;
};

struct recv_priv {
	int lock, recv_tasklet, allrxreturnevt, signal_stat_timer, rx_pending_cnt;
	int free_recv_skb_queue, rx_skb_queue;
	_queue free_recv_queue, recv_pending_queue, uc_swdec_pending_queue;
	_queue free_recv_buf_queue, recv_buf_pending_queue;
	_adapter *adapter;
	uint free_recvframe_cnt, free_recv_buf_queue_cnt, signal_stat_sampling_interval;
	u16 sink_udpport, pre_rtp_rxseq, cur_rtp_rxseq;
	u8 store_law_data_flag;
	u8 *pallocated_frame_buf, *precv_frame_buf;
	u8 *pallocated_recv_buf, *precv_buf;
	void *int_in_urb;
	u8 *int_in_buf;
};

struct tx_servq {
	int qcnt;
};

struct sta_info {
	_list list;
	int lock;
	struct {
		struct tx_servq be_q;
	} sta_xmitpriv;
};

typedef u8 NDIS_802_11_MAC_ADDRESS[6];

struct sta_priv {
	_adapter *padapter;
	u8 *pallocated_stainfo_buf, *pstainfo_buf;
	_queue free_sta_queue, sleep_q, wakeup_q;
	_list sta_hash[NUM_STA], asoc_list, auth_list;
	int sta_hash_lock, asoc_list_lock, auth_list_lock;
	int asoc_sta_count, asoc_list_cnt, auth_list_cnt;
	u32 adhoc_expire_to, auth_to, assoc_to, expire_to;
	struct sta_info **sta_aid;
	u16 max_aid, rr_aid, started_aid;
	u8 aid_bmp_len;
	u8 *sta_dz_bitmap, *tim_bitmap;
	int max_num_sta;
	struct sta_info *bcmc_entry;
	/* the frees' second halves: set up before anything can fail, allocate nothing */
	_list sta_retired, sta_ripe;
	int sta_reap_work;
	u8 sta_reap_stopped;
};

struct macid_ctl_t {
	u8 num;
};

/* the fields rtw_init_pwrctrl_priv() sets in this build; it is the device object's in the driver */
struct pwrctrl_priv {
	int lock, check_32k_lock, pwr_state_check_timer, resume_work;
	int rf_pwrstate, ips_enter_cnts, ips_leave_cnts, lps_enter_cnts, lps_leave_cnts, bips_processing;
	int ips_mode, ips_mode_req, lps_level, pwr_state_check_interval, pwr_state_check_cnts;
	int bInSuspend, bkeepfwalive, LpsIdleCount, power_mgnt, bLeisurePs, bFwCurrentInPSMode;
	int rpwm, cpwm, pwr_mode, smart_ps, bcn_ant_mode, dtim, tog, rpwm_retry;
	int wowlan_mode, wowlan_ap_mode, wowlan_p2p_mode, wowlan_in_resume, wowlan_last_wake_reason;
	unsigned long ips_deny_time, lps_deny_time;
	void *rtw_workqueue;
};

struct registry_priv {
	int ips_mode, lps_level, mp_mode, power_mgnt, smart_ps;
};

struct adapter {
	struct cmd_priv cmdpriv;
	struct evt_priv evtpriv;
	struct xmit_priv xmitpriv;
	struct recv_priv recvpriv;
	struct sta_priv stapriv;
	struct pwrctrl_priv pwrctl;
	struct registry_priv registrypriv;
	u8 virtual_iface;
	u8 iface_id;
	void *pnetdev;
};
typedef _adapter *PADAPTER;

/* the device object, as far as the station table's init reads it: the live tables by interface */
static struct { u8 sta_tables; } t_dvobj;
#define adapter_to_dvobj(a) (&t_dvobj)
#define BIT(x) (1U << (x))

/* the station table's helpers: none of them allocates */
static struct macid_ctl_t t_macid_ctl = { MACID_NUM };
#define adapter_to_macidctl(a) (&t_macid_ctl)
#define get_list_head(q) (&(q)->queue)
#define _rtw_init_stainfo(psta) ((void)(psta))
#define rtw_stainfo_setup_deferred(a, psta) ((void)(psta))
#define rtw_macaddr_acl_init(a, period) ((void)(a))
#define rtw_set_rx_chk_limit(a, limit) ((void)(a))

/* a station taken from the table, which can run out: an allocation that can fail, kept by the table (sta_pool.c has the table) */
static struct sta_info *rtw_alloc_stainfo_entry(struct sta_priv *pstapriv, const u8 *hwaddr, bool bcmc)
{
	(void)pstapriv;
	(void)hwaddr;
	(void)bcmc;
	return (struct sta_info *)t_alloc(sizeof(struct sta_info), 'm');
}

/* the group entry started over: never on the init, whose table has none yet */
static void rtw_bcmc_sta_restart(_adapter *padapter, struct sta_info *psta)
{
	(void)padapter;
	(void)psta;
	CHECK(0, "the init started over a group entry it never took");
}

/* the power control's helpers: none of them allocates but the workqueue */
#define adapter_to_pwrctl(a) (&(a)->pwrctl)
#define is_primary_adapter(a) (!(a)->virtual_iface)
#define _init_pwrlock(l) ((void)(l))
#define rtw_get_current_time() 0UL
#define rf_on 0
#define RTW_PWR_STATE_CHK_INTERVAL 2000
#define PS_MODE_ACTIVE 0
#define PS_STATE_S4 4
#define create_singlethread_workqueue(name) t_alloc(1, 'w')

int rtw_os_xmit_resource_alloc(_adapter *padapter, struct xmit_buf *pxmitbuf, u32 alloc_sz, u8 flag);
void rtw_os_xmit_resource_free(_adapter *padapter, struct xmit_buf *pxmitbuf, u32 free_sz, u8 flag);
int rtw_os_recvbuf_resource_alloc(_adapter *padapter, struct recv_buf *precvbuf);
int rtw_os_recvbuf_resource_free(_adapter *padapter, struct recv_buf *precvbuf);
int usb_init_recv_priv(_adapter *padapter, u16 ini_in_buf_sz);
sint _rtw_init_cmd_priv(struct cmd_priv *pcmdpriv);
sint _rtw_init_evt_priv(struct evt_priv *pevtpriv);
sint _rtw_init_recv_priv(struct recv_priv *precvpriv, _adapter *padapter);
s32 _rtw_init_xmit_priv(struct xmit_priv *pxmitpriv, _adapter *padapter);
u32 _rtw_init_sta_priv(struct sta_priv *pstapriv);
u32 rtw_init_bcmc_stainfo(_adapter *padapter);
u8 rtw_init_pwrctrl_priv(PADAPTER padapter);

static s32 rtw_hal_init_recv_priv(_adapter *padapter)
{
	return usb_init_recv_priv(padapter, 60);
}

/* as the driver's: the table is allocated, and the caller is told nothing */
static void rtw_alloc_hwxmits(_adapter *padapter)
{
	padapter->xmitpriv.hwxmit_entry = HWXMIT_ENTRY;
	padapter->xmitpriv.hwxmits = (struct hw_xmit *)t_alloc(HWXMIT_ENTRY * sizeof(struct hw_xmit), 'm');
}

static void rtw_init_hwxmits(struct hw_xmit *phwxmit, sint entry)
{
	sint i;

	for (i = 0; i < entry; i++, phwxmit++)
		phwxmit->accnt = 0;
}

#include "steps_extract.h"

static int step_cmd(_adapter *a)
{
	return _rtw_init_cmd_priv(&a->cmdpriv);
}

static int step_evt(_adapter *a)
{
	return _rtw_init_evt_priv(&a->evtpriv);
}

static int step_recv(_adapter *a)
{
	return _rtw_init_recv_priv(&a->recvpriv, a);
}

static int step_xmit(_adapter *a)
{
	return _rtw_init_xmit_priv(&a->xmitpriv, a);
}

static int step_sta(_adapter *a)
{
	return _rtw_init_sta_priv(&a->stapriv);
}

static int step_bcmc(_adapter *a)
{
	return rtw_init_bcmc_stainfo(a);
}

static int step_pwr(_adapter *a)
{
	return rtw_init_pwrctrl_priv(a);
}

/* a queue that lists nothing: empty, or never set up by the step (still zero) */
static int empty(const _queue *q)
{
	return !q->queue.next || (q->queue.next == &q->queue && q->queue.prev == &q->queue);
}

/* after a failed init of an adapter of its own: no pointer to a block that went back, no queue that lists one */
static int clean_cmd(const _adapter *a)
{
	return !a->cmdpriv.cmd_allocated_buf && !a->cmdpriv.cmd_buf && !a->cmdpriv.rsp_allocated_buf;
}

static int clean_evt(const _adapter *a)
{
	return !a->evtpriv.c2h_queue;
}

static int clean_recv(const _adapter *a)
{
	const struct recv_priv *r = &a->recvpriv;

	return !r->pallocated_frame_buf && !r->precv_frame_buf && !r->pallocated_recv_buf && !r->precv_buf
		&& !r->int_in_urb && !r->int_in_buf && empty(&r->free_recv_queue);
}

static int clean_xmit(const _adapter *a)
{
	const struct xmit_priv *x = &a->xmitpriv;

	return !x->pallocated_frame_buf && !x->pxmit_frame_buf && !x->pallocated_xmitbuf && !x->pxmitbuf
		&& !x->xframe_ext_alloc_addr && !x->xframe_ext && !x->pallocated_xmit_extbuf && !x->pxmit_extbuf
		&& !x->hwxmits && empty(&x->free_xmit_queue) && empty(&x->free_xmitbuf_queue)
		&& empty(&x->free_xframe_ext_queue) && empty(&x->free_xmit_extbuf_queue);
}

/* the station table's blocks, on either adapter: none of them is left set, the primary's included */
static int no_sta_blocks(const _adapter *a)
{
	const struct sta_priv *s = &a->stapriv;

	return !s->pallocated_stainfo_buf && !s->pstainfo_buf && !s->sta_aid && !s->sta_dz_bitmap && !s->tim_bitmap;
}

static int clean_sta(const _adapter *a)
{
	return no_sta_blocks(a) && empty(&a->stapriv.free_sta_queue);
}

/* the broadcast station that could not be had leaves nothing behind but the failure */
static int clean_bcmc(const _adapter *a)
{
	(void)a;
	return 1;
}

static int clean_pwr(const _adapter *a)
{
	return !a->pwrctl.rtw_workqueue;
}

/*
 * The power control is the device object's, set up by the primary adapter
 * alone: on a second interface the step does nothing and succeeds.
 */
static void test_sta_copy_bcmc(void)
{
	static _adapter prim, vir;
	static struct sta_info bcmc;

	release(PRIMARY);
	memset(&prim, 0, sizeof(prim));
	owner = PRIMARY;
	alloc_no = fail_from = fail_once = 0;
	t_dvobj.sta_tables = 0;
	CHECK(step_sta(&prim) == _SUCCESS, "_rtw_init_sta_priv (primary) fails");
	CHECK(t_dvobj.sta_tables == BIT(0), "_rtw_init_sta_priv (primary): the live tables are %#x", t_dvobj.sta_tables);
	prim.stapriv.bcmc_entry = &bcmc;
	memcpy(&vir, &prim, sizeof(vir));
	vir.iface_id = 1;
	owner = OTHER;
	CHECK(step_sta(&vir) == _SUCCESS && vir.stapriv.bcmc_entry == NULL,
	      "_rtw_init_sta_priv (virtual copy): the primary's broadcast station left on record");
	CHECK(t_dvobj.sta_tables == (BIT(0) | BIT(1)) && vir.stapriv.sta_retired.next == &vir.stapriv.sta_retired &&
	      vir.stapriv.sta_ripe.next == &vir.stapriv.sta_ripe,
	      "_rtw_init_sta_priv (virtual copy): the live tables %#x, or its lists still the primary's", t_dvobj.sta_tables);
	release(OTHER);
	release(PRIMARY);
}

static void test_pwr_virtual(void)
{
	static _adapter vir;

	memset(&vir, 0, sizeof(vir));
	vir.virtual_iface = 1;
	owner = OTHER;
	alloc_no = fail_from = fail_once = 0;
	CHECK(rtw_init_pwrctrl_priv(&vir) == _SUCCESS && alloc_no == 0 && vir.pwrctl.tog == 0,
	      "rtw_init_pwrctrl_priv (second interface): result, %lu allocations, or the power control set up", alloc_no);
	release(OTHER);
}

/*
 * One step. First on a primary adapter, whole: that many allocations, of
 * which the last `optional` may fail without failing the step (the
 * preallocated receive skbs). Then on an adapter of its own (zeroed) and on
 * a virtual interface's (a copy of the primary), with every allocation
 * failing in turn: from the nth on, and the nth alone (a transmit buffer is
 * asked for a second time). A step that clears its block pointers first is
 * held to it on the virtual adapter too (clean_copy): when it fails, none of
 * them is still the primary's.
 */
static void test_step(const char *name, int (*step)(_adapter *), int (*clean)(const _adapter *),
		      int (*clean_copy)(const _adapter *), unsigned long optional)
{
	static _adapter prim, other;
	unsigned long total, whole, n, bad0, want;
	int copy, once, res;

	release(PRIMARY);
	release(OTHER);
	memset(&prim, 0, sizeof(prim));
	owner = PRIMARY;
	alloc_no = fail_from = fail_once = 0;
	res = step(&prim);
	total = alloc_no;
	whole = live(PRIMARY);
	CHECK(res == _SUCCESS && total >= 1 && whole == total, "%s: the whole init: result %d, %lu allocations, %lu kept",
	      name, res, total, whole);

	for (copy = 0; copy <= 1; copy++) {
		for (once = 0; once <= 1; once++) {
			for (n = 1; n <= total; n++) {
				if (copy)
					memcpy(&other, &prim, sizeof(other));
				else
					memset(&other, 0, sizeof(other));
				owner = OTHER;
				alloc_no = 0;
				fail_from = once ? 0 : n;
				fail_once = once ? n : 0;
				bad0 = bad_frees;
				res = step(&other);
				fail_from = fail_once = 0;

				if (res == _FAIL) {
					CHECK(live(OTHER) == 0, "%s (%s adapter, allocation %lu%s fails): the failed step keeps %lu allocations",
					      name, copy ? "virtual" : "own", n, once ? "" : " and every later one", live(OTHER));
					CHECK(copy || clean(&other), "%s (own adapter, allocation %lu%s fails): a pointer or a queue is left on a block that went back",
					      name, n, once ? "" : " and every later one");
					CHECK(!copy || !clean_copy || clean_copy(&other), "%s (virtual adapter, allocation %lu%s fails): a block pointer of the primary is left in the copy",
					      name, n, once ? "" : " and every later one");
				} else {
					/* got through: only optional allocations failed, or a second try made up for the one that did */
					if (alloc_no > total)
						want = whole;
					else
						want = whole - (once ? 1 : total - n + 1);
					CHECK(n > total - optional || alloc_no > total, "%s (%s adapter): the step succeeds without allocation %lu",
					      name, copy ? "virtual" : "own", n);
					CHECK(live(OTHER) == want, "%s (%s adapter, allocation %lu%s fails): the step got through and holds %lu allocations, not %lu",
					      name, copy ? "virtual" : "own", n, once ? "" : " and every later one", live(OTHER), want);
				}
				CHECK(bad_frees == bad0, "%s (%s adapter, allocation %lu%s fails): %lu frees of a block that is not the step's own, or with another size",
				      name, copy ? "virtual" : "own", n, once ? "" : " and every later one", bad_frees - bad0);
				CHECK(live(PRIMARY) == whole, "%s (%s adapter, allocation %lu fails): the primary is left with %lu of its %lu allocations",
				      name, copy ? "virtual" : "own", n, live(PRIMARY), whole);
				release(OTHER);
			}
		}
	}
	release(PRIMARY);
}

int main(void)
{
	test_step("_rtw_init_cmd_priv", step_cmd, clean_cmd, NULL, 0);
	test_step("_rtw_init_evt_priv", step_evt, clean_evt, clean_evt, 0);
	test_step("_rtw_init_recv_priv", step_recv, clean_recv, NULL, NR_PREALLOC_RECV_SKB);
	test_step("_rtw_init_xmit_priv", step_xmit, clean_xmit, NULL, 0);
	test_step("_rtw_init_sta_priv", step_sta, clean_sta, no_sta_blocks, 0);
	test_step("rtw_init_bcmc_stainfo", step_bcmc, clean_bcmc, NULL, 0);
	test_step("rtw_init_pwrctrl_priv", step_pwr, clean_pwr, clean_pwr, 0);
	test_pwr_virtual();
	test_sta_copy_bcmc();

	printf("step-unwind-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
