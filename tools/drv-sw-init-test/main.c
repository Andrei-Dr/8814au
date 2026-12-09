// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the failure paths of rtw_init_drv_sw() and rtw_drv_add_vir_if(),
 * both cut out of os_dep/linux/os_intfs.c. See the Makefile.
 *
 * The adapter of a virtual interface begins as a byte copy of the primary's
 * and becomes its own structure by structure, as rtw_init_drv_sw() goes.
 * When a step fails, what the steps before it set up is taken back, the
 * adapter leaves the device object's list and is freed, and nothing that is
 * still the primary's is touched: not its buffers, not its armed signal
 * timer.
 *
 * Every structure a step sets up holds a heap block tagged with its owner
 * here, so that a free through a copy is seen at once, and ASan sees a
 * second free or a use of the freed adapter.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define _SUCCESS	1
#define _FAIL		0
#define _TRUE		1
#define _FALSE		0
#define ETH_ALEN	6
#define BIT(x)		(1u << (x))
#define RTW_INFO(...)	do {} while (0)
#define rtw_min(a, b)	((a) > (b) ? (b) : (a))

/* the option the signal timer exists under; the other options stay off */
#define CONFIG_NEW_SIGNAL_STAT_PROCESS

#define MACID_NUM_SW_LIMIT		32
#define SEC_CAM_ENT_NUM_SW_LIMIT	32
#define WIFI_FREQUENCY_BAND_AUTO	0
#define RX_AMPDU_ACCEPT_INVALID		0xff
#define RX_AMPDU_SIZE_INVALID		0xff
#define VIRTUAL_ADAPTER			1
#define HW_PORT1			1
#define IFACE_ID1			1

struct _adapter;
struct _io_ops;

/* a structure one step sets up: its buffer, and who set it up */
struct part {
	struct _adapter **buf;
	struct _adapter *adapter;
};

typedef struct {
	struct _adapter *owner;
	int armed;
} _timer;

struct cmd_priv { struct part p; struct _adapter *padapter; };
struct evt_priv { struct part p; };
struct mlme_priv { struct part p; };
struct mlme_ext_priv { struct part p; };
struct xmit_priv { struct part p; };
struct recv_priv { struct part p; _timer signal_stat_timer; };
struct sta_priv { struct part p; };

struct hal_spec_t { u8 macid_num, sec_cap, sec_cam_ent_num; };

struct dvobj_priv {
	struct { u8 num; } macid_ctl;
	struct { u8 sec_cap, num; } cam_ctl;
	struct hal_spec_t hal_spec;
	int iface_nums;
	struct _adapter *padapters[4];
	int rfctl;
};

typedef struct _adapter {
	struct dvobj_priv *dvobj;
	u8 isprimary, adapter_type, hw_port, iface_id, bup, net_closed;
	void *dir_dev, *dir_odm;
	void (*intf_start)(struct _adapter *);
	void (*intf_stop)(struct _adapter *);
	struct cmd_priv cmdpriv;
	struct evt_priv evtpriv;
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct xmit_priv xmitpriv;
	struct recv_priv recvpriv;
	struct sta_priv stapriv;
	int security_key_mutex;
	u8 setband, fix_rate, power_offset, data_fb, fix_rx_ampdu_accept, fix_rx_ampdu_size;
	u16 rsvd_page_offset, rsvd_page_num;
	u8 mac[ETH_ALEN];
	int late;	/* the steps behind the last one that can fail ran */
} _adapter;

#define is_primary_adapter(a)	((a)->isprimary)
#define adapter_to_dvobj(a)	((a)->dvobj)
#define GET_HAL_SPEC(a)		(&(a)->dvobj->hal_spec)
#define adapter_mac_addr(a)	((a)->mac)
#define _rtw_memcpy		memcpy

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
			fprintf(stderr, __VA_ARGS__); \
			fprintf(stderr, "\n"); \
		} \
	} while (0)

