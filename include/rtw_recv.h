/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#ifndef _RTW_RECV_H_
#define _RTW_RECV_H_

#define RTW_RX_MSDU_ACT_NONE		0
#define RTW_RX_MSDU_ACT_INDICATE	BIT0
#define RTW_RX_MSDU_ACT_FORWARD		BIT1

#ifdef CONFIG_SINGLE_RECV_BUF
	#define NR_RECVBUFF (1)
#else
	#if defined(CONFIG_GSPI_HCI)
		#define NR_RECVBUFF (32)
	#elif defined(CONFIG_SDIO_HCI)
		#define NR_RECVBUFF (8)
	#else
		/* USB: keep more bulk-in URBs queued so a slow host does not stall RX */
		#define NR_RECVBUFF (16)
	#endif
#endif /* CONFIG_SINGLE_RECV_BUF */
#ifdef CONFIG_PREALLOC_RX_SKB_BUFFER
	#define NR_PREALLOC_RECV_SKB (rtw_rtkm_get_nr_recv_skb()>>1)
#else /*!CONFIG_PREALLOC_RX_SKB_BUFFER */
	#define NR_PREALLOC_RECV_SKB 8
#endif /* CONFIG_PREALLOC_RX_SKB_BUFFER */

#ifdef CONFIG_RTW_NAPI
	#define RTL_NAPI_WEIGHT (32)
#endif


#if defined(CONFIG_RTL8821C) && defined(CONFIG_SDIO_HCI) && defined(CONFIG_RECV_THREAD_MODE)
	#ifdef NR_RECVBUFF
	#undef NR_RECVBUFF
	#define NR_RECVBUFF (32)
	#endif
#endif

#include <rtw_rx_frame.h>
#include <rtw_rx_bar.h>
#include <rtw_rx_reorder.h>
#include <rtw_rx_trust.h>
#include <rtw_rx_radiotap.h>
#include <rtw_rx_msdu.h>
#include <rtw_mon_flags.h>
#include <rtw_mon_sniff.h>
#include <rtw_rx_physt.h>
#include <rtw_rx_stamp.h>
#include <rtw_mon_ampdu.h>
#ifdef CONFIG_PROC_DEBUG
#include <rtl8814a_rxparse.h>	/* struct rtl8814a_rx_physt_stat */
#endif

#define NR_RECVFRAME 256

#define RXFRAME_ALIGN	8
#define RXFRAME_ALIGN_SZ	(1<<RXFRAME_ALIGN)

#define DRVINFO_SZ	4 /* unit is 8bytes */

#define MAX_RXFRAME_CNT	512
#define MAX_RX_NUMBLKS		(32)
#define RECVFRAME_HDR_ALIGN 128
#define MAX_CONTINUAL_NORXPACKET_COUNT 4    /*  In MAX_CONTINUAL_NORXPACKET_COUNT*2 sec  , no rx traffict would issue DELBA*/

#define PHY_RSSI_SLID_WIN_MAX				100
#define PHY_LINKQUALITY_SLID_WIN_MAX		20


#define SNAP_SIZE sizeof(struct ieee80211_snap_hdr)

#define RX_MPDU_QUEUE				0
#define RX_CMD_QUEUE				1
#define RX_MAX_QUEUE				2

#define MAX_SUBFRAME_COUNT	64
/* Bridge-Tunnel header (for EtherTypes ETH_P_AARP and ETH_P_IPX) */
extern u8 rtw_bridge_tunnel_header[];
extern u8 rtw_rfc1042_header[];
/* 1: a monitor frame with a PHY status of its own carries its SNR, EVM and frequency offset (rtw_rx_quality.h) */
extern int rtw_mon_phy_quality;


/*
 * The answer a peer's ADDBA request waits for on one TID: what the answer is
 * built from, as the request that came last gave it, and whether a command
 * that will send it is queued (pending). One per TID of a station
 * (recv_reorder_ctrl.addba_rsp), read and written under the TID's queue lock
 * (pending_recvframe_queue.lock) only: the RX path stores a request
 * (process_addba_req()), the command thread takes it (add_ba_rsp_hdl()), and
 * the end of the session forgets it (rtw_rx_reorder_end_drop()), as does a
 * command that could not be queued or is dropped unrun. A new entry starts
 * with none (rtw_stainfo_zero()).
 */
struct rtw_addba_answer {
	u8 pending;	/* a command that sends the answer is queued */
	u8 status;	/* 0: the request is accepted; 37: refused */
	u8 size;	/* the buffer size the answer announces */
	u8 token;	/* the request's dialog token */
	u16 start_seq;	/* the request's starting sequence number */
	u16 para;	/* the request's parameter set, as received (little endian) */
	u16 timeout;	/* the request's timeout value, as received (little endian) */
};

/*
 * A request came: keep what its answer is built from, in place of what a
 * request before it left. True when no answer was pending: the caller queues
 * the one command that sends it. False: that command is queued already, and
 * the answer it sends is this request's now.
 */
static inline int rtw_addba_answer_store(struct rtw_addba_answer *a, u8 status, u8 size, u16 start_seq,
					 u8 token, u16 para, u16 timeout)
{
	int queue = !a->pending;

	a->status = status;
	a->size = size;
	a->start_seq = start_seq;
	a->token = token;
	a->para = para;
	a->timeout = timeout;
	a->pending = 1;
	return queue;
}

/*
 * The command's turn: the pending answer goes to @out and is pending no more,
 * so the next request queues a command again. False when nothing is pending:
 * the command has nothing to send.
 */
static inline int rtw_addba_answer_take(struct rtw_addba_answer *a, struct rtw_addba_answer *out)
{
	if (!a->pending)
		return 0;
	*out = *a;
	a->pending = 0;
	return 1;
}

/* the session ended, or the command was not queued or will not run: nothing is pending */
static inline void rtw_addba_answer_forget(struct rtw_addba_answer *a)
{
	_rtw_memset(a, 0, sizeof(*a));
}

