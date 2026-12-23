// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of issue_action_BSSCoexistPacket(): a 20/40 BSS
 * coexistence report is a station's to the AP it is linked with (address 1
 * is the link's BSSID), so only a linked infrastructure station sends it;
 * an AP, an ad hoc or mesh interface and a station with no link send
 * nothing. A linked station sends what it always sent.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int sint;
typedef unsigned int uint;

#define _TRUE 1
#define _FALSE 0
#define BIT(x) (1U << (x))
#define ETH_ALEN 6
#define CONFIG_80211N_HT
#define RTW_INFO(...) do { } while (0)
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define _rtw_memset(d, c, n) memset((d), (c), (n))

typedef struct { int counter; } ATOMIC_T;
#define ATOMIC_READ(v) ((v)->counter)
static inline int ATOMIC_INC_RETURN(ATOMIC_T *v) { return ++v->counter; }
static inline int ATOMIC_CMPXCHG(ATOMIC_T *v, int old, int new_)
{
	int cur = v->counter;

	if (cur == old)
		v->counter = new_;
	return cur;
}
#include "rtw_seq.h"

/* the scanned queue, as include/osdep_service.h has its list (no lock needed here) */
typedef struct _list { struct _list *next, *prev; } _list;
typedef struct { _list queue; int lock; } _queue;
typedef int _irqL;
#define _enter_critical_bh(l, i) do { (void)(l); (void)(i); } while (0)
#define _exit_critical_bh(l, i) do { (void)(l); (void)(i); } while (0)
static inline _list *get_next(_list *l) { return l->next; }
static inline _list *get_list_head(_queue *q) { return &q->queue; }
static inline int rtw_end_of_queue_search(_list *head, _list *p) { return head == p; }
#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - __builtin_offsetof(type, member)))

/* include/wifi.h, include/ieee80211.h: the values the sender writes */
#define _BEACON_IE_OFFSET_ 12
#define _FIXED_IE_LENGTH_ _BEACON_IE_OFFSET_
#define _HT_CAPABILITY_IE_ 45
enum { EID_BSSCoexistence = 72, EID_BSSIntolerantChlReport = 73 };
enum { RTW_WLAN_CATEGORY_PUBLIC = 4 };
enum { ACT_PUBLIC_BSSCOEXIST = 0 };
#define WIFI_ACTION (BIT(7) | BIT(6) | BIT(4))
/* little-endian host, as the frame macros of include/wifi.h read on one */
#define set_frame_sub_type(pbuf, type) \
	do { \
		*(unsigned short *)(pbuf) &= ~(BIT(7) | BIT(6) | BIT(5) | BIT(4) | BIT(3) | BIT(2)); \
		*(unsigned short *)(pbuf) |= (type); \
	} while (0)
#define SetSeqNum(pbuf, num) \
	do { \
		*(unsigned short *)((char *)(pbuf) + 22) = \
			((*(unsigned short *)((char *)(pbuf) + 22)) & (unsigned short)~0xfff0) | \
			(unsigned short)(0xfff0 & ((num) << 4)); \
	} while (0)

struct rtw_ieee80211_hdr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[6], addr2[6], addr3[6];
	u16 seq_ctl;
	u8 addr4[6];
} __attribute__((packed));
struct rtw_ieee80211_hdr_3addr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[6], addr2[6], addr3[6];
	u16 seq_ctl;
} __attribute__((packed));

typedef struct { u32 DSConfig; } NDIS_802_11_CONFIGURATION;
typedef struct {
	u8 MacAddress[6];
	NDIS_802_11_CONFIGURATION Configuration;
	u32 IELength;
	u8 IEs[64];
} WLAN_BSSID_EX;
struct wlan_network { _list list; WLAN_BSSID_EX network; };

struct mlme_priv {
	sint fw_state;
	int num_sta_no_ht;
	int num_FortyMHzIntolerant;
	_queue scanned_queue;
};
struct mlme_ext_info { u8 bwmode_updated; WLAN_BSSID_EX network; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; ATOMIC_T mgnt_seq; };
struct pkt_attrib { int pktlen; int last_txcmdsz; u16 seqnum; };
#define TXDESC_OFFSET 40
#define WLANHDR_OFFSET 64
struct xmit_frame { u8 *buf_addr; struct pkt_attrib attrib; };
struct xmit_priv { int unused; };
struct rf_ctl_t { int ch_waiting; };
typedef struct _adapter {
	struct xmit_priv xmitpriv;
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct rf_ctl_t rfctl;
	u8 mac[6];
} _adapter;