/* the steps, in the order rtw_init_drv_sw() takes them; the first two are rtw_drv_add_vir_if()'s own */
enum step { S_NONE, S_LOADPARAM, S_IO, S_CMD, S_EVT, S_RFPATH, S_TRXNSS, S_MLME, S_MLME_EXT, S_XMIT, S_RECV, S_STA, S_BCMC, S_PWR,
	S_END };

static const char *const step_name[] = {
	"none", "loadparam", "io_priv", "cmd_priv", "evt_priv", "rfpath", "trxnss", "mlme_priv", "mlme_ext_priv",
	"xmit_priv", "recv_priv", "sta_priv", "bcmc_stainfo", "pwrctrl_priv",
};

static enum step fail_at;
static const char *scene = "";
static int vfrees;

#define adapter_of(ptr, member)	((_adapter *)((char *)(ptr) - offsetof(_adapter, member)))

static int part_init(struct part *p, _adapter *a, enum step s)
{
	if (s == fail_at)
		return _FAIL;
	p->buf = malloc(sizeof(*p->buf));
	*p->buf = a;
	p->adapter = a;
	return _SUCCESS;
}

/* a is the adapter the structure lies in; the buffer must be the one that adapter's step allocated */
static void part_free(struct part *p, _adapter *a, const char *what)
{
	CHECK(p->buf != NULL, "%s: %s freed though this adapter never set it up", scene, what);
	if (!p->buf)
		return;
	if (*p->buf != a) {
		CHECK(0, "%s: %s of another adapter freed through a copy", scene, what);
		return;
	}
	free(p->buf);
	p->buf = NULL;
}

static u8 rtw_init_default_value(_adapter *a) { (void)a; return _SUCCESS; }
static int rtw_init_cmd_priv(struct cmd_priv *c) { return part_init(&c->p, adapter_of(c, cmdpriv), S_CMD); }
static int rtw_init_evt_priv(struct evt_priv *e) { return part_init(&e->p, adapter_of(e, evtpriv), S_EVT); }
static void rtw_rfctl_init(_adapter *a) { a->dvobj->rfctl++; }
static void rtw_rfctl_deinit(_adapter *a) { a->dvobj->rfctl--; }
static u8 rtw_hal_rfpath_init(_adapter *a) { (void)a; return fail_at == S_RFPATH ? _FAIL : _SUCCESS; }
static u8 rtw_hal_trxnss_init(_adapter *a) { (void)a; return fail_at == S_TRXNSS ? _FAIL : _SUCCESS; }
static int rtw_init_mlme_priv(_adapter *a) { return part_init(&a->mlmepriv.p, a, S_MLME); }
static int init_mlme_ext_priv(_adapter *a) { return part_init(&a->mlmeextpriv.p, a, S_MLME_EXT); }
static int _rtw_init_xmit_priv(struct xmit_priv *x, _adapter *a) { return part_init(&x->p, a, S_XMIT); }
static int _rtw_init_sta_priv(struct sta_priv *s) { return part_init(&s->p, adapter_of(s, stapriv), S_STA); }
static void _rtw_spinlock_init(int *l) { *l = 1; }
/* the late steps count themselves as they get through; the first two can fail */
static u32 rtw_init_bcmc_stainfo(_adapter *a) { return fail_at == S_BCMC ? _FAIL : (a->late++, _SUCCESS); }
static u8 rtw_init_pwrctrl_priv(_adapter *a) { return fail_at == S_PWR ? _FAIL : (a->late++, _SUCCESS); }
static void rtw_hal_dm_init(_adapter *a) { a->late++; }

/* as the driver's: the signal timer is this adapter's from here, and runs once the init succeeded */
static int _rtw_init_recv_priv(struct recv_priv *r, _adapter *a)
{
	if (part_init(&r->p, a, S_RECV) == _FAIL)
		return _FAIL;
	r->signal_stat_timer.owner = a;
	r->signal_stat_timer.armed = 1;
	return _SUCCESS;
}