/* for Rx reordering buffer control */
struct recv_reorder_ctrl {
	_adapter	*padapter;
	u8 tid;
	u8 enable;
	u16 indicate_seq;	/* the window's start while a session runs (rtw_rx_win_frame()); 0xffff: none */
	u8 started;		/* a frame of the session has entered its window */
	u16 plain_seq;		/* the number after the last frame delivered outside a session; 0xffff: none */
	u16 trusted_seq;	/* the number after the last frame of the peer that went up outside a session (rtw_rx_win_place()); 0xffff: none */
	u16 bar_reach;		/* how far a block ack request may move the start (rtw_rx_bar_reach()); 0xffff: no frame yet */
	u32 ba_gen;		/* moves with every block ack agreement accepted on the TID (add_ba_rsp_hdl()); under the queue lock */
	u16 wend_b;
	u8 wsize_b;
	u8 ampdu_size;
	struct rtw_addba_answer addba_rsp;	/* the answer the peer's last ADDBA request for the TID waits for; under the queue lock */
	_queue pending_recvframe_queue;
	_timer reordering_ctrl_timer;
	u8 bReorderWaiting;
};

struct	stainfo_rxcache	{
	struct rtw_rx_dup tid_rxseq[16];
#if 0
	unsigned short	tid0_rxseq;
	unsigned short	tid1_rxseq;
	unsigned short	tid2_rxseq;
	unsigned short	tid3_rxseq;
	unsigned short	tid4_rxseq;
	unsigned short	tid5_rxseq;
	unsigned short	tid6_rxseq;
	unsigned short	tid7_rxseq;
	unsigned short	tid8_rxseq;
	unsigned short	tid9_rxseq;
	unsigned short	tid10_rxseq;
	unsigned short	tid11_rxseq;
	unsigned short	tid12_rxseq;
	unsigned short	tid13_rxseq;
	unsigned short	tid14_rxseq;
	unsigned short	tid15_rxseq;
#endif
};


struct smooth_rssi_data {
	u32	elements[100];	/* array to store values */
	u32	index;			/* index to current array to store */
	u32	total_num;		/* num of valid elements */
	u32	total_val;		/* sum of valid elements */
};

struct signal_stat {
	u8	update_req;		/* used to indicate */
	u8	avg_val;		/* avg of valid elements */
	u32	total_num;		/* num of valid elements */
	u32	total_val;		/* sum of valid elements	 */
};

struct rx_raw_rssi {
	u8 data_rate;
	u8 pwdball;
	s8 pwr_all;

	u8 mimo_signal_strength[4];/* in 0~100 index */
	u8 mimo_signal_quality[4];

	s8 ofdm_pwr[4];
	u8 ofdm_snr[4];
};


#include "cmn_info/rtw_sta_info.h"

struct rx_pkt_attrib	{
	u16	pkt_len;
	u8	physt;
	u8	paggr;	/* MPDU belongs to an A-MPDU */
	u8	scrambler;	/* RX descriptor scrambler seed of the PPDU */
	u8	drvinfo_sz;
	u8	shift_sz;
	u8	hdrlen; /* the WLAN Header Len */
	u8	to_fr_ds;
	u8	amsdu;
	u8	qos;
	u8	priority;
	u8	pw_save;
	u8	mdata;
	u16	seq_num;
	u8	frag_num;
	u8	mfrag;
	u8	order;
	u8	privacy; /* in frame_ctrl field */
	u8	bdecrypted;
	u8	encrypt; /* when 0 indicate no encrypt. when non-zero, indicate the encrypt algorith */
	u8	iv_len;
	u8	icv_len;
	u8	crc_err;
	u8	icv_err;
	/*
	 * The walk of its USB transfer was one for a monitor interface, and
	 * left fcs_kept bytes of FCS at its end: what recv_func() gives the
	 * frame at an interface that is not one (rtw_rx_mon_walk.h). In the
	 * padding ahead of pn: the structure does not grow.
	 */
	u8	for_monitor;
	u8	fcs_kept;

	/*
	 * Packet number of a frame protected with CCMP or TKIP (of the first
	 * fragment of a reassembled MSDU), and how far the last fragment's
	 * number is above it. Meaningful while the frame's rx_key is set.
	 */
	u16	pn_span;
	u64	pn;

	u16	eth_type;

	u8	dst[ETH_ALEN];
	u8	src[ETH_ALEN];
	u8	ta[ETH_ALEN];
	u8	ra[ETH_ALEN];
	u8	bssid[ETH_ALEN];
#ifdef CONFIG_RTW_MESH
	u8	msa[ETH_ALEN]; /* mesh sa */
	u8	mda[ETH_ALEN]; /* mesh da */
	u8 mesh_ctrl_present;
	u8	mesh_ctrl_len; /* length of mesh control field */
#endif

	u8	ack_policy;

	u8	key_index;

	u8	data_rate;
	u8 ch; /* RX channel */
	u8	bw;
	u8	stbc;
	u8	ldpc;
	u8	sgi;
	u8	pkt_rpt_type;
	u32 tsfl;
	u32	MacIDValidEntry[2];	/* 64 bits present 64 entry. */
	u8	ppdu_cnt;
	u32 	free_cnt;		/* free run counter */
	struct phydm_phyinfo_struct phy_info;

#ifdef CONFIG_TCP_CSUM_OFFLOAD_RX
	/* checksum offload realted varaiables */
	u8 csum_valid;		/* Checksum valid, 0: not check, 1: checked */
	u8 csum_err;		/* Checksum Error occurs */
#endif /* CONFIG_TCP_CSUM_OFFLOAD_RX */
};

#ifdef CONFIG_RTW_MESH
#define RATTRIB_GET_MCTRL_LEN(rattrib) ((rattrib)->mesh_ctrl_len)
#else
#define RATTRIB_GET_MCTRL_LEN(rattrib) 0
#endif

/* These definition is used for Rx packet reordering. */
#define SN_LESS(a, b)		(((a-b) & 0x800) != 0)
#define SN_EQUAL(a, b)	(a == b)
/* #define REORDER_WIN_SIZE	128 */
/* #define REORDER_ENTRY_NUM	128 */
#define REORDER_WAIT_TIME	(50) /* (ms) */

#if defined(CONFIG_PLATFORM_RTK390X) && defined(CONFIG_USB_HCI)
	#define RECVBUFF_ALIGN_SZ 32
#else
	#define RECVBUFF_ALIGN_SZ 8
#endif

#ifdef CONFIG_TRX_BD_ARCH
	#define RX_WIFI_INFO_SIZE	24
