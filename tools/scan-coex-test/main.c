// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of collect_bss_info(), the scan's parse of a beacon, for
 * the two counts it keeps for a station's own 20/40 BSS coexistence report.
 * With wifi_spec, and until the BSS's width has been updated, a scan counts
 * each BSS whose HT capabilities carry the 40 MHz intolerant bit and each
 * BSS without HT capabilities, on any interface that is not an AP: an AP's
 * counts are of its own associated stations and its scan leaves them as
 * they are. Without wifi_spec nothing is counted. On every interface the
 * BSS is still taken into the scan results as before.
 *
 * Little-endian host, as the frame macros of include/wifi.h read on one.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "rtw_rx_ie.h"

typedef int sint;
typedef unsigned int uint;
typedef uintptr_t SIZE_PTR;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define BIT(x) (1U << (x))
#define ETH_ALEN 6
#define PLATFORM_LINUX
#define CONFIG_80211N_HT
#define cpu_to_le16(x) (x)
#define le16_to_cpu(x) (x)
#define le32_to_cpu(x) (x)
#define RTW_INFO(...) do { } while (0)
#define RTW_DBG_DUMP(...) do { } while (0)
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
#define _rtw_memset(d, c, n) memset((d), (c), (n))

#include SCAN_TYPES

/* the fields of the adapter the cut-out code reads, as the driver names them */
typedef struct { u8 NumTotalRFPath; } HAL_DATA_TYPE;
struct registry_priv { u8 wifi_spec; };
struct mlme_ext_info { u8 bwmode_updated; };
struct mlme_ext_priv { u8 cur_channel; struct mlme_ext_info mlmext_info; };
struct mlme_priv { sint fw_state; int num_FortyMHzIntolerant; int num_sta_no_ht; };
typedef struct _adapter {
	struct registry_priv registrypriv;
	struct mlme_ext_priv mlmeextpriv;
	struct mlme_priv mlmepriv;
	void *HalData;
} _adapter;
#define GET_HAL_DATA(a) ((HAL_DATA_TYPE *)((a)->HalData))

union recv_frame {
	union {
		struct {
			u8 *rx_data;
			u32 len;
			struct {
				u8 data_rate;
				struct {
					s8 recv_signal_power;
					u8 signal_quality;
					u8 signal_strength;
					s8 rx_snr[4];
				} phy_info;
			} attrib;
		} hdr;
	} u;
};

static int absorbed;
static void rtw_absorb_ssid_ifneed(_adapter *a, WLAN_BSSID_EX *b, u8 *f) { (void)a; (void)b; (void)f; absorbed++; }
static u8 rtw_get_oper_ch(_adapter *a) { return a->mlmeextpriv.cur_channel; }

/* declared once without inline, so the definitions cut out below are external */
bool match_ranges(u16 EID, u32 value);
u8 *rtw_get_ie(const u8 *pbuf, sint index, sint *len, sint limit);
u8 collect_bss_info(_adapter *padapter, union recv_frame *precv_frame, WLAN_BSSID_EX *bssid);

