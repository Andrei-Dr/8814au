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
 *   send), rebuilt from the map of its association. The bound's read of
 *   the link's width and the write of the entry's width are one hold of
 *   bw_follow_lock, with the rate updates behind it: stubs of the lock
 *   count the hold, and play another holder that takes the link's width
 *   back just before the hold and raises it again just after it.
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
/* the lock types of include/osdep_service_linux.h; only the stubs below take the lock */
typedef int _lock;
typedef unsigned long _irqL;

struct mlme_ext_priv {
	u8 cur_bwmode;
	_lock bw_follow_lock;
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

/*
 * The handler's holds of bw_follow_lock, the lock the link's width and the
 * entry's width change together under for the beacon path and the command
 * thread's step. The stubs count the holds and their depth, note the
 * entry's width at each end of a hold, and play the other holders: the
 * link's width another holder leaves just before this hold begins
 * (back_bw) is what a read under the lock sees, and the width another
 * holder writes just after this hold ends (raise_bw) is what a read behind
 * it would see. -1: no other holder.
 */
static struct {
	_adapter *a;
	struct sta_info *sta;
	int depth, max_depth, enters, exits, other_lock;
	int at_enter_bw, at_exit_bw;
	int back_bw, raise_bw;
	int ra_held;
} hold;

static void __attribute__((unused)) _enter_critical_bh(_lock *plock, _irqL *pirqL)
{
	(void)pirqL;
	if (plock != &hold.a->mlmeextpriv.bw_follow_lock) {
		hold.other_lock++;
		return;
	}
	if (hold.back_bw >= 0)
		hold.a->mlmeextpriv.cur_bwmode = (u8)hold.back_bw;
	hold.enters++;
	if (++hold.depth > hold.max_depth)
		hold.max_depth = hold.depth;
	hold.at_enter_bw = hold.sta->cmn.bw_mode;
}

static void __attribute__((unused)) _exit_critical_bh(_lock *plock, _irqL *pirqL)
{
	(void)pirqL;
	if (plock != &hold.a->mlmeextpriv.bw_follow_lock) {
		hold.other_lock++;
		return;
	}
	hold.exits++;
	hold.depth--;
	hold.at_exit_bw = hold.sta->cmn.bw_mode;
	if (hold.raise_bw >= 0)
		hold.a->mlmeextpriv.cur_bwmode = (u8)hold.raise_bw;
}

static int ra_info_calls, ra_mask_calls;
static struct sta_info *ra_mask_sta;

static void rtw_hal_update_sta_ra_info(_adapter *a, struct sta_info *psta)
{
	(void)a;
	(void)psta;
	ra_info_calls++;
	if (hold.depth)
		hold.ra_held++;
}

static u8 rtw_dm_ra_mask_wk_cmd(_adapter *a, u8 *psta)
{
	(void)a;
	ra_mask_sta = (struct sta_info *)psta;
	ra_mask_calls++;
	if (hold.depth)
		hold.ra_held++;
	return 1;
}

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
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
	int back_bw, raise_bw;	/* the other holders of the lock (see hold); -1: none */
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
		/* the link's width as the hold reads it */
		unsigned int link = c->back_bw >= 0 ? (unsigned int)c->back_bw : c->cur_bw;

		if (w > link)
			w = link;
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
	memset(&hold, 0, sizeof(hold));
	hold.a = &a;
	hold.sta = &sta;
	hold.at_enter_bw = hold.at_exit_bw = -1;
	hold.back_bw = c->back_bw;
	hold.raise_bw = c->raise_bw;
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
	/* the bound's read of the link's width and the write of the entry's are one hold of the lock */
	if (c->link_vht && c->entry_vht) {
		CHECK(hold.enters == 1 && hold.exits == 1 && hold.max_depth == 1 && hold.depth == 0,
		      OPM_FMT ": %d holds of the lock of the link's width, %d let go, depth %d at the end, not one hold",
		      OPM_ARG, hold.enters, hold.exits, hold.depth);
		CHECK(hold.enters != 1 || hold.at_enter_bw == c->start_bw,
		      OPM_FMT ": the entry's width was %d when the hold began, not %u", OPM_ARG, hold.at_enter_bw, c->start_bw);
		CHECK(hold.exits != 1 || sta.cmn.bw_mode == hold.at_exit_bw,
		      OPM_FMT ": the entry's width was written behind the hold (%d at its end, %u after it)", OPM_ARG,
		      hold.at_exit_bw, sta.cmn.bw_mode);
	} else {
		CHECK(hold.enters == 0 && hold.exits == 0,
		      OPM_FMT ": a notification that changes nothing took the lock of the link's width", OPM_ARG);
	}
	CHECK(hold.other_lock == 0, OPM_FMT ": another lock was taken", OPM_ARG);
	CHECK(hold.ra_held == 0, OPM_FMT ": %d rate updates asked inside the hold", OPM_ARG, hold.ra_held);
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
		c.back_bw = c.raise_bw = -1;
		for (b = 0; b < 256; b++)
			run_opm(&c, b);
	}
}

/*
 * Another holder of the lock changes the link's width around the
 * notification: the command thread's step takes back a width it had raised
 * just before the notification's hold begins, and raises it again just
 * after that hold ends. The entry takes the width the link had inside the
 * hold, never the raised one, and is written inside the hold.
 */