#elif (defined(CONFIG_RTL8192E) || defined(CONFIG_RTL8814A) || defined(CONFIG_RTL8822B)) && defined(CONFIG_PCI_HCI)
	#define RXBD_SIZE	sizeof(struct recv_stat)
#endif

#define RXDESC_SIZE	24
#define RXDESC_OFFSET RXDESC_SIZE

#ifdef CONFIG_TRX_BD_ARCH
struct rx_buf_desc {
	/* RX has exactly one segment */
#ifdef CONFIG_64BIT_DMA
	unsigned int dword[4];
#else
	unsigned int dword[2];
#endif
};

struct recv_stat {
	unsigned int rxdw[8];
};
#else
struct recv_stat {
	unsigned int rxdw0;

	unsigned int rxdw1;

#if !((defined(CONFIG_RTL8192E) || defined(CONFIG_RTL8814A) || defined(CONFIG_RTL8822B) || defined(CONFIG_RTL8821C) || defined(CONFIG_RTL8822C)) && defined(CONFIG_PCI_HCI))  /* exclude 8192ee, 8814ae, 8822be, 8821ce */
	unsigned int rxdw2;

	unsigned int rxdw3;
#endif

#ifndef BUF_DESC_ARCH
	unsigned int rxdw4;

	unsigned int rxdw5;

#ifdef CONFIG_PCI_HCI
	unsigned int rxdw6;

	unsigned int rxdw7;
#endif
#endif /* if BUF_DESC_ARCH is defined, rx_buf_desc occupy 4 double words */
};
#endif

#define EOR BIT(30)

#ifdef CONFIG_PCI_HCI
#define PCI_MAX_RX_QUEUE		1/* MSDU packet queue, Rx Command Queue */
#define PCI_MAX_RX_COUNT		128
#ifdef CONFIG_TRX_BD_ARCH
#define RX_BD_NUM				PCI_MAX_RX_COUNT	/* alias */
#endif

struct rtw_rx_ring {
#ifdef CONFIG_TRX_BD_ARCH
	struct rx_buf_desc	*buf_desc;
#else
	struct recv_stat	*desc;
#endif
	dma_addr_t		dma;
	unsigned int		idx;
	struct sk_buff	*rx_buf[PCI_MAX_RX_COUNT];
};
#endif



/*
accesser of recv_priv: rtw_recv_entry(dispatch / passive level); recv_thread(passive) ; returnpkt(dispatch)
; halt(passive) ;

using enter_critical section to protect
*/

#ifndef DBG_RX_BH_TRACKING
#define DBG_RX_BH_TRACKING 0
#endif

#if defined(CONFIG_USB_HCI) && defined(PLATFORM_LINUX) && !defined(CONFIG_USE_USB_BUFFER_ALLOC_RX)
/*
 * The skb-based USB RX path keeps every bulk-in slot alive (park, retry,
 * halt recovery, rx_skb_queue bound; os_dep/linux/usb_ops_linux.c) and
 * counts each way a slot leaves the submit/complete cycle.
 */
#define CONFIG_RTW_RX_URB_RECOVERY
#ifdef CONFIG_RTW_NAPI
/* the NAPI poll walks the filled USB buffers itself (usb_recv_poll()) */
#define CONFIG_RTW_USB_RX_NAPI_WALK
#endif

#if defined(CONFIG_USB_HCI) && defined(CONFIG_USB_RX_AGGREGATION) && defined(PLATFORM_LINUX) && \
	!defined(CONFIG_USE_USB_BUFFER_ALLOC_RX)
#include <rtw_rx_agg.h>

/*
 * What the bulk-in transfers look like, for the adaptive RX aggregation
 * (rtl8814au_rx_agg_watchdog(), rtw_rx_agg.h). The completion handler is the
 * only writer of the three counters; the controller works on their
 * differences. The CONFIG_USE_USB_BUFFER_ALLOC_RX completion handler does
 * not count them, so those builds keep the fixed setting.
 */
struct rtw_rx_agg {
	u32 xfers;		/* transfers that carried data */
	u32 full;		/* of those, the ones the size threshold closed */
	u32 bytes;		/* wraps: only differences are used */

	struct rtw_rx_agg_burst burst;

	struct rtw_rx_agg_ctl ctl;
	_workitem burst_work;	/* a burst while idle: turn the aggregation on */

	/* the controller's own, under the mutex, with ctl */
	struct mutex mutex;
	u32 seen_xfers, seen_bytes;
	unsigned long seen_at;	/* jiffies of the watchdog call that took them */
};

/* RTW_RX_AGG_BURST_XFERS transfers within this time while idle: a burst */
#define RTW_RX_AGG_BURST_JIFFIES	(HZ / 20 ? HZ / 20 : 1)
/* the watchdog's period (dynamic_chk_timer, 2000 ms): what the rules of rtw_rx_agg.h count per */
#define RTW_RX_AGG_PERIOD_JIFFIES	(2 * HZ)
#define CONFIG_RTW_RX_AGG_ADAPTIVE
#endif
#endif /* the skb-based USB RX path */

/*
 * CONFIG_RTW_RX_URB_RECOVERY and CONFIG_RTW_RX_AGG_ADAPTIVE are decided above
 * this line, in every build, and rows of rtw_ethtool_stats.h depend on both:
 * the table refuses to be expanded before it.
 */
#define RTW_RECV_STAT_OPTIONS_DECIDED

#ifdef CONFIG_RTW_RX_URB_RECOVERY

/*
 * One counter per way a bulk-in URB slot leaves the normal submit/complete
 * cycle, exported through ethtool -S as rx_urb_<name>: the RTW_STAT_RX_URB
 * rows of rtw_ethtool_stats.h, which say what each one counts.
 *
 * buf_full is the count of transfers that were longer than the buffer.
 * bad_head sees the same from the other end, the rest that arrives as the
 * next transfer, and is the weaker sign: a rest of 24 bytes or fewer ends
 * the walk before a descriptor is read (a shorter one counts as bad_len),
 * and a first packet refused for any reason of its descriptor counts with
 * no spill at all.
 */
struct rtw_rx_urb_stats {
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_URB(name, unit, domain) ATOMIC_T name;
#include <rtw_ethtool_stats.h>
	u32 skbq_hwm;		/* rx_skb_queue high-water mark */
};
#endif

