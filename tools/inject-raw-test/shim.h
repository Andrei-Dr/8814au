/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the functions cut out of the driver (xmit_extract.h, mlme_extract.h)
 * need around them on the build host; what the injection entry
 * (entry_extract.h) calls is in entry.h. Every value copied from a driver
 * header is checked against that header by the Makefile (raw-sites); the
 * radiotap values are the ones of the radiotap standard.
 */
#ifndef INJECT_RAW_SHIM_H
#define INJECT_RAW_SHIM_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint64_t u64;

#define _TRUE	1
#define _FALSE	0
#define _SUCCESS	1
#define _FAIL	0
#define ETH_ALEN	6

#define rtw_min(a, b)	((a) > (b) ? (b) : (a))
#define rtw_max(a, b)	((a) > (b) ? (a) : (b))
#define _rtw_memcpy(d, s, n)	memcpy(d, s, n)
#define _rtw_memset(d, c, n)	memset(d, c, n)

/* the tests run on little-endian build hosts only (main() checks) */
#define le16_to_cpu(v)	(v)
#define cpu_to_le16(v)	(v)

/* include/wifi.h */
#define WLAN_HDR_A3_LEN	24
#define GetAddr1Ptr(pbuf)	((unsigned char *)(pbuf) + 4)
#define get_addr2_ptr(pbuf)	((unsigned char *)(pbuf) + 10)
static inline int IS_MCAST(const u8 *da)
{
	return (*da & 0x01) ? _TRUE : _FALSE;
}
static inline u16 shim_le16_at(const u8 *p)
{
	u16 v;

	memcpy(&v, p, sizeof(v));
	return v;
}
#define GetSequence(pbuf)	(shim_le16_at((const u8 *)(pbuf) + 22) >> 4)

/* include/ieee80211.h */
#define RTW_IEEE80211_FCTL_FTYPE	0x000c
#define RTW_IEEE80211_FTYPE_CTL		0x0004
struct rtw_ieee80211_hdr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[ETH_ALEN];
	u8 addr2[ETH_ALEN];
	u8 addr3[ETH_ALEN];
	u16 seq_ctl;
};
enum {
	RATEID_IDX_GN_N2SS = 4,
	RATEID_IDX_GN_N1SS = 5,
	RATEID_IDX_VHT_2SS = 9,
	RATEID_IDX_VHT_1SS = 10,
	RATEID_IDX_VHT_3SS = 13,
	RATEID_IDX_BGN_3SS = 14,
	RATEID_IDX_BGN_4SS = 15,
	RATEID_IDX_VHT_4SS = 16,
};
#define WIRELESS_11B	1
#define WIRELESS_11G	2

/* enum MGN_RATE and the IS_*_RATE() tests, cut from include/ieee80211.h */
#include "rate_extract.h"

/* include/rtw_rf.h, include/cmn_info/rtw_sta_info.h */
#define BAND_ON_2_4G	0
#define BAND_ON_5G	1
enum {
	CHANNEL_WIDTH_20 = 0,
	CHANNEL_WIDTH_40 = 1,
	CHANNEL_WIDTH_80 = 2,
	CHANNEL_WIDTH_160 = 3,
};

/* include/rtw_xmit.h, for the 8814AU */
#define TXDESC_SIZE		40
#define PACKET_OFFSET_SZ	8
#define TXDESC_OFFSET		(TXDESC_SIZE + PACKET_OFFSET_SZ)
#define WLANHDR_OFFSET		64
#define XMIT_EXTBUF_ALLOC_SZ	2048
#define XMIT_EXTBUF_SHARE_SZ	7680
#define NR_XMIT_EXTBUFF		32
#define DATA_FRAMETAG		0x01
#define MGNT_FRAMETAG		0x03

/* include/hal_com.h */
#define QSLT_MGNT		0x12

/* the layout of a shared transfer, which struct xmit_priv holds */
#include "rtw_mgnt_agg.h"