#include SCAN_FNS

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; \
	printf("FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #c, where); } } while (0)
static const char *where = "";

enum ht { NO_HT, HT, HT_INTOLERANT, HT_SHORT };

/* a beacon on channel 6: header, fixed fields, SSID "coex1", rates, DS, and the HT element asked for */
static size_t beacon(u8 *f, enum ht ht)
{
	static const u8 fixed[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0x64, 0x00, 0x01, 0x00 };
	static const u8 ies[] = {
		0, 5, 'c', 'o', 'e', 'x', '1',
		1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24,
		3, 1, 6,
	};
	size_t n = 0;

	memset(f, 0, 256);
	f[0] = 0x80;				/* beacon */
	memset(f + 4, 0xff, 6);			/* address 1 */
	memcpy(f + 10, "\x02\x00\x00\x00\x00\x07", 6);	/* address 2 */
	memcpy(f + 16, "\x02\x00\x00\x00\x00\x07", 6);	/* address 3 */
	n = 24;
	memcpy(f + n, fixed, sizeof(fixed));
	n += sizeof(fixed);
	memcpy(f + n, ies, sizeof(ies));
	n += sizeof(ies);
	if (ht == HT || ht == HT_INTOLERANT) {
		f[n] = 45;
		f[n + 1] = 26;
		f[n + 2] = 0x0c;		/* HT capabilities info, low byte */
		f[n + 3] = ht == HT_INTOLERANT ? 0x40 : 0x00;	/* bit 14: 40 MHz intolerant */
		n += 2 + 26;
	} else if (ht == HT_SHORT) {
		f[n] = 45;
		f[n + 1] = 1;			/* too short for the capabilities info */
		f[n + 2] = 0x00;
		n += 3;
	}
	return n;
}

struct run {
	u8 ret;
	int intolerant, no_ht;
	WLAN_BSSID_EX bss;
};

static void scan(struct run *r, sint fw_state, u8 wifi_spec, u8 bwmode_updated, enum ht ht,
		 int intolerant_before, int no_ht_before)
{
	static u8 frame[256] __attribute__((aligned(4)));
	static HAL_DATA_TYPE hal = { .NumTotalRFPath = 2 };
	_adapter a;
	union recv_frame rf;

	memset(&a, 0, sizeof(a));
	memset(&rf, 0, sizeof(rf));
	a.HalData = &hal;
	a.registrypriv.wifi_spec = wifi_spec;
	a.mlmeextpriv.cur_channel = 6;
	a.mlmeextpriv.mlmext_info.bwmode_updated = bwmode_updated;
	a.mlmepriv.fw_state = fw_state;
	a.mlmepriv.num_FortyMHzIntolerant = intolerant_before;
	a.mlmepriv.num_sta_no_ht = no_ht_before;
	rf.u.hdr.rx_data = frame;
	rf.u.hdr.len = beacon(frame, ht);
	rf.u.hdr.attrib.data_rate = DESC_RATE11M + 1;
	r->ret = collect_bss_info(&a, &rf, &r->bss);
	r->intolerant = a.mlmepriv.num_FortyMHzIntolerant;
	r->no_ht = a.mlmepriv.num_sta_no_ht;
}

/* the BSS is taken into the scan results whatever the interface's role */
static void bss_taken(const struct run *r)
{
	CHECK(r->ret == _SUCCESS);
	CHECK(r->bss.Ssid.SsidLength == 5 && memcmp(r->bss.Ssid.Ssid, "coex1", 5) == 0);
	CHECK(r->bss.Configuration.DSConfig == 6);
	CHECK(r->bss.Configuration.BeaconPeriod == 100);
	CHECK(r->bss.InfrastructureMode == Ndis802_11Infrastructure);
	CHECK(memcmp(r->bss.MacAddress, "\x02\x00\x00\x00\x00\x07", 6) == 0);
}

static const struct { const char *name; sint state; } roles[] = {
	{ "station", WIFI_STATION_STATE },
	{ "linked station", WIFI_STATION_STATE | WIFI_ASOC_STATE },
	{ "ad hoc", WIFI_ADHOC_STATE },
	{ "ad hoc master", WIFI_ADHOC_MASTER_STATE },
	{ "mesh", WIFI_MESH_STATE },
	{ "no role", WIFI_NULL_STATE },
	{ "AP", WIFI_AP_STATE },
	{ "AP, started", WIFI_AP_STATE | WIFI_ASOC_STATE },
};

/* not an AP: an intolerant BSS and a BSS without HT are counted once each */
static void test_not_ap_counts(void)
{
	struct run r;
	size_t i;

	for (i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
		int ap = (roles[i].state & WIFI_AP_STATE) != 0;

		where = roles[i].name;
		scan(&r, roles[i].state, 1, 0, HT_INTOLERANT, 0, 0);
		bss_taken(&r);
		CHECK(r.intolerant == (ap ? 0 : 1));
		CHECK(r.no_ht == 0);
		scan(&r, roles[i].state, 1, 0, NO_HT, 0, 0);
		bss_taken(&r);
		CHECK(r.intolerant == 0);
		CHECK(r.no_ht == (ap ? 0 : 1));
		scan(&r, roles[i].state, 1, 0, HT_SHORT, 0, 0);
		bss_taken(&r);
		CHECK(r.intolerant == 0);
		CHECK(r.no_ht == (ap ? 0 : 1));
		scan(&r, roles[i].state, 1, 0, HT, 0, 0);
		bss_taken(&r);
		CHECK(r.intolerant == 0 && r.no_ht == 0);
	}
}

/* an AP's counts are of its associated stations: its scan leaves them as they are */
static void test_ap_keeps_its_counts(void)
{
	struct run r;

	where = "AP with counts";
	scan(&r, WIFI_AP_STATE | WIFI_ASOC_STATE, 1, 0, HT_INTOLERANT, 2, 3);
	bss_taken(&r);
	CHECK(r.intolerant == 2 && r.no_ht == 3);
	scan(&r, WIFI_AP_STATE | WIFI_ASOC_STATE, 1, 0, NO_HT, 2, 3);
	CHECK(r.intolerant == 2 && r.no_ht == 3);
	where = "station with counts";
	scan(&r, WIFI_STATION_STATE, 1, 0, HT_INTOLERANT, 2, 3);
	CHECK(r.intolerant == 3 && r.no_ht == 3);
}

/* without wifi_spec, or once the width is updated, no interface counts anything */
static void test_nothing_counted(void)
{
	struct run r;
	size_t i;

	for (i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
		where = roles[i].name;
		scan(&r, roles[i].state, 0, 0, HT_INTOLERANT, 0, 0);
		bss_taken(&r);
		CHECK(r.intolerant == 0 && r.no_ht == 0);
		scan(&r, roles[i].state, 0, 0, NO_HT, 0, 0);
		CHECK(r.intolerant == 0 && r.no_ht == 0);
		scan(&r, roles[i].state, 1, 1, HT_INTOLERANT, 0, 0);
		bss_taken(&r);
		CHECK(r.intolerant == 0 && r.no_ht == 0);
		scan(&r, roles[i].state, 1, 1, NO_HT, 0, 0);
		CHECK(r.intolerant == 0 && r.no_ht == 0);
	}
}

int main(void)
{
	test_not_ap_counts();
	test_ap_keeps_its_counts();
	test_nothing_counted();
	CHECK(absorbed == 0);
	printf("scan-coex-test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