/*
 * Why a received packet did not reach the stack: one counter per reason,
 * exported through ethtool -S. Every count goes through rtw_rx_drop(), so
 * there is no drop count without a reason. Frames the RX path discards
 * because they are not for this station (address filters, duplicates) are
 * not counted here.
 *
 * DROP reasons are lost frames: ethtool rx_drop_<name>, and their sum is
 * the driver's share of the interface's rx_dropped (the network core adds
 * the frames its own backlog refuses). SKIP reasons are packets that never were a
 * frame for the stack (frames the MAC flagged as corrupt, firmware reports
 * with a bad descriptor, frames that fail software decryption): ethtool
 * rx_skip_<name>, not in rx_dropped. SEQ_GAP is among them: it counts
 * sequence numbers the reorder window gave up waiting for, frames this
 * driver never saw or dropped under a reason of their own.
 *
 * The counters are atomic64_t: they are written from the RX tasklet and
 * from the reorder timer, which may run on another CPU, and read from
 * process context, on 32-bit hosts too. Each counter is exact; a sum taken
 * while frames are being dropped is a value between the sums before and
 * after. A frame that is delivered touches none of them, with one
 * exception: the frame that shows the reorder window has skipped sequence
 * numbers adds those to SEQ_GAP on its way.
 *
 * The reasons are the RTW_STAT_RX_DROP and RTW_STAT_RX_SKIP rows of
 * rtw_ethtool_stats.h, which say what each one counts: RTW_RX_DROP_<ID> and
 * RTW_RX_SKIP_<ID> below, every drop reason, then every skip reason.
 */
enum rtw_rx_drop_reason {
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_DROP(id, name, scope, unit, domain) RTW_RX_DROP_##id,
#include <rtw_ethtool_stats.h>
	RTW_RX_DROP_NUM,	/* the reasons before this one add up to rx_dropped */
	RTW_RX_SKIP_BASE = RTW_RX_DROP_NUM - 1,	/* the next one continues at RTW_RX_DROP_NUM */
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_SKIP(id, name, scope, unit, domain) RTW_RX_SKIP_##id,
#include <rtw_ethtool_stats.h>
	RTW_RX_REASON_NUM
};

struct recv_priv {
	_lock	lock;

#ifdef CONFIG_RECV_THREAD_MODE
	_sema	recv_sema;

#endif

	/* _queue	blk_strms[MAX_RX_NUMBLKS];    */ /* keeping the block ack frame until return ack */
	_queue	free_recv_queue;
	_queue	recv_pending_queue;
	_queue	uc_swdec_pending_queue;


	u8 *pallocated_frame_buf;
	u8 *precv_frame_buf;

	uint free_recvframe_cnt;
	/* of those frames, the ones on defrag queues: counted on the pool's adapter (core/rtw_recv.c defrag_q_park()) */
	ATOMIC_T defrag_parked;

	#if DBG_RX_BH_TRACKING
	u32 rx_bh_stage;
	u32 rx_bh_buf_dq_cnt;
	void *rx_bh_lbuf;
	void *rx_bh_cbuf;
	void *rx_bh_cbuf_data;
	u32 rx_bh_cbuf_dlen;
	u32 rx_bh_cbuf_pos;
	void *rx_bh_cframe;
	#endif

	_adapter	*adapter;

	u32 is_any_non_be_pkts;

	/*
	 * What the RX path took off the air: every frame recv_func() accepted
	 * (management and control frames too, an A-MSDU as one, a frame the
	 * reorder window still holds) and the 802.11 bytes of the data frames.
	 * They feed the traffic statistics (busy detection, power save, the
	 * dynamic mechanisms) and the poll's budget, which follow the radio;
	 * they are not the interface's counters.
	 */
	u64	rx_bytes;
	u64	rx_pkts;
	/*
	 * The interface's rx_packets and rx_bytes: what was handed to the
	 * network stack, one count per MSDU, in Ethernet frame bytes
	 * (rtw_rx_stack_add()). Written wherever a frame is handed over: the
	 * NAPI poll, and the RX walk, a reorder timer or a thread when they
	 * deliver or forward themselves. Hence atomic64_t, as rx_drop_cnt.
	 */
	atomic64_t	rx_stack_pkts;
	atomic64_t	rx_stack_bytes;
	atomic64_t	rx_drop_cnt[RTW_RX_REASON_NUM];	/* rtw_rx_drop(), rtw_rx_dropped() */

	/*
	 * The interfaces that asked for frames with an FCS error in monitor
	 * mode (RTW_MON_FCSFAIL_*, rtw_mon_flags.h). Written under RTNL by
	 * the requests that carry or reset monitor flags (cfg80211's, and a
	 * mode set through the legacy wext ioctl); read once for each frame
	 * by rtw_mon_rx_to(), whose answer both the A-MPDU rule and the
	 * delivery go by, and by ethtool -S (mon_fcsfail_if, mon_fcsfail_vif),
	 * which reports them.
	 */
	u8	mon_fcsfail;

	/*
	 * Monitor radiotap: the MAC appends PHY status to the first MPDU of a
	 * PPDU only. What that MPDU measured is kept here, to tell the MPDUs
	 * that match it and, where rtw_mon_ampdu_reuse asks, to give them its
	 * fields (rtw_mon_ampdu.h): one state for each interface that takes
	 * the frames (enum rtw_mon_ampdu_if), each holding what that
	 * interface's capture holds. Written by fill_radiotap_hdr() only.
	 * mon_ampdu_cnt counts the frames the adapter's interface takes by
	 * what became of them there (enum rtw_mon_ampdu_cnt,
	 * rtw_mon_ampdu_count()); ethtool -S reads it from another context,
	 * hence atomic64_t, as rx_drop_cnt.
	 */
	struct rtw_mon_ampdu mon_ampdu[RTW_MON_AMPDU_IFS];
	atomic64_t	mon_ampdu_cnt[RTW_MON_AMPDU_CNT_NUM];
	/*
	 * The quality values of the frame being walked (rtw_rx_quality.h), and
	 * whether the frames of this transfer get any: rtw_mon_phy_quality as
	 * the walk read it ahead of the transfer's first frame. While it is
	 * set the walk writes the values for every frame, none for one without
	 * a PHY status, before it hands the frame on; the monitor delivery,
	 * which runs inside that walk, reads them only while it is set.
	 */
	struct rtw_rx_qual rx_walk_qual;
	u8	rx_walk_qual_on;
	/*
	 * The monitor session: changed by rtw_mon_ampdu_new_session() where
	 * one begins or ends (a mode change, open and close, a reset of the
	 * driver's state), from process context; read by fill_radiotap_hdr(),
	 * which starts every mon_ampdu state afresh when it changed
	 * (rtw_mon_ampdu_begin()).
	 */
	atomic_t	mon_ampdu_session;
	/*
	 * Monitor frames delivered after the channel was changed that came in
	 * a USB transfer completed before the change: labeled with the channel
	 * of their transfer (rtw_mon_rx_ch()). Written by fill_radiotap_hdr(),
	 * read by ethtool -S (rx_mon_ch_changed).
	 */
	atomic64_t	mon_ch_changed;
	/*
	 * The channel the path was on when the transfer being walked
	 * completed, 0 for a buffer no completion handler filled
	 * (rtw_mon_rx_ch()). Written by the walk ahead of the transfer's first
	 * frame; read by the monitor delivery, which runs inside that walk for
	 * each of its frames.
	 */
	u8	rx_walk_ch;