/* the radiotap fields the entry reads (net/ieee80211_radiotap.h) */
#define IEEE80211_RADIOTAP_F_TX_NOACK		0x0008
#define IEEE80211_RADIOTAP_MCS_HAVE_BW		0x01
#define IEEE80211_RADIOTAP_MCS_HAVE_MCS		0x02
#define IEEE80211_RADIOTAP_MCS_HAVE_GI		0x04
#define IEEE80211_RADIOTAP_MCS_HAVE_FEC		0x10
#define IEEE80211_RADIOTAP_MCS_HAVE_STBC	0x20
#define IEEE80211_RADIOTAP_MCS_BW_MASK		0x03
#define IEEE80211_RADIOTAP_MCS_BW_40		1
#define IEEE80211_RADIOTAP_MCS_SGI		0x04
#define IEEE80211_RADIOTAP_MCS_FEC_LDPC		0x10
#define IEEE80211_RADIOTAP_MCS_STBC_MASK	0x60
#define IEEE80211_RADIOTAP_MCS_STBC_SHIFT	5
#define IEEE80211_RADIOTAP_VHT_KNOWN_STBC	0x0001
#define IEEE80211_RADIOTAP_VHT_KNOWN_GI		0x0004
#define IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH	0x0040
#define IEEE80211_RADIOTAP_VHT_FLAG_STBC	0x01
#define IEEE80211_RADIOTAP_VHT_FLAG_SGI		0x04
#define IEEE80211_RADIOTAP_CODING_LDPC_USER0	0x01
/* and those the injection's field reader and its ignored requests name (the same in Linux 6.1 and 6.12) */
#define IEEE80211_RADIOTAP_FLAGS		1
#define IEEE80211_RADIOTAP_RATE			2
#define IEEE80211_RADIOTAP_TX_ATTENUATION	8
#define IEEE80211_RADIOTAP_DB_TX_ATTENUATION	9
#define IEEE80211_RADIOTAP_DBM_TX_POWER		10
#define IEEE80211_RADIOTAP_ANTENNA		11
#define IEEE80211_RADIOTAP_TX_FLAGS		15
#define IEEE80211_RADIOTAP_RTS_RETRIES		16
#define IEEE80211_RADIOTAP_DATA_RETRIES		17
#define IEEE80211_RADIOTAP_MCS			19
#define IEEE80211_RADIOTAP_VHT			21
#define IEEE80211_RADIOTAP_F_SHORTPRE		0x02
#define IEEE80211_RADIOTAP_F_FCS		0x10
#define IEEE80211_RADIOTAP_F_TX_CTS		0x0002
#define IEEE80211_RADIOTAP_F_TX_RTS		0x0004
#define IEEE80211_RADIOTAP_MCS_HAVE_FMT		0x08
#define IEEE80211_RADIOTAP_MCS_FMT_GF		0x08
#define IEEE80211_RADIOTAP_MCS_BW_20L		2
#define IEEE80211_RADIOTAP_MCS_BW_20U		3
#define IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID	0x0080
#define IEEE80211_RADIOTAP_VHT_KNOWN_PARTIAL_AID	0x0100

static inline u16 get_unaligned_le16(const void *p)
{
	const u8 *b = p;

	return (u16)(b[0] | b[1] << 8);
}

/* the HAL state the rate resolver reads */
typedef struct {
	u8 current_band_type;
	u8 current_channel_bw;
	u8 tx_nss;
	/* and those the descriptor's sub-channel mapping reads: where the primary channel is */
	u8 nCur40MhzPrimeSC;
	u8 nCur80MhzPrimeSC;
} HAL_DATA_TYPE, *PHAL_DATA_TYPE;

typedef struct shim_adapter _adapter;
typedef struct shim_adapter *PADAPTER;
#define RTW_INFO(...)	((void)0)

#define GET_HAL_DATA(a)		(&(a)->hal)
#define GET_HAL_TX_NSS(a)	(GET_HAL_DATA(a)->tx_nss)

/* the attributes the cut functions set */
struct pkt_attrib {
	u8 rate;
	u8 raid;
	u8 ht_en;
	u8 bwmode;
	u8 sgi;
	u8 ldpc;
	u8 stbc;
	u8 retry_ctrl;
	u32 pktlen;
	u32 last_txcmdsz;
	u16 seqnum;
	u8 ra[ETH_ALEN];
	u8 ta[ETH_ALEN];
	u8 vcs_mode;
	u16 txbf_p_aid;
	u16 txbf_g_id;
	struct {
		u8 injected;
		u8 qsel;
		u8 retry_limit;
		u8 keep_seq;
		u8 sc;
	} inject;
};

