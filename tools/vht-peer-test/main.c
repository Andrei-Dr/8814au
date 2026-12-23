// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of what a peer's VHT fields do to its station entry:
 * the rate bitmap built from its MCS map, and an operating mode
 * notification. The functions are the driver's own text, cut out of
 * core/rtw_vht.c (extract.sh); this file supplies only what they call.
 *
 *   rtw_vht_mcs_map_to_bitmap(): every map, one to four streams, against a
 *   model of the field; each stream's rates sit ten bits above the last,
 *   in 64 bits, a fourth stream's too.
 *
 *   rtw_process_vht_op_mode_notify(): every notification byte, on links
 *   and entries with and without VHT, on several widths (of the link, the
 *   chip and the registry) and stream counts. An entry that is not VHT keeps its width and its map and asks
 *   no rate update, whatever the notification says; on a VHT link a VHT
 *   entry takes the width named (no wider than the link, only one the
 *   chip and the registry allow) and the streams named (no more than we
 *   send), rebuilt from the map of its association.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#define _FALSE 0
#define _TRUE 1
#define RTW_INFO(...) do { } while (0)

struct vht_priv {
	u8 vht_option;
	u8 vht_mcs_map[2];
	u8 vht_mcs_map_cap[2];
};
struct sta_cmn {
	u8 bw_mode;
};
struct sta_info {
	struct sta_cmn cmn;
	struct vht_priv vhtpriv;
};
struct mlme_priv {
	struct vht_priv vhtpriv;
};
struct mlme_ext_priv {
	u8 cur_bwmode;
};
struct registry_priv {
	u8 bw_mode;
};
typedef struct adapter {
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct registry_priv registrypriv;
	u8 hal_tx_nss;
	u8 hal_bw_max;
} _adapter;

#define adapter_to_regsty(a) (&(a)->registrypriv)
#define GET_HAL_TX_NSS(a) ((a)->hal_tx_nss)

static bool hal_is_bw_support(_adapter *a, u8 bw)
{
	return bw <= a->hal_bw_max;
}

static int _rtw_memcmp(const void *a, const void *b, u32 n)
{
	return memcmp(a, b, n) ? _FALSE : _TRUE;
}

static void _rtw_memcpy(void *d, const void *s, u32 n)
{
	memcpy(d, s, n);
}

static int ra_info_calls, ra_mask_calls;
static struct sta_info *ra_mask_sta;

static void rtw_hal_update_sta_ra_info(_adapter *a, struct sta_info *psta)
{
	(void)a;
	(void)psta;
	ra_info_calls++;
}

static u8 rtw_dm_ra_mask_wk_cmd(_adapter *a, u8 *psta)
{
	(void)a;
	ra_mask_sta = (struct sta_info *)psta;
	ra_mask_calls++;
	return 1;
}

#include "vht_extract.h"

static unsigned long checks, failures;

#define CHECK(cond, ...) do {						\
	checks++;							\
	if (!(cond)) {							\
		failures++;						\
		if (failures <= 20) {					\
			printf("FAIL %s:%d: ", __func__, __LINE__);	\
			printf(__VA_ARGS__);				\
			printf("\n");					\
		}							\
	}								\
} while (0)

/* the rates of one stream's two-bit field: MCS 0-7, 0-8, 0-9, or none */
static u64 field_rates(unsigned int f)
{
	static const u64 rates[4] = { 0x00ff, 0x01ff, 0x03ff, 0 };

	return rates[f & 3];
}

static void test_bitmap(void)
{
	unsigned int m, nss, s;

	for (m = 0; m <= 0xffff; m++) {
		for (nss = 1; nss <= 4; nss++) {
			u8 map[2] = { m & 0xff, m >> 8 };
			u64 want = 0, got;

			for (s = 0; s < nss; s++)
				want |= field_rates(m >> (2 * s)) << (10 * s);
			got = rtw_vht_mcs_map_to_bitmap(map, nss);
			CHECK(got == want, "map %04x, %u streams: bitmap %016llx, not %016llx",
			      m, nss, (unsigned long long)got, (unsigned long long)want);
			CHECK(map[0] == (m & 0xff) && map[1] == (m >> 8),
			      "map %04x, %u streams: the map was written", m, nss);
		}
	}
}

/* the association's map with every stream from the nss-th on marked none */
static void map_limited(const u8 cap[2], unsigned int nss, u8 out[2])
{
	unsigned int s;

	for (s = 0; s < 8; s++) {
		unsigned int f = (cap[s / 4] >> (2 * (s % 4))) & 3;

		if (s >= nss)
			f = 3;
		if (s % 4 == 0)
			out[s / 4] = 0;
		out[s / 4] |= f << (2 * (s % 4));
	}
}

struct opm_case {
	u8 link_vht, entry_vht, cur_bw, hal_bw_max, reg_bw, tx_nss, start_bw;
	u8 cap[2], start_map[2];
};