#define get_my_bssid(pnet) ((u8 *)(pnet)->MacAddress)
#define adapter_mac_addr(a) ((a)->mac)
#define adapter_to_rfctl(a) (&(a)->rfctl)
static int rtw_rfctl_is_tx_blocked_by_ch_waiting(struct rf_ctl_t *r) { return r->ch_waiting; }

/* the transmit path: one frame buffer, and what the sender handed over */
static u8 frame_buf[TXDESC_OFFSET + 512];
static struct xmit_frame frame;
static int allocs, sent;
static u8 sent_bytes[3][128];
static int sent_len[3];

static struct xmit_frame *alloc_mgtxmitframe(struct xmit_priv *x)
{
	(void)x;
	allocs++;
	memset(frame_buf, 0xa5, sizeof(frame_buf));
	frame.buf_addr = frame_buf;
	return &frame;
}

static void update_mgntframe_attrib(_adapter *a, struct pkt_attrib *p)
{
	(void)a;
	memset(p, 0, sizeof(*p));
}

static void dump_mgntframe(_adapter *a, struct xmit_frame *f)
{
	(void)a;
	if (sent < 3 && f->attrib.last_txcmdsz <= (int)sizeof(sent_bytes[0])) {
		memcpy(sent_bytes[sent], f->buf_addr + TXDESC_OFFSET, f->attrib.last_txcmdsz);
		sent_len[sent] = f->attrib.last_txcmdsz;
	}
	sent++;
}

/* the element of id index in the limit bytes at pbuf, as core/rtw_ieee80211.c finds it */
static u8 *rtw_get_ie(const u8 *pbuf, sint index, sint *len, sint limit)
{
	sint i = 0;

	*len = 0;
	while (i + 2 <= limit) {
		if (i + 2 + pbuf[i + 1] > limit)
			return NULL;
		if (pbuf[i] == index) {
			*len = pbuf[i + 1];
			return (u8 *)&pbuf[i];
		}
		i += 2 + pbuf[i + 1];
	}
	return NULL;
}

#include RTW_EXTRACT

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

static const u8 BSSID[6] = { 0x02, 0, 0, 0, 0, 0x01 };
static const u8 OWN[6] = { 0x02, 0, 0, 0, 0, 0x02 };

static _adapter ad;
static struct wlan_network nets[2];

/* a legacy BSS on channel 6 and an HT BSS on channel 1 in the scan results */
static void world(sint fw_state, int no_ht, int intolerant)
{
	_list *head;
	int i;

	memset(&ad, 0, sizeof(ad));
	ad.mlmepriv.fw_state = fw_state;
	ad.mlmepriv.num_sta_no_ht = no_ht;
	ad.mlmepriv.num_FortyMHzIntolerant = intolerant;
	memcpy(ad.mlmeextpriv.mlmext_info.network.MacAddress, BSSID, 6);
	memcpy(ad.mac, OWN, 6);
	head = &ad.mlmepriv.scanned_queue.queue;
	head->next = head->prev = head;
	for (i = 0; i < 2; i++) {
		struct wlan_network *w = &nets[i];
		u8 *ie = w->network.IEs + _FIXED_IE_LENGTH_;

		memset(w, 0, sizeof(*w));
		w->network.Configuration.DSConfig = i == 0 ? 6 : 1;
		ie[0] = 1;	/* supported rates */
		ie[1] = 1;
		ie[2] = 0x82;
		w->network.IELength = _FIXED_IE_LENGTH_ + 3;
		if (i == 1) {
			ie[3] = _HT_CAPABILITY_IE_;
			ie[4] = 26;
			w->network.IELength += 2 + 26;
		}
		w->list.prev = head->prev;
		w->list.next = head;
		head->prev->next = &w->list;
		head->prev = &w->list;
	}
	allocs = sent = 0;
	memset(sent_bytes, 0, sizeof(sent_bytes));
	memset(sent_len, 0, sizeof(sent_len));
}

/* the end of a scan calls the sender three times */
static void scan_done(void)
{
	issue_action_BSSCoexistPacket(&ad);
	issue_action_BSSCoexistPacket(&ad);
	issue_action_BSSCoexistPacket(&ad);
}