struct xmit_buf {
	u32 share_over;
	struct sk_buff *inject_tstamp;
};

struct xmit_frame {
	_adapter *padapter;
	u8 *buf_addr;
	struct xmit_buf *pxmitbuf;
	int frame_tag;
	struct pkt_attrib attrib;
};

/* include/rtw_xmit.h: what the injection entry (entry.h) reads and writes of the xmit state */
typedef int _lock;
typedef int _irqL;
typedef long ATOMIC_T;
struct xmit_priv {
	u8 mon_agg_open;
	u8 mon_agg_inflight;
	_lock mon_agg_lock;
	struct xmit_frame *mon_agg_first;
	struct xmit_frame mon_agg_frame;
	struct rtw_mgnt_agg_layout mon_agg_layout;
	ATOMIC_T mon_agg_over;
	unsigned int free_xmit_extbuf_cnt;
	u64 tx_bytes;
	u64 tx_pkts;
	u64 tx_drop;
	ATOMIC_T tx_inject_req_ignored;
};

struct net_device;

struct shim_adapter {
	HAL_DATA_TYPE hal;
	struct xmit_priv xmitpriv;
	struct {
		u8 mon_alone;
	} dvobj;
	/* core/rtw_rf.h, struct rf_ctl_t: the tuned channel is in the channel plan in force */
	struct {
		u8 oper_ch_in_set;
	} rfctl;
	struct net_device *pnetdev;
	u8 bup;
	u8 hw_init;
	u8 cannot_tx;
};

/* the management defaults the entry starts from: marked, so that the tests see what was left alone */
#define SHIM_DEFAULT_RATE	0xee
#define SHIM_DEFAULT_RAID	0xdd
#define SHIM_LEGACY_RAID_B	0xb0
#define SHIM_LEGACY_RAID_G	0xa0

/* what a pooled frame may still hold from the frame before it, in the fields the management defaults leave alone */
#define SHIM_STALE	0xa5

static inline void update_monitor_frame_attrib(_adapter *padapter, struct pkt_attrib *pattrib)
{
	(void)padapter;
	memset(pattrib, 0, sizeof(*pattrib));
	pattrib->rate = SHIM_DEFAULT_RATE;
	pattrib->raid = SHIM_DEFAULT_RAID;
	pattrib->bwmode = CHANNEL_WIDTH_20;
	pattrib->seqnum = 0x0abc;
	/* the driver's update_monitor_frame_attrib() does not touch these: the injection must set them */
	pattrib->vcs_mode = SHIM_STALE;
	pattrib->txbf_p_aid = SHIM_STALE;
	pattrib->txbf_g_id = SHIM_STALE;
	pattrib->inject.sc = SHIM_STALE;
}

/* include/basic_types.h: a field of a little-endian 32-bit descriptor word */
#define SET_BITS_TO_LE_4BYTE(p, off, len, v) \
	do { \
		u8 *_p = (u8 *)(p); \
		u32 _w = (u32)_p[0] | (u32)_p[1] << 8 | (u32)_p[2] << 16 | (u32)_p[3] << 24; \
		u32 _m = ((len) == 32 ? 0xffffffffu : ((1u << (len)) - 1)) << (off); \
		_w = (_w & ~_m) | (((u32)(v) << (off)) & _m); \
		_p[0] = (u8)_w; _p[1] = (u8)(_w >> 8); _p[2] = (u8)(_w >> 16); _p[3] = (u8)(_w >> 24); \
	} while (0)

static inline u8 rtw_get_mgntframe_raid(_adapter *padapter, unsigned char network_type)
{
	(void)padapter;
	return network_type == WIRELESS_11B ? SHIM_LEGACY_RAID_B : SHIM_LEGACY_RAID_G;
}

#endif /* INJECT_RAW_SHIM_H */
