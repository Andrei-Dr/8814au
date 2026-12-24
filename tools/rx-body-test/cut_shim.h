/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the receive functions the Makefile cuts out of core/rtw_recv.c
 * (the reassembly of fragments and the Michael MIC check) need to build in
 * user space: the fields of the receive frame, the station and the adapter
 * they read, the kernel's list, lock and atomic calls on one thread, and the
 * calls they make, which test_cut.c stands in for. The constants, the drop
 * reasons and the small helpers of include/rtw_recv.h and rtw_security.h
 * are not written here: the Makefile cuts them out of the driver's headers.
 */
#ifndef __RXBODY_CUT_SHIM_H__
#define __RXBODY_CUT_SHIM_H__

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define ETH_ALEN	6
typedef int sint;
typedef unsigned int uint;
typedef int _irqL;
typedef unsigned long systime;
typedef int ATOMIC_T;
typedef long long atomic64_t;

/* a list of one thread, as include/osdep_service_linux.h's wrappers use it */
typedef struct _list { struct _list *next, *prev; } _list;
/* lock: how many holds are taken; every function returns with none */
typedef struct { _list queue; int lock; } _queue;

#define get_list_head(q)		(&(q)->queue)
#define get_next(p)			((p)->next)
#define LIST_CONTAINOR(ptr, type, member) \
	((type *)((char *)(ptr) - offsetof(type, member)))
static inline void rtw_list_insert_tail(_list *n, _list *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}
static inline void rtw_list_delete(_list *n)
{
	n->prev->next = n->next;
	n->next->prev = n->prev;
	n->next = n->prev = n;
}
static inline u32 rtw_end_of_queue_search(_list *head, _list *plist)
{
	return head == plist;
}
static inline u32 _rtw_queue_empty(_queue *q)
{
	return q->queue.next == &q->queue;
}
#define _enter_critical_bh(l, irq)	do { (void)(irq); (*(l))++; } while (0)
#define _exit_critical_bh(l, irq)	do { (void)(irq); (*(l))--; } while (0)

#define ATOMIC_INC(p)			(++*(p))
#define ATOMIC_DEC(p)			(--*(p))
#define ATOMIC_READ(p)			(*(p))
#define atomic64_add(n, p)		(*(p) += (n))
#define smp_rmb()			do { } while (0)
#define le16_to_cpu(x)			(x)
#define BIT(x)				(1U << (x))
#define IS_MCAST(mac)			((mac)[0] & 0x01)
#define GET_PRIMARY_ADAPTER(a)		(a)
#define get_recvframe_data(f)		((f)->u.hdr.rx_data)
#define RTW_INFO(...)			do { } while (0)

struct rx_pkt_attrib {
	u8 ra[ETH_ALEN];
	u8 ta[ETH_ALEN];
	u16 seq_num;
	u8 frag_num;
	u8 mfrag;
	u8 hdrlen;
	u8 iv_len;
	u8 icv_len;
	u8 privacy;
	u8 encrypt;
	u8 bdecrypted;
	u8 key_index;
	u8 qos;
	u8 priority;
	u64 pn;
	u16 pn_span;
};

struct sta_info;

/* list first: LIST_CONTAINOR(plist, union recv_frame, u) takes the frame at its list entry */
struct recv_frame_hdr {
	_list list;
	struct rx_pkt_attrib attrib;
	u8 *rx_data;
	u8 *rx_tail;
	u8 *rx_end;
	u32 len;
	struct sta_info *psta;
	u32 sta_session;
	struct rtw_rx_key *rx_key;
	u8 trust;
};

union recv_frame {
	union {
		struct recv_frame_hdr hdr;
	} u;
};

struct sta_recv_priv {
	_queue defrag_q;
	systime defrag_start;
	u32 defrag_session;
};

struct sta_info {
	u32 session;
	struct sta_recv_priv sta_recvpriv;
	struct rtw_rx_key rx_key;
	u8 hwaddr[ETH_ALEN];
};

struct sta_priv { struct sta_info *sta; };

struct recv_priv {
	_queue free_recv_queue;
	ATOMIC_T defrag_parked;
	atomic64_t rx_drop_cnt[RTW_RX_REASON_NUM];
};

struct security_key { u8 skey[16]; };
struct security_priv {
	struct security_key dot118021XGrprxmickey[WEP_KEYS];
	struct { u8 pending; } grp_rx_key[WEP_KEYS];
	u8 binstallGrpkey;
	u8 grp_key_in_place;
	u8 bcheck_grpkey;
};

struct mlme_ext_info { u8 key_index; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; };

typedef struct _ADAPTER {
	struct recv_priv recvpriv;
	struct sta_priv stapriv;
	struct security_priv securitypriv;
	struct mlme_ext_priv mlmeextpriv;
} _adapter, *PADAPTER;

/* the calls the cut functions make, stood in for by test_cut.c */
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session);
void rtw_free_recvframe(union recv_frame *f, _queue *q);
systime rtw_get_current_time(void);
u32 rtw_get_passing_time_ms(systime start);
void rtw_seccalctkipmic(u8 *key, u8 *header, u8 *data, u32 data_len, u8 *mic_code, u8 pri);
void rtw_handle_tkip_mic_err(_adapter *padapter, const u8 *ta, u8 bgroup);
/* walks the station tables of every interface: held by test_room_* and the rules */
static void rtw_rx_defrag_reclaim(_adapter *adapter, int trusted);

#endif /* __RXBODY_CUT_SHIM_H__ */