/* the report a linked station sends: header to the link's BSSID, then the body */
static int expected(u8 *out, u16 seq, int with_channels)
{
	static const u8 body[] = { RTW_WLAN_CATEGORY_PUBLIC, ACT_PUBLIC_BSSCOEXIST, EID_BSSCoexistence, 1, 0x04 };
	static const u8 report[] = { EID_BSSIntolerantChlReport, 2, 0, 6 };
	int n = 0;

	out[n++] = 0xd0;	/* management, action */
	out[n++] = 0x00;
	out[n++] = 0;
	out[n++] = 0;
	memcpy(out + n, BSSID, 6);
	n += 6;
	memcpy(out + n, OWN, 6);
	n += 6;
	memcpy(out + n, BSSID, 6);
	n += 6;
	out[n++] = (u8)((seq << 4) & 0xf0);
	out[n++] = (u8)(seq >> 4);
	memcpy(out + n, body, sizeof(body));
	n += sizeof(body);
	if (with_channels) {
		memcpy(out + n, report, sizeof(report));
		n += sizeof(report);
	}
	return n;
}

static void test_linked_station_unchanged(void)
{
	u8 want[64];
	int i, n;

	/* a non-HT BSS seen: the 20 MHz request and the channel of the legacy BSS, three times */
	world(WIFI_STATION_STATE | WIFI_ASOC_STATE, 1, 0);
	scan_done();
	CHECK(sent == 3 && allocs == 3, "linked station: %d frames sent, %d taken, not 3", sent, allocs);
	for (i = 0; i < 3 && i < sent; i++) {
		n = expected(want, (u16)(i + 1), 1);
		CHECK(sent_len[i] == n && memcmp(sent_bytes[i], want, n) == 0,
		      "linked station: frame %d differs (%d bytes, want %d)", i + 1, sent_len[i], n);
	}

	/* the end of a scan may come before the survey state is cleared: the same three */
	world(WIFI_STATION_STATE | WIFI_ASOC_STATE | WIFI_SITE_MONITOR, 1, 0);
	scan_done();
	CHECK(sent == 3 && allocs == 3, "linked station, survey state still set: %d frames sent, %d taken, not 3",
	      sent, allocs);

	/* a 40 MHz intolerant BSS only: the 20 MHz request without a channel report */
	world(WIFI_STATION_STATE | WIFI_ASOC_STATE, 0, 1);
	scan_done();
	CHECK(sent == 3, "linked station, intolerant BSS: %d frames, not 3", sent);
	for (i = 0; i < 3 && i < sent; i++) {
		n = expected(want, (u16)(i + 1), 0);
		CHECK(sent_len[i] == n && memcmp(sent_bytes[i], want, n) == 0,
		      "linked station, intolerant BSS: frame %d differs (%d bytes, want %d)", i + 1, sent_len[i], n);
	}

	/* nothing to report: nothing, as before */
	world(WIFI_STATION_STATE | WIFI_ASOC_STATE, 0, 0);
	scan_done();
	CHECK(sent == 0 && allocs == 0, "linked station, nothing to report: %d frames", sent);

	/* the width already updated, or the channel waiting: nothing, as before */
	world(WIFI_STATION_STATE | WIFI_ASOC_STATE, 1, 1);
	ad.mlmeextpriv.mlmext_info.bwmode_updated = _TRUE;
	scan_done();
	CHECK(sent == 0, "linked station, width updated: %d frames", sent);
	world(WIFI_STATION_STATE | WIFI_ASOC_STATE, 1, 1);
	ad.rfctl.ch_waiting = 1;
	scan_done();
	CHECK(sent == 0, "linked station, channel waiting: %d frames", sent);
}

/* every interface that is not a station linked to its AP: no frame, no buffer, no sequence number */
static void test_no_link_no_report(void)
{
	static const struct { sint state; const char *what; } c[] = {
		{ WIFI_AP_STATE | WIFI_ASOC_STATE, "AP" },
		{ WIFI_ADHOC_STATE | WIFI_ASOC_STATE, "ad hoc" },
		{ WIFI_ADHOC_MASTER_STATE | WIFI_ASOC_STATE, "ad hoc master" },
		{ WIFI_MESH_STATE | WIFI_ASOC_STATE, "mesh point" },
		{ WIFI_STATION_STATE, "station with no link" },
		{ WIFI_STATION_STATE | WIFI_UNDER_LINKING, "station still linking" },
		{ WIFI_NULL_STATE, "no mode" },
	};
	unsigned int i;

	for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
		world(c[i].state, 1, 1);
		scan_done();
		CHECK(sent == 0 && allocs == 0 && ATOMIC_READ(&ad.mlmeextpriv.mgnt_seq) == 0,
		      "%s: %d frames sent, %d buffers, sequence at %d", c[i].what, sent, allocs,
		      ATOMIC_READ(&ad.mlmeextpriv.mgnt_seq));
	}
}

int main(void)
{
	test_linked_station_unchanged();
	test_no_link_no_report();
	printf("bsscoex-tx-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