	u64 dbg_rx_drop_count;
	u64 dbg_rx_ampdu_drop_count;
	u64 dbg_rx_ampdu_forced_indicate_count;
	u64 dbg_rx_ampdu_loss_count;
	u64 dbg_rx_dup_mgt_frame_drop_count;
	u64 dbg_rx_ampdu_window_shift_cnt;
	u64 dbg_rx_conflic_mac_addr_cnt;

	uint  rx_icv_err;
	uint  rx_largepacket_crcerr;
	uint  rx_smallpacket_crcerr;
	uint  rx_middlepacket_crcerr;

	/* data PPDUs whose PHY status was offered in the current window (rtw_rx_physt.h) */
	struct rtw_rx_physt_win rx_physt_gate;

#ifdef CONFIG_USB_HCI
	/* u8 *pallocated_urb_buf; */
	_sema allrxreturnevt;
	uint	ff_hwaddr;
	ATOMIC_T	rx_pending_cnt;
	/*
	 * The bulk-in transfer that completed last filled its buffer, or
	 * ended in an error mid-stream: the next one is not walked
	 * (rtl8814a_rx_xfer_goes_on(), rtl8814a_rx_xfer_cut()). Only the
	 * completion handler writes it, for every completion before it
	 * looks at the transfer, and completions of one pipe do not overlap.
	 * A stop of the pipe clears nothing: what the chip had left to send
	 * may come first when the pipe starts again. An initialization of
	 * the chip clears it (rtl8814a_rx_xfer_restart()), with no transfer
	 * of the pipe in flight: the pipe is started after it.
	 */
	u8	rx_urb_prev_full;
	/*
	 * The time the completion handler dated the transfer being walked
	 * with, 0 for none (rtw_rx_stamp.h). Written by the walk ahead of the
	 * transfer's first frame; read by the monitor delivery, which runs
	 * inside that walk for each of its frames.
	 */
	ktime_t	rx_walk_stamp;
#ifdef CONFIG_RTW_RX_URB_RECOVERY
	/*
	 * The gaps between the dated transfers (rtw_rx_stamp.h): written by
	 * the completion handler while rtw_mon_rx_stamp is on, read by
	 * ethtool -S, both under the lock.
	 */
	struct rtw_rx_stamp_gap rx_stamp_gap;
	spinlock_t rx_stamp_lock;
	struct rtw_rx_urb_stats rx_urb_stats;
	/* resubmits slots parked on recv_buf_pending_queue (usb_ops_linux.c) */
	struct delayed_work rx_urb_retry_work;
	u32 rx_urb_retry_ms;	/* backoff: grown by the retry work, reset when an error streak ends */
	ATOMIC_T rx_urb_err_burst;	/* error completions since the last good one */
	unsigned long rx_urb_flags;	/* RTW_RX_URB_HALT */
	/* a holder that waits for the RX walker bit sleeps here; the walk that gives it up wakes it (usb_rx_walk_hold()) */
	wait_queue_head_t rx_walk_wq;
#endif
#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
	struct rtw_rx_agg rx_agg;
#endif
#ifdef CONFIG_PROC_DEBUG
	/* frames by PHY status and shift (rtl8814a_rxparse.h); written by the RX walk only */
	struct rtl8814a_rx_physt_stat rx_physt_stat;
#endif

#ifdef CONFIG_USB_INTERRUPT_IN_PIPE
#ifdef PLATFORM_LINUX
	PURB	int_in_urb;
#endif

	u8	*int_in_buf;
#endif /* CONFIG_USB_INTERRUPT_IN_PIPE */

#endif
#if defined(PLATFORM_LINUX) || defined(PLATFORM_FREEBSD)
	_tasklet irq_prepare_beacon_tasklet;
	_tasklet recv_tasklet;

	struct sk_buff_head free_recv_skb_queue;
	struct sk_buff_head rx_skb_queue;
#ifdef CONFIG_RTW_NAPI
		struct sk_buff_head rx_napi_skb_queue;
		/*
		 * The task rtw_recv_napi_poll() is walking USB aggregates as right
		 * now; NULL when no walk is on. The poll runs with bottom halves
		 * off and the walk never sleeps, whether it is in softirq context
		 * on top of that task, in a NAPI thread or in a busy-polling
		 * reader: until the walk ends, only the walk and hard interrupts
		 * run as that task. A frame the walk indicates goes on
		 * rx_poll_skbs, which only the walk touches (no lock), and up the
		 * stack when its aggregate is parsed. Any other context queues
		 * its frames on rx_napi_skb_queue for the poll.
		 */
		struct task_struct *rx_poll_task;
		struct sk_buff_head rx_poll_skbs;
		/* a free recv_frame the walk keeps between two frames, so it stays off the free queue */
		union recv_frame *rx_poll_frame;
		/* the walk's last station lookup, good while sta_hash_gen stands */
		struct sta_info *rx_poll_sta;
		u32 rx_poll_sta_gen;
#endif 
#ifdef CONFIG_RX_INDICATE_QUEUE
	_tasklet rx_indicate_tasklet;
	struct ifqueue rx_indicate_queue;
#endif /* CONFIG_RX_INDICATE_QUEUE */

#endif /* defined(PLATFORM_LINUX) || defined(PLATFORM_FREEBSD) */

