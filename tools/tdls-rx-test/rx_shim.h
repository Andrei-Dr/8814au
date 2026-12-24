/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the TDLS receive functions the Makefile cuts out of the driver
 * need to build in user space: the
 * fields of the receive frame, the station and the adapter they read, and
 * the calls they make, which test_rx.c stands in for. The constants, the TDLS command options and the management
 * request they fill are not written here: the Makefile cuts them out of
 * the driver's headers into the same file, ahead of the functions.
 */
#ifndef __RX_SHIM_H__
#define __RX_SHIM_H__

#include <string.h>
#include "rxparse_host.h"

#define ETH_ALEN	6
typedef int _irqL;
typedef int sint;
typedef struct { int n; } _queue;

struct rx_pkt_attrib {
	u8 hdrlen;
	u8 iv_len;
	u8 icv_len;
	u8 encrypt;
	u16 seq_num;
};

struct recv_reorder_ctrl { int unused; };

struct recv_frame_hdr {
	struct rx_pkt_attrib attrib;
	u8 *rx_data;
	u32 len;
	u8 trust;
	struct recv_reorder_ctrl *preorder_ctrl;
	int id;			/* the test's name for the frame */
};

union recv_frame {
	union {
		struct recv_frame_hdr hdr;
	} u;
};

struct sta_info {
	struct {
		u8 mac_addr[ETH_ALEN];
	} cmn;
	u32 tdls_sta_state;
};

struct mlme_ext_info { int unused; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; };
struct sta_priv { int unused; };
struct recv_priv {
	_queue free_recv_queue;
	u32 dbg_rx_drop_count;
};
struct tdls_info { u8 dev_discovered; };
struct mlme_priv { u8 bssid[ETH_ALEN]; };

typedef struct _ADAPTER {
	struct mlme_ext_priv mlmeextpriv;
	struct sta_priv stapriv;
	struct recv_priv recvpriv;
	struct tdls_info tdlsinfo;
	struct mlme_priv mlmepriv;
} _adapter;

/* the TDLS states are cut out of include/rtw_tdls.h as BIT() values */
#define BIT(x)	(1U << (x))
#define IS_MCAST(mac)	((mac)[0] & 0x01)
static inline u8 *get_bssid(struct mlme_priv *pmlmepriv)
{
	return pmlmepriv->bssid;
}

/* the driver's prints are not compiled: what they read is not read here */
#define RTW_INFO(...)	do { } while (0)
/*
 * except the teardown's: its field feeds only a print, so the Makefile's cut
 * hands the field to this sink, and a read past the frame is a read here too
 */
static volatile int rx_test_sunk;
static void rx_test_sink(int v)
{
	rx_test_sunk = v;
}
#define DBG_COUNTER(x)	do { } while (0)
#define _rtw_memset(d, c, n)	memset((d), (c), (n))
/* the driver's compare: true when equal */
#define _rtw_memcmp(a, b, n)	(memcmp((a), (b), (n)) == 0)
#define get_recvframe_data(f)	((f)->u.hdr.rx_data)

struct tdls_txmgmt;
int rtw_tdls_is_driver_setup(_adapter *padapter);
void rtw_tdls_teardown_pre_hdl(_adapter *padapter, struct sta_info *psta);
u8 rtw_tdls_cmd(_adapter *padapter, u8 *addr, u8 option);
int issue_tdls_peer_traffic_rsp(_adapter *padapter, struct sta_info *psta, struct tdls_txmgmt *ptxmgmt);

/* what OnTDLS() calls ahead of the handlers, and the handlers not cut */
#define WL_FUNC_TDLS	1
#define get_sa(p)	((p) + 10)
u8 hal_chk_wl_func(_adapter *padapter, int func);
u8 rtw_is_tdls_enabled(_adapter *padapter);
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *addr);
u8 rtw_tdls_frame_for_entry(_adapter *padapter, struct sta_info *psta, u8 action);
int On_TDLS_Setup_Req(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *ptdls_sta);
int On_TDLS_Setup_Rsp(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *ptdls_sta);
int On_TDLS_Setup_Cfm(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *ptdls_sta);
int On_TDLS_Dis_Req(_adapter *adapter, union recv_frame *precv_frame);
int On_TDLS_Teardown(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *ptdls_sta);
int On_TDLS_Peer_Traffic_Indication(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *ptdls_sta);
int On_TDLS_Peer_Traffic_Rsp(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *ptdls_sta);
int issue_tunneled_probe_rsp(_adapter *padapter, union recv_frame *precv_frame);

union recv_frame *decryptor(_adapter *padapter, union recv_frame *f);
u8 rtw_rx_frame_trust(_adapter *padapter, union recv_frame *f);
/* the drop reasons the hand-off counts: include/rtw_recv.h builds them from a table; their values do not matter here */
enum rtw_rx_drop_reason { RTW_RX_DROP_PLAINTEXT = 1, RTW_RX_DROP_REPLAY = 2 };
void rtw_rx_drop(struct recv_priv *recvpriv, enum rtw_rx_drop_reason why);
u8 rtw_tdls_rx_unkeyed(_adapter *padapter, union recv_frame *prframe);
int recv_decache(union recv_frame *f);
void rtw_free_recvframe(union recv_frame *f, _queue *q);
sint OnTDLS(_adapter *padapter, union recv_frame *f);
union recv_frame *recvframe_chk_defrag(_adapter *padapter, union recv_frame *f);
void count_rx_stats(_adapter *padapter, union recv_frame *f, struct sta_info *sta);
void recv_set_iseq_before_mpdu_process(struct recv_reorder_ctrl *c, u16 seq, const char *caller);
void recv_set_iseq_after_mpdu_process(struct recv_reorder_ctrl *c, u16 seq, const char *caller);
int recv_process_mpdu(_adapter *padapter, union recv_frame *f);
void rtw_rx_reorder_note_trusted(struct recv_reorder_ctrl *c, u8 trust, u16 seq);

#endif /* __RX_SHIM_H__ */
