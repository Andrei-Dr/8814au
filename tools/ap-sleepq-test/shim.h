/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The model the cut-out sleep-queue code runs on: the pool of transmit
 * frames, the station table, the bitmaps of sleeping stations and of
 * buffered traffic, the beacon update and the hand-over to the bus code.
 * Names and field names are the driver's; sizes come from its headers (the
 * Makefile's "pins" fails when they change).
 */
#ifndef AP_SLEEPQ_SHIM_H
#define AP_SLEEPQ_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned int uint;
typedef int sint;
typedef unsigned long _irqL;
typedef int _lock;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define BIT(x) (1u << (x))
#define ETH_ALEN 6

#define CONFIG_AP_MODE
#define NR_XMITFRAME 256		/* include/xmit_osdep.h */
#define NUM_STA 32			/* include/sta_info.h, include/drv_conf.h */
#define WIFI_ASOC_STATE 0x00000001
#define _FW_LINKED WIFI_ASOC_STATE
#define WIFI_SLEEP_STATE 0x00000004
#define WIFI_STA_ALIVE_CHK_STATE 0x00000400
#define QSLT_HIGH 0x11
#define _TIM_IE_ 5

typedef struct list_head {
	struct list_head *next, *prev;
} _list;

typedef struct {
	_list queue;
	_lock lock;
} _queue;

static inline void _rtw_init_listhead(_list *l)
{
	l->next = l->prev = l;
}

static inline void rtw_list_delete(_list *l)
{
	l->prev->next = l->next;
	l->next->prev = l->prev;
	_rtw_init_listhead(l);
}

static inline void rtw_list_insert_tail(_list *l, _list *head)
{
	l->prev = head->prev;
	l->next = head;
	head->prev->next = l;
	head->prev = l;
}

#define get_list_head(q) (&(q)->queue)
#define get_next(l) ((l)->next)
#define rtw_end_of_queue_search(head, l) ((head) == (l))
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))

/* a lock is a depth: every case ends with all of them at zero */
#define _enter_critical_bh(l, irq) do { (void)(irq); (*(l))++; } while (0)
#define _exit_critical_bh(l, irq) do { (void)(irq); (*(l))--; } while (0)

struct sta_info;
struct _ADAPTER;
typedef struct _ADAPTER _adapter;

struct pkt_attrib {
	u8 ra[ETH_ALEN];
	struct sta_info *psta;
	u8 priority, triggered, mdata, eosp, qsel, dhcp_pkt;
	u16 ether_type;
};

struct xmit_frame {
	_list list;
	struct pkt_attrib attrib;
	void *pkt;		/* the packet of the stack: freed when the frame goes back */
	int seq;		/* the test's number of the frame */
};

struct tx_servq {
	_list tx_pending;
	_queue sta_pending;
	int qcnt;
};

struct sta_xmit_priv {
	struct tx_servq be_q, bk_q, vi_q, vo_q;
};

struct hw_xmit {
	int accnt;
};

struct xmit_priv {
	_lock lock;
	_queue free_xmit_queue;
	uint free_xmitframe_cnt;
	struct hw_xmit hwxmits[4];
	u64 tx_drop;
};

struct sta_info {
	_queue sleep_q;
	unsigned int sleepq_len, sleepq_ac_len;
	u32 state;
	struct {
		u16 aid;
		u8 mac_addr[ETH_ALEN];
	} cmn;
	u8 uapsd_bk, uapsd_be, uapsd_vi, uapsd_vo, has_legacy_ac;
	u8 qos_option, qos_info;
	struct sta_xmit_priv sta_xmitpriv;
	int expire_to;
	/* set by the first half of the entry's free, under the transmit lock */
	u8 xmit_retired;
};

struct sta_priv {
	u8 *pstainfo_buf;
	u8 sta_dz_bitmap[8], tim_bitmap[8];
	struct sta_info *bcmc_entry;
	int expire_to;
};