	u8 *pallocated_recv_buf;
	u8 *precv_buf;    /* 4 alignment */
	_queue	free_recv_buf_queue;
	u32	free_recv_buf_queue_cnt;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI) || defined(CONFIG_USB_HCI)
	_queue	recv_buf_pending_queue;
#endif

#ifdef CONFIG_PCI_HCI
	/* Rx */
	struct rtw_rx_ring	rx_ring[PCI_MAX_RX_QUEUE];
	int rxringcount;	/* size should be PCI_MAX_RX_QUEUE */
	u32	rxbuffersize;
#endif

	/* For display the phy informatiom */
	/* when this interface last answered a class 2 or class 3 frame with a deauthentication (rtw_rx_answer_deauth()); 0: never */
	unsigned long class3_answer_time;

	u8 is_signal_dbg;	/* for debug */
	u8 signal_strength_dbg;	/* for debug */

	u8 signal_strength;
	u8 signal_qual;
	s8 rssi;	/* translate_percentage_to_dbm(ptarget_wlan->network.PhyInfo.SignalStrength); */
	struct rx_raw_rssi raw_rssi_info;
	/* s8 rxpwdb;	 */
	/* int RxSNRdB[2]; */
	/* s8 RxRssi[2]; */
	/* int FalseAlmCnt_all; */


#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
	_timer signal_stat_timer;
	u32 signal_stat_sampling_interval;
	/* u32 signal_stat_converging_constant; */
	struct signal_stat signal_qual_data;
	struct signal_stat signal_strength_data;
#else /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
	struct smooth_rssi_data signal_qual_data;
	struct smooth_rssi_data signal_strength_data;
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
	u16 sink_udpport, pre_rtp_rxseq, cur_rtp_rxseq;

	BOOLEAN store_law_data_flag;
};

/* count a packet that is given up, n of them for a run of lost frames */
static inline void rtw_rx_drop_n(struct recv_priv *recvpriv, enum rtw_rx_drop_reason why, u32 n)
{
	atomic64_add(n, &recvpriv->rx_drop_cnt[why]);
}

static inline void rtw_rx_drop(struct recv_priv *recvpriv, enum rtw_rx_drop_reason why)
{
	rtw_rx_drop_n(recvpriv, why, 1);
}

/* count MSDUs handed to the network stack, bytes of Ethernet frame in all */
static inline void rtw_rx_stack_add(struct recv_priv *recvpriv, u32 pkts, u32 bytes)
{
	atomic64_add(pkts, &recvpriv->rx_stack_pkts);
	atomic64_add(bytes, &recvpriv->rx_stack_bytes);
}

static inline u64 rtw_rx_drop_read(const struct recv_priv *recvpriv, enum rtw_rx_drop_reason why)
{
	return (u64)atomic64_read(&recvpriv->rx_drop_cnt[why]);
}

/* the channel the path was on when a bulk-in transfer completed, kept with the transfer's buffer up to its walk */
#define RTW_RX_XFER_CH(skb)	((skb)->cb[0])

/* 1: an MPDU that matches the first MPDU of the A-MPDU before it gets that one's signal and bandwidth (rtw_mon_ampdu.h) */
extern int rtw_mon_ampdu_reuse;

/*
 * 1: a monitor frame is dated when its USB transfer completes (rtw_rx_stamp.h);
 * the count of the writes of that control, for the gaps a capture reads
 */
extern int rtw_mon_rx_stamp;
extern atomic_t rtw_mon_rx_stamp_gen;

/* monitor mode: count a delivered frame by its class (rtw_mon_ampdu.h) */
static inline void rtw_mon_ampdu_count(struct recv_priv *recvpriv, enum rtw_mon_ampdu_class c)
{
	unsigned int which = rtw_mon_ampdu_counted(c);
	unsigned int i;

#ifndef CONFIG_PROC_DEBUG
	/* their rows are in a debug build only (rtw_ethtool_stats.h) */
	which &= ~RTW_MON_AMPDU_CNT_DEBUG;
#endif
	for (i = 0; which; i++, which >>= 1) {
		if (which & 1)
			atomic64_add(1, &recvpriv->mon_ampdu_cnt[i]);
	}
}

/*
 * A monitor session begins or ends here: the A-MPDU state the receive path
 * holds is of no use after it. The barrier orders the new number before the
 * mode set after it, which the receive path tests before it reads the number
 * (fill_radiotap_hdr()).
 */
static inline void rtw_mon_ampdu_new_session(struct recv_priv *recvpriv)
{
	atomic_inc(&recvpriv->mon_ampdu_session);
	smp_mb();
}

static inline u64 rtw_mon_ampdu_read(const struct recv_priv *recvpriv, enum rtw_mon_ampdu_cnt which)
{
	return (u64)atomic64_read(&recvpriv->mon_ampdu_cnt[which]);
}

/* frames lost: the sum of the DROP reasons */
static inline u64 rtw_rx_dropped(const struct recv_priv *recvpriv)
{
	u64 sum = 0;
	int i;

	for (i = 0; i < RTW_RX_DROP_NUM; i++)
		sum += rtw_rx_drop_read(recvpriv, i);
	return sum;
}

#define RX_BH_STG_UNKNOWN		0
#define RX_BH_STG_HDL_ENTER		1
#define RX_BH_STG_HDL_EXIT		2
#define RX_BH_STG_NEW_BUF		3
#define RX_BH_STG_NEW_FRAME		4
#define RX_BH_STG_NORMAL_RX		5
#define RX_BH_STG_NORMAL_RX_END	6
#define RX_BH_STG_C2H			7
#define RX_BH_STG_C2H_END		8

#if DBG_RX_BH_TRACKING
void rx_bh_tk_set_stage(struct recv_priv *recv, u32 s);
void rx_bh_tk_set_buf(struct recv_priv *recv, void *buf, void *data, u32 dlen);
void rx_bh_tk_set_buf_pos(struct recv_priv *recv, void *pos);
void rx_bh_tk_set_frame(struct recv_priv *recv, void *frame);
void dump_rx_bh_tk(void *sel, struct recv_priv *recv);
#else
#define rx_bh_tk_set_stage(recv, s) do {} while (0)
#define rx_bh_tk_set_buf(recv, buf, data, dlen) do {} while (0)
#define rx_bh_tk_set_buf_pos(recv, pos) do {} while (0)
#define rx_bh_tk_set_frame(recv, frame) do {} while (0)
#define dump_rx_bh_tk(sel, recv) do {} while (0)
#endif