static void _shutdown_timer(_timer *t)
{
	_adapter *a = adapter_of(t, recvpriv.signal_stat_timer);

	CHECK(t->owner == a, "%s: a timer this adapter did not set up stopped (%s)", scene,
	      t->owner ? "a copy of another adapter's" : "never set up");
	t->armed = 0;
}

static void rtw_free_cmd_priv(struct cmd_priv *c) { part_free(&c->p, adapter_of(c, cmdpriv), "cmd_priv"); }
static void rtw_free_evt_priv(struct evt_priv *e) { part_free(&e->p, adapter_of(e, evtpriv), "evt_priv"); }
static void rtw_free_mlme_priv(struct mlme_priv *m) { part_free(&m->p, adapter_of(m, mlmepriv), "mlme_priv"); }
static void free_mlme_ext_priv(struct mlme_ext_priv *m) { part_free(&m->p, adapter_of(m, mlmeextpriv), "mlme_ext_priv"); }
static void _rtw_free_xmit_priv(struct xmit_priv *x) { part_free(&x->p, adapter_of(x, xmitpriv), "xmit_priv"); }
static void _rtw_free_recv_priv(struct recv_priv *r) { part_free(&r->p, adapter_of(r, recvpriv), "recv_priv"); }
/* not static: a build of an init that never takes the station table back still runs, and fails */
void _rtw_free_sta_priv(struct sta_priv *s);
void _rtw_free_sta_priv(struct sta_priv *s) { part_free(&s->p, adapter_of(s, stapriv), "sta_priv"); }

/* the full teardown is for an adapter whose init succeeded: on a failed one it frees through the copy */
u8 rtw_free_drv_sw(_adapter *a);
u8 rtw_free_drv_sw(_adapter *a)
{
	(void)a;
	CHECK(0, "%s: rtw_free_drv_sw() called on an adapter whose init failed", scene);
	return _SUCCESS;
}

static void *rtw_zvmalloc(size_t sz) { return calloc(1, sz); }
static void rtw_vmfree(u8 *p, size_t sz) { (void)sz; vfrees++; free(p); }
static int loadparam(_adapter *a) { (void)a; return fail_at == S_LOADPARAM ? _FAIL : _SUCCESS; }
static int rtw_init_io_priv(_adapter *a, void (*ops)(_adapter *, struct _io_ops *))
{
	(void)a;
	(void)ops;
	return fail_at == S_IO ? _FAIL : _SUCCESS;
}
static void rtw_led_set_ctl_en_mask_virtual(_adapter *a) { a->late++; }
static void rtw_led_set_iface_en(_adapter *a, int en) { a->late += en; }

#include "init_extract.h"

static struct part *parts(_adapter *a, int i)
{
	struct part *const p[] = {
		&a->cmdpriv.p, &a->evtpriv.p, &a->mlmepriv.p, &a->mlmeextpriv.p, &a->xmitpriv.p, &a->recvpriv.p, &a->stapriv.p,
	};

	return p[i];
}

static const enum step part_step[] = { S_CMD, S_EVT, S_MLME, S_MLME_EXT, S_XMIT, S_RECV, S_STA };
#define NPARTS 7

/* the teardown of an adapter that is fully set up, by the test: every buffer must still be there and its own */
static void teardown(_adapter *a, const char *who)
{
	int i;

	for (i = 0; i < NPARTS; i++) {
		struct part *p = parts(a, i);

		CHECK(p->buf && *p->buf == a, "%s: %s lost its %s", scene, who, step_name[part_step[i]]);
		if (p->buf && *p->buf == a)
			free(p->buf);
		p->buf = NULL;
	}
}

static _adapter *primary_new(struct dvobj_priv *d)
{
	_adapter *a = calloc(1, sizeof(*a));

	memset(d, 0, sizeof(*d));
	d->hal_spec.macid_num = 16;
	d->hal_spec.sec_cam_ent_num = 64;
	a->dvobj = d;
	a->isprimary = _TRUE;
	a->mac[0] = 0x00;
	d->padapters[d->iface_nums++] = a;
	return a;
}