struct _ADAPTER {
	struct sta_priv stapriv;
	struct xmit_priv xmitpriv;
};

#define MLME_IS_AP(a) ((void)(a), 1)
#define MLME_IS_MESH(a) ((void)(a), 0)
#define IS_MCAST(a) ((a)[0] & 1)
#define DBG_COUNTER(x) do { } while (0)
#define RTW_INFO(...) do { } while (0)
#define GetAid(p) ((u16)(((p)[2] | ((p)[3] << 8)) & 0x3fff))
#define GetPwrMgt(p) (((p)[1] >> 4) & 1)
#define GetPriority(p) ((p)[0] & 0xf)
#define WLAN_HDR_A3_LEN 24

/* the received frame as process_pwrbit_data() and process_wmmps_data() read it */
struct rx_pkt_attrib { u8 to_fr_ds; };
struct recv_frame_hdr { u8 *rx_data; struct rx_pkt_attrib attrib; };
union recv_frame { struct { struct recv_frame_hdr hdr; } u; };

static inline bool is_broadcast_mac_addr(const u8 *a)
{
	return (a[0] & a[1] & a[2] & a[3] & a[4] & a[5]) == 0xff;
}

static inline bool rtw_tim_map_is_set(_adapter *a, const u8 *map, u8 id)
{
	(void)a;
	return (map[id >> 3] >> (id & 7)) & 1;
}

static inline void rtw_tim_map_set(_adapter *a, u8 *map, u8 id)
{
	(void)a;
	map[id >> 3] |= 1 << (id & 7);
}

static inline void rtw_tim_map_clear(_adapter *a, u8 *map, u8 id)
{
	(void)a;
	map[id >> 3] &= ~(1 << (id & 7));
}

static inline bool rtw_tim_map_anyone_be_set(_adapter *a, const u8 *map)
{
	int i;

	(void)a;
	for (i = 0; i < 8; i++)
		if (map[i])
			return true;
	return false;
}

static inline bool rtw_tim_map_anyone_be_set_exclude_aid0(_adapter *a, const u8 *map)
{
	int i;

	(void)a;
	for (i = 0; i < 8; i++)
		if (map[i] & (i ? 0xff : 0xfe))
			return true;
	return false;
}

static inline struct sta_info *rtw_get_stainfo_by_offset(struct sta_priv *stapriv, int offset)
{
	return (struct sta_info *)(stapriv->pstainfo_buf + offset * sizeof(struct sta_info));
}

/* main.c */
struct sta_info *rtw_get_stainfo(struct sta_priv *stapriv, const u8 *addr);
struct sta_info *rtw_get_bcmc_stainfo(_adapter *padapter);
struct tx_servq *rtw_get_sta_pending(_adapter *padapter, struct sta_info *psta, sint up, u8 *ac);
int rtw_free_xmitframe(struct xmit_priv *pxmitpriv, struct xmit_frame *pxmitframe);
int rtw_hal_xmitframe_enqueue(_adapter *padapter, struct xmit_frame *pxmitframe);
bool xmitframe_hiq_filter(struct xmit_frame *xmitframe);
void _update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags, const char *tag);
void update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags);
u8 chk_bmc_sleepq_cmd(_adapter *padapter);
int issue_nulldata(_adapter *padapter, unsigned char *da, unsigned int power_mode, int try_cnt, int wait_ms);
/* whether the radio is on the operating channel (rtw_radio_on_oper_ch(), core/rtw_xmit.c): a switch in main.c */
bool rtw_radio_on_oper_ch(_adapter *adapter);
int issue_qos_nulldata(_adapter *padapter, unsigned char *da, u16 tid, u8 ps, int try_cnt, int wait_ms);
int rtw_sa_query_release(_adapter *padapter, struct sta_info *psta);
int rtw_sa_query_owes(struct sta_info *psta);

#endif