#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
#define rtw_set_signal_stat_timer(recvpriv) _set_timer(&(recvpriv)->signal_stat_timer, (recvpriv)->signal_stat_sampling_interval)
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

struct sta_recv_priv {

	_lock	lock;
	sint	option;

	/* _queue	blk_strms[MAX_RX_NUMBLKS]; */
	_queue defrag_q;	 /* keeping the fragment frame until defrag */
	systime defrag_start;	/* when defrag_q's first fragment arrived */
	u32 defrag_session;	/* the station's session that fragment was looked up in */

	struct	stainfo_rxcache rxcache;
	struct rtw_rx_dup bmc_tid_rxseq[16];
	struct rtw_rx_dup nonqos_rxseq;
	struct rtw_rx_dup nonqos_bmc_rxseq;

	/* uint	sta_rx_bytes; */
	/* uint	sta_rx_pkts; */
	/* uint	sta_rx_fail; */

};


struct recv_buf {
	_list list;

	_lock recvbuf_lock;

	u32	ref_cnt;

	PADAPTER adapter;

	u8	*pbuf;
	u8	*pallocated_buf;

	u32	len;
	u8	*phead;
	u8	*pdata;
	u8	*ptail;
	u8	*pend;

#ifdef CONFIG_USB_HCI
	PURB	purb;
	dma_addr_t dma_transfer_addr;	/* (in) dma addr for transfer_buffer */
	u32 alloc_sz;

	u8  irp_pending;
	int  transfer_len;
#endif

#if defined(PLATFORM_LINUX)
	_pkt *pskb;
#elif defined(PLATFORM_FREEBSD) /* skb solution */
	struct sk_buff *pskb;
#endif
};


/*
	head  ----->

		data  ----->

			payload

		tail  ----->


	end   ----->

	len = (unsigned int )(tail - data);

*/
struct recv_frame_hdr {
	_list	list;
	_pkt *pkt;

	_adapter  *adapter;

	u8 fragcnt;

	int frame_tag;

	struct rx_pkt_attrib attrib;

	uint  len;
	u8 *rx_head;
	u8 *rx_data;
	u8 *rx_tail;
	u8 *rx_end;

	void *precvbuf;


	/*  */
	struct sta_info *psta;
	/*
	 * A data frame: psta->session when the frame was bound to psta
	 * (validate_recv_data_frame()), the association it was taken for.
	 */
	u32 sta_session;

	/* for A-MPDU Rx reordering buffer control */
	struct recv_reorder_ctrl *preorder_ctrl;
	/* when it began to wait in that TID's reorder queue (enqueue_reorder_recvframe()) */
	systime reorder_since;

	/* data frame protected with CCMP or TKIP: the replay state of its key, else NULL */
	struct rtw_rx_key *rx_key;
	/* data frame that has passed decryption: enum rtw_rx_trust, what it may change on its way to the stack */
	u8 trust;

#ifdef CONFIG_WAPI_SUPPORT
	u8 UserPriority;
	u8 WapiTempPN[16];
	u8 WapiSrcAddr[6];
	u8 bWapiCheckPNInDecrypt;
	u8 bIsWaiPacket;
#endif

};


union recv_frame {

	union {
		_list list;
		struct recv_frame_hdr hdr;
		uint mem[RECVFRAME_HDR_ALIGN >> 2];
	} u;

	/* uint mem[MAX_RXSZ>>2]; */

};

bool rtw_rframe_del_wfd_ie(union recv_frame *rframe, u8 ies_offset);

typedef enum _RX_PACKET_TYPE {
	NORMAL_RX,/* Normal rx packet */
	TX_REPORT1,/* CCX */
	TX_REPORT2,/* TX RPT */
	HIS_REPORT,/* USB HISR RPT */
	C2H_PACKET
} RX_PACKET_TYPE, *PRX_PACKET_TYPE;

extern union recv_frame *_rtw_alloc_recvframe(_queue *pfree_recv_queue);   /* get a free recv_frame from pfree_recv_queue */
extern union recv_frame *rtw_alloc_recvframe(_queue *pfree_recv_queue);   /* get a free recv_frame from pfree_recv_queue */
union recv_frame *rtw_alloc_recvframe_rx(struct recv_priv *precvpriv);
#ifdef CONFIG_RTW_NAPI
void rtw_recv_poll_frame_flush(struct recv_priv *precvpriv);

/*
 * Inside the NAPI poll's walk of the USB aggregates: running as the task
 * that walks, and not in a hard interrupt on top of it. A reader on another
 * CPU compares the marker with its own task, so it needs no lock.
 */
static inline bool rtw_recv_in_napi_poll(struct recv_priv *precvpriv)
{
	return READ_ONCE(precvpriv->rx_poll_task) == current && !hardirq_count();
}
#endif
extern void rtw_init_recvframe(union recv_frame *precvframe , struct recv_priv *precvpriv);
extern int	 rtw_free_recvframe(union recv_frame *precvframe, _queue *pfree_recv_queue);

#define rtw_dequeue_recvframe(queue) rtw_alloc_recvframe(queue)
extern int _rtw_enqueue_recvframe(union recv_frame *precvframe, _queue *queue);
extern int rtw_enqueue_recvframe(union recv_frame *precvframe, _queue *queue);

extern void rtw_free_recvframe_queue(_queue *pframequeue,  _queue *pfree_recv_queue);
u32 rtw_free_uc_swdec_pending_queue(_adapter *adapter);
void rtw_rx_park_drop_sta(_adapter *adapter, const struct sta_info *psta);

sint rtw_enqueue_recvbuf_to_head(struct recv_buf *precvbuf, _queue *queue);
sint rtw_enqueue_recvbuf(struct recv_buf *precvbuf, _queue *queue);
struct recv_buf *rtw_dequeue_recvbuf(_queue *queue);

#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
void rtw_reordering_ctrl_timeout_handler(void *pcontext);
#endif

void rx_query_phy_status(union recv_frame *rframe, u8 *phy_stat);
int rtw_inc_and_chk_continual_no_rx_packet(struct sta_info *sta, int tid_index);
void rtw_reset_continual_no_rx_packet(struct sta_info *sta, int tid_index);