/* the primary's own init: a step that fails takes back the steps before it, and only those */
static void test_primary(void)
{
	struct dvobj_priv d;
	_adapter *a;
	char name[64];
	enum step s;
	int i;

	for (s = S_CMD; s < S_END; s++) {
		snprintf(name, sizeof(name), "primary, %s fails", step_name[s]);
		scene = name;
		a = primary_new(&d);
		fail_at = s;
		CHECK(rtw_init_drv_sw(a) == _FAIL, "%s: the init succeeds", scene);
		for (i = 0; i < NPARTS; i++)
			CHECK(parts(a, i)->buf == NULL, "%s: %s left set up", scene, step_name[part_step[i]]);
		CHECK(!a->recvpriv.signal_stat_timer.armed, "%s: the signal timer left armed", scene);
		CHECK(d.rfctl == 0, "%s: the RF control state left set up", scene);
		/* of the late steps, those before the failed one ran and no others */
		CHECK(a->late == (s > S_BCMC ? (int)(s - S_BCMC) : 0), "%s: steps behind the failed one ran", scene);
		free(a);
	}

	scene = "primary, no failure";
	a = primary_new(&d);
	fail_at = S_NONE;
	CHECK(rtw_init_drv_sw(a) == _SUCCESS, "%s: the init fails", scene);
	CHECK(a->recvpriv.signal_stat_timer.armed && a->recvpriv.signal_stat_timer.owner == a, "%s: no signal timer", scene);
	CHECK(d.rfctl == 1 && a->late == 3 && a->cmdpriv.padapter == a, "%s: not all of it ran", scene);
	CHECK(d.macid_ctl.num == 16 && d.cam_ctl.num == SEC_CAM_ENT_NUM_SW_LIMIT, "%s: the device object's limits", scene);
	teardown(a, "the primary");
	free(a);
}

/*
 * A virtual interface is added to a primary that is set up and has its
 * signal timer armed. Whatever step fails, the primary is as it was and the
 * device object lists it alone.
 */
static void test_virtual(void)
{
	struct dvobj_priv d;
	_adapter *pri, *vir;
	char name[64];
	enum step s;

	for (s = S_NONE; s < S_END; s++) {
		if (s == S_RFPATH || s == S_TRXNSS)
			continue;	/* the primary's steps only */
		snprintf(name, sizeof(name), "virtual, %s fails", step_name[s]);
		scene = name;
		pri = primary_new(&d);
		fail_at = S_NONE;
		CHECK(rtw_init_drv_sw(pri) == _SUCCESS, "%s: the primary's init fails", scene);

		fail_at = s;
		vfrees = 0;
		vir = rtw_drv_add_vir_if(pri, NULL);
		fail_at = S_NONE;
		if (s == S_NONE) {
			CHECK(vir != NULL && vfrees == 0, "%s: no adapter", scene);
			CHECK(d.iface_nums == 2 && d.padapters[1] == vir, "%s: the adapter is not listed", scene);
			if (vir) {
				CHECK(!vir->isprimary && vir->iface_id == 1 && (vir->mac[0] & 2), "%s: not a virtual adapter", scene);
				CHECK(vir->recvpriv.signal_stat_timer.owner == vir, "%s: the signal timer is the primary's", scene);
				teardown(vir, "the virtual adapter");
				free(vir);
			}
		} else {
			CHECK(vir == NULL, "%s: an adapter is handed back", scene);
			CHECK(vfrees == 1, "%s: the adapter freed %d times", scene, vfrees);
			CHECK(d.iface_nums == 1 && d.padapters[1] == NULL, "%s: the freed adapter is still listed (%d)", scene,
			      d.iface_nums);
		}
		CHECK(d.padapters[0] == pri && d.rfctl == 1, "%s: the device object lost the primary", scene);
		CHECK(pri->recvpriv.signal_stat_timer.armed && pri->recvpriv.signal_stat_timer.owner == pri,
		      "%s: the primary's signal timer", scene);
		teardown(pri, "the primary");
		free(pri);
	}
}

int main(void)
{
	test_primary();
	test_virtual();

	printf("drv-sw-init-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