static void run_opm(const struct opm_case *c, u8 byte)
{
	_adapter a;
	struct sta_info sta;
	u8 frame[1] = { byte };
	u8 want_map[2];
	u8 want_bw = c->start_bw;
	bool bw_changed = false, map_changed = false;

	memset(&a, 0, sizeof(a));
	memset(&sta, 0, sizeof(sta));
	a.mlmepriv.vhtpriv.vht_option = c->link_vht;
	a.mlmeextpriv.cur_bwmode = c->cur_bw;
	/* 5 GHz as the case says, 2.4 GHz up to 40 MHz */
	a.registrypriv.bw_mode = (u8)(c->reg_bw << 4 | CHANNEL_WIDTH_40);
	a.hal_tx_nss = c->tx_nss;
	a.hal_bw_max = c->hal_bw_max;
	sta.vhtpriv.vht_option = c->entry_vht;
	sta.cmn.bw_mode = c->start_bw;
	memcpy(sta.vhtpriv.vht_mcs_map_cap, c->cap, 2);
	memcpy(sta.vhtpriv.vht_mcs_map, c->start_map, 2);
	memcpy(want_map, c->start_map, 2);

	if (c->link_vht && c->entry_vht) {
		unsigned int w = byte & 3, n = ((byte >> 4) & 7) + 1;

		if (w > c->cur_bw)
			w = c->cur_bw;
		if (n > c->tx_nss)
			n = c->tx_nss;
		if (w != c->start_bw && w <= c->hal_bw_max && w <= c->reg_bw) {
			want_bw = w;
			bw_changed = true;
		}
		map_limited(c->cap, n, want_map);
		map_changed = memcmp(want_map, c->start_map, 2) != 0;
	}

	ra_info_calls = ra_mask_calls = 0;
	ra_mask_sta = NULL;
	rtw_process_vht_op_mode_notify(&a, frame, &sta);

#define OPM_FMT "link vht %u, entry vht %u, link %u, chip %u, registry %u, tx %u, entry %u, map %02x%02x, cap %02x%02x, byte %02x"
#define OPM_ARG c->link_vht, c->entry_vht, c->cur_bw, c->hal_bw_max, c->reg_bw, c->tx_nss, c->start_bw, \
	c->start_map[1], c->start_map[0], c->cap[1], c->cap[0], byte
	CHECK(sta.cmn.bw_mode == want_bw, OPM_FMT ": width %u, not %u", OPM_ARG, sta.cmn.bw_mode, want_bw);
	CHECK(memcmp(sta.vhtpriv.vht_mcs_map, want_map, 2) == 0,
	      OPM_FMT ": map %02x%02x, not %02x%02x", OPM_ARG,
	      sta.vhtpriv.vht_mcs_map[1], sta.vhtpriv.vht_mcs_map[0], want_map[1], want_map[0]);
	CHECK(memcmp(sta.vhtpriv.vht_mcs_map_cap, c->cap, 2) == 0,
	      OPM_FMT ": the association's map was written", OPM_ARG);
	CHECK(ra_info_calls == (map_changed ? 1 : 0),
	      OPM_FMT ": %d rate table updates, not %d", OPM_ARG, ra_info_calls, map_changed ? 1 : 0);
	CHECK(ra_mask_calls == ((bw_changed || map_changed) ? 1 : 0),
	      OPM_FMT ": %d rate mask updates, not %d", OPM_ARG, ra_mask_calls, (bw_changed || map_changed) ? 1 : 0);
	CHECK(!ra_mask_calls || ra_mask_sta == &sta, OPM_FMT ": the rate mask update is for another entry", OPM_ARG);
}

static void test_op_mode_notify(void)
{
	/* three streams of MCS 0-9; none (an entry that never had VHT); one stream of MCS 0-7 */
	static const u8 maps[3][2] = { { 0xea, 0xff }, { 0x00, 0x00 }, { 0xfc, 0xff } };
	static const u8 bws[3] = { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80 };
	struct opm_case c;
	unsigned int lv, ev, cb, hb, rb, tx, sb, ci, mi, b;

	for (lv = 0; lv < 2; lv++)
	for (ev = 0; ev < 2; ev++)
	for (cb = 0; cb < 3; cb++)
	for (hb = 1; hb < 3; hb++)
	for (rb = 1; rb < 3; rb++)
	for (tx = 2; tx <= 3; tx++)
	for (sb = 0; sb < 3; sb += 2)
	for (ci = 0; ci < 3; ci++)
	for (mi = 0; mi < 3; mi++) {
		c.link_vht = lv;
		c.entry_vht = ev;
		c.cur_bw = bws[cb];
		c.hal_bw_max = bws[hb];
		c.reg_bw = bws[rb];
		c.tx_nss = tx;
		c.start_bw = bws[sb];
		memcpy(c.cap, maps[ci], 2);
		memcpy(c.start_map, maps[mi], 2);
		for (b = 0; b < 256; b++)
			run_opm(&c, b);
	}
}

static void section(const char *name, void (*fn)(void))
{
	unsigned long c0 = checks, f0 = failures;

	fn();
	printf("%s: %lu checks, %lu failures\n", name, checks - c0, failures - f0);
}

int main(void)
{
	section("rate bitmap", test_bitmap);
	section("operating mode notification", test_op_mode_notify);
	printf("%lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}