#ifdef CONFIG_RECV_THREAD_MODE
thread_return rtw_recv_thread(thread_context context);
#endif

__inline static u8 *get_rxmem(union recv_frame *precvframe)
{
	/* always return rx_head... */
	if (precvframe == NULL)
		return NULL;

	return precvframe->u.hdr.rx_head;
}

__inline static u8 *get_rx_status(union recv_frame *precvframe)
{

	return get_rxmem(precvframe);

}

__inline static u8 *get_recvframe_data(union recv_frame *precvframe)
{

	/* alwasy return rx_data */
	if (precvframe == NULL)
		return NULL;

	return precvframe->u.hdr.rx_data;

}

__inline static u8 *recvframe_push(union recv_frame *precvframe, sint sz)
{
	/* append data before rx_data */

	/* add data to the start of recv_frame
	*
	*      This function extends the used data area of the recv_frame at the buffer
	*      start. rx_data must be still larger than rx_head, after pushing.
	*/

	if (precvframe == NULL)
		return NULL;


	precvframe->u.hdr.rx_data -= sz ;
	if (precvframe->u.hdr.rx_data < precvframe->u.hdr.rx_head) {
		precvframe->u.hdr.rx_data += sz ;
		return NULL;
	}

	precvframe->u.hdr.len += sz;

	return precvframe->u.hdr.rx_data;

}


__inline static u8 *recvframe_pull(union recv_frame *precvframe, sint sz)
{
	/* rx_data += sz; move rx_data sz bytes  hereafter */

	/* used for extract sz bytes from rx_data, update rx_data and return the updated rx_data to the caller */


	if (precvframe == NULL)
		return NULL;


	precvframe->u.hdr.rx_data += sz;

	if (precvframe->u.hdr.rx_data > precvframe->u.hdr.rx_tail) {
		precvframe->u.hdr.rx_data -= sz;
		return NULL;
	}

	precvframe->u.hdr.len -= sz;

	return precvframe->u.hdr.rx_data;

}

__inline static u8 *recvframe_put(union recv_frame *precvframe, sint sz)
{
	/* rx_tai += sz; move rx_tail sz bytes  hereafter */

	/* used for append sz bytes from ptr to rx_tail, update rx_tail and return the updated rx_tail to the caller */
	/* after putting, rx_tail must be still larger than rx_end. */
	unsigned char *prev_rx_tail;

	/* RTW_INFO("recvframe_put: len=%d\n", sz); */

	if (precvframe == NULL)
		return NULL;

	prev_rx_tail = precvframe->u.hdr.rx_tail;

	precvframe->u.hdr.rx_tail += sz;

	if (precvframe->u.hdr.rx_tail > precvframe->u.hdr.rx_end) {
		precvframe->u.hdr.rx_tail -= sz;
		return NULL;
	}

	precvframe->u.hdr.len += sz;

	return precvframe->u.hdr.rx_tail;

}



__inline static u8 *recvframe_pull_tail(union recv_frame *precvframe, sint sz)
{
	/* rmv data from rx_tail (by yitsen) */

	/* used for extract sz bytes from rx_end, update rx_end and return the updated rx_end to the caller */
	/* after pulling, rx_end must be still larger than rx_data. */

	if (precvframe == NULL)
		return NULL;

	precvframe->u.hdr.rx_tail -= sz;

	if (precvframe->u.hdr.rx_tail < precvframe->u.hdr.rx_data) {
		precvframe->u.hdr.rx_tail += sz;
		return NULL;
	}

	precvframe->u.hdr.len -= sz;

	return precvframe->u.hdr.rx_tail;

}


__inline static sint get_recvframe_len(union recv_frame *precvframe)
{
	return precvframe->u.hdr.len;
}


__inline static s32 translate_percentage_to_dbm(u32 SignalStrengthIndex)
{
	s32	SignalPower; /* in dBm. */

	/* Translate to dBm (x=y-100) */
	SignalPower = SignalStrengthIndex - 100;
	return SignalPower;
}

struct sta_info;

extern void _rtw_init_sta_recv_priv(struct sta_recv_priv *psta_recvpriv);

extern void  mgt_dispatcher(_adapter *padapter, union recv_frame *precv_frame);
bool rtw_rx_from_own_addr(_adapter *adapter, const u8 *ta);

u8 adapter_allow_bmc_data_rx(_adapter *adapter);

void rtw_rx_defrag_flush(_adapter *adapter, struct sta_info *psta);
void rtw_rx_reorder_end_drop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl);
void rtw_rx_reorder_bar(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl, u16 start_seq);
void rtw_rx_reorder_begin(struct recv_reorder_ctrl *preorder_ctrl, u16 ssn);
void rtw_rx_key_install(_adapter *adapter, struct rtw_rx_key *key, u8 cipher, u64 rsc, bool pairwise);
void rtw_rx_shared_key_remove(_adapter *adapter, u32 idx);
void rtw_rx_group_key_install(_adapter *adapter, u8 idx, u8 cipher, u64 rsc, const u8 *key, u32 key_len,
			      const u8 *mic, bool rx_state);
void rtw_rx_group_keys_reset(_adapter *adapter);
bool rtw_rx_key_install_sta(_adapter *adapter, struct sta_info *sta, u32 session, bool keyed, u64 rsc);
void rtw_rx_reorder_release(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl);
void rtw_rx_reorder_stop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl);
struct sta_info;
void rtw_rx_reorder_ba_of(struct sta_info *sta, u8 tid, u32 *session, u32 *gen);
int rtw_rx_reorder_stop_ba(_adapter *adapter, struct sta_info *sta, u8 tid, u32 session, u32 gen, int forget_size);
void rtw_rx_key_switch_begin(_adapter *adapter, struct rtw_rx_key *key, u8 gen);
void rtw_rx_key_switch_end(_adapter *adapter, struct sta_info *psta, struct rtw_rx_key *key, u8 gen);
s32 pre_recv_entry(union recv_frame *precvframe, u8 *pphy_status);
void count_rx_stats(_adapter *padapter, union recv_frame *prframe, struct sta_info *sta);
void rtw_rx_answer_deauth(_adapter *adapter, u8 *da, u16 reason);

#endif