static void test_op_mode_notify_hold(void)
{
	static const u8 maps[2][2] = { { 0xea, 0xff }, { 0xfc, 0xff } };
	static const u8 bws[3] = { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80 };
	struct opm_case c;
	unsigned int cb, kb, tx, sb, mi, b;

	memset(&c, 0, sizeof(c));
	c.link_vht = c.entry_vht = 1;
	c.hal_bw_max = c.reg_bw = CHANNEL_WIDTH_80;
	for (cb = 1; cb < 3; cb++)
	for (kb = 0; kb < cb; kb++)
	for (tx = 2; tx <= 3; tx++)
	for (sb = 0; sb < 3; sb++)
	for (mi = 0; mi < 2; mi++) {
		c.cur_bw = bws[cb];
		c.back_bw = bws[kb];
		c.raise_bw = bws[cb];
		c.tx_nss = tx;
		c.start_bw = bws[sb];
		memcpy(c.cap, maps[0], 2);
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

/*
 * rtw_vht_nss_to_mcsmap() caps a map at a stream count: what the VHT
 * capability element's transmit half is made of, our receive map capped at
 * the streams we transmit (rtw_build_vht_cap_ie()). Every map, every count:
 * a stream under the count keeps its field, the per-MCS limit included,
 * every other one is "not supported" (3), and the map it reads is not written.
 */
static void test_nss_cap(void)
{
	unsigned int m, nss, s;

	for (m = 0; m <= 0xffff; m++) {
		for (nss = 0; nss <= 8; nss++) {
			u8 map[2] = { m & 0xff, m >> 8 }, out[2] = { 0x5a, 0xa5 };
			unsigned int want = 0, got;

			for (s = 0; s < 8; s++)
				want |= (s < nss ? (m >> (2 * s)) & 3 : 3) << (2 * s);
			rtw_vht_nss_to_mcsmap(nss, out, map);
			got = out[0] | out[1] << 8;
			CHECK(got == want, "map %04x capped at %u streams: %04x, not %04x", m, nss, got, want);
			CHECK(map[0] == (m & 0xff) && map[1] == (m >> 8),
			      "map %04x capped at %u streams: the map was written", m, nss);
		}
	}
}

/*
 * rtw_vht_cap_highest_rate(): the Highest Supported Data Rate field of the
 * capability element's transmit half, made from the map capped at the
 * streams we transmit (rtw_build_vht_cap_ie()). Against a model of the field:
 * the highest stream the map supports, its highest MCS (7, 8 or 9), the data
 * rate of that pair in VHT_MCS_DATA_RATE (half Mb/s, three streams at most),
 * rounded up to Mb/s; no stream at all is 0. Every map, stream count, width
 * and guard interval; a cap never raises the field. Fixed points: MCS 0-9 on
 * three streams at 80 MHz with the short guard interval is 1300 Mb/s, capped
 * at two streams 867, at one 434.
 */
static unsigned int model_highest(unsigned int map, unsigned int bw, unsigned int sgi)
{
	int s, top = -1;
	unsigned int f = 0, i;

	for (s = 0; s < 8; s++)
		if (((map >> (2 * s)) & 3) != 3) {
			top = s;
			f = (map >> (2 * s)) & 3;
		}
	if (top < 0)
		return 0;
	i = top <= 2 ? 10 * (unsigned int)top + 7 + f : 29;
	return (VHT_MCS_DATA_RATE[bw > 2 ? 2 : bw][sgi ? 1 : 0][i] + 1) >> 1;
}

static void test_cap_highest(void)
{
	unsigned int m, nss, bw, sgi;

	for (m = 0; m <= 0xffff; m++) {
		for (nss = 1; nss <= 4; nss++) {
			u8 map[2] = { m & 0xff, m >> 8 }, tx[2];
			unsigned int got, want, rx;

			rtw_vht_nss_to_mcsmap(nss, tx, map);
			for (bw = 0; bw <= 2; bw++) {
				for (sgi = 0; sgi <= 1; sgi++) {
					got = rtw_vht_cap_highest_rate(bw, sgi, tx);
					want = model_highest(tx[0] | tx[1] << 8, bw, sgi);
					rx = rtw_vht_cap_highest_rate(bw, sgi, map);
					CHECK(got == want, "map %04x capped at %u streams, width %u, sgi %u: %u Mb/s, not %u",
					      m, nss, bw, sgi, got, want);
					CHECK(got <= rx, "map %04x capped at %u streams, width %u, sgi %u: %u Mb/s, above the map's %u",
					      m, nss, bw, sgi, got, rx);
				}
			}
		}
	}
	{
		u8 map[2] = { 0xea, 0xff }, tx[2];
		unsigned int want[4] = { 0, 434, 867, 1300 };

		for (nss = 1; nss <= 3; nss++) {
			rtw_vht_nss_to_mcsmap(nss, tx, map);
			CHECK(rtw_vht_cap_highest_rate(CHANNEL_WIDTH_80, 1, tx) == want[nss],
			      "MCS 0-9 on 3 streams capped at %u, 80 MHz, short GI: %u Mb/s, not %u", nss,
			      rtw_vht_cap_highest_rate(CHANNEL_WIDTH_80, 1, tx), want[nss]);
		}
	}
}

int main(void)
{
	section("rate bitmap", test_bitmap);
	section("map capped at a stream count", test_nss_cap);
	section("transmit highest rate", test_cap_highest);
	section("operating mode notification", test_op_mode_notify);
	section("notification inside the lock", test_op_mode_notify_hold);
	printf("%lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}
