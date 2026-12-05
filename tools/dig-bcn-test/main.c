// SPDX-License-Identifier: GPL-2.0
/*
 * Beacon loss threshold of the gain control: fixed cases, then every beacon
 * interval and every share against the definition worked out in 64 bits.
 * Then the module's own code around it (dig_extract.h): the rule in DIG, the
 * hand-over of the count from the driver, and both on a link that loses no
 * beacon at any interval.
 */
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#include "rtw_dig_bcn.h"
#include "dig_shim.h"
#include "dig_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			if (t_failures++ < 20) { \
				fprintf(stderr, "%s:%d: %s: ", __FILE__, __LINE__, #cond); \
				fprintf(stderr, __VA_ARGS__); \
				fputc('\n', stderr); \
			} \
		} \
	} while (0)

/*
 * The definition, from the units: the period is 2 000 000 us, a beacon
 * interval is bi * 1024 us. The limit is pct percent of period / interval,
 * rounded up; nothing when fewer than two beacons fit into the period.
 */
static unsigned int want(unsigned int bi, int pct)
{
	const u64 period_us = 2000000;
	u64 interval_us = (u64)bi * 1024;
	u64 th;

	if (pct <= 0)
		return 0;
	if (pct > 100)
		pct = 100;
	if (!bi)
		return 5;
	if (2 * interval_us > period_us)
		return 0;
	th = (period_us * (u64)pct + interval_us * 100 - 1) / (interval_us * 100);
	return th > 255 ? 255 : (unsigned int)th;
}

static void test_fixed(void)
{
	/* the vendor's count at the usual interval: unchanged */
	CHECK(rtw_dig_bcn_loss_th(100, RTW_DIG_BCN_LOSS_PCT) == 5, "100 TU, default share");
	CHECK(RTW_DIG_BCN_LOSS_TH == 5, "fallback count");
	/* half of the beacons due (19.5), rounded up: the rule of the in-kernel rtw88 driver */
	CHECK(rtw_dig_bcn_loss_th(100, 50) == 10, "100 TU, half");
	/* off */
	CHECK(rtw_dig_bcn_loss_th(100, 0) == 0, "share 0");
	CHECK(rtw_dig_bcn_loss_th(100, -3) == 0, "negative share");
	CHECK(rtw_dig_bcn_loss_th(0, 0) == 0, "share 0, interval unknown");
	/* interval not known yet: the vendor's count */
	CHECK(rtw_dig_bcn_loss_th(0, 25) == 5, "interval unknown");
	/* a share above 100 % is 100 % */
	CHECK(rtw_dig_bcn_loss_th(100, 1000) == rtw_dig_bcn_loss_th(100, 100), "share above 100");
	CHECK(rtw_dig_bcn_loss_th(100, 100) == 20, "100 TU, every beacon");
	/*
	 * Long intervals: 4.9 beacons are due at 400 TU, a quarter of them is
	 * 2. What the fixed count of 5 did there is in test_lossless().
	 */
	CHECK(rtw_dig_bcn_loss_th(400, 25) == 2, "400 TU");
	CHECK(rtw_dig_bcn_loss_th(200, 25) == 3, "200 TU");
	/* short intervals: the count grows with the beacons due */
	CHECK(rtw_dig_bcn_loss_th(50, 25) == 10, "50 TU");
	CHECK(rtw_dig_bcn_loss_th(20, 25) == 25, "20 TU");
	/* two beacons due: the last interval with a rule */
	CHECK(rtw_dig_bcn_loss_th(976, 25) == 1, "976 TU");
	CHECK(rtw_dig_bcn_loss_th(977, 25) == 0, "977 TU");
	CHECK(rtw_dig_bcn_loss_th(65535, 100) == 0, "longest interval");
	/* the counter the limit is compared with is 8 bits wide */
	CHECK(rtw_dig_bcn_loss_th(1, 100) == 255, "1 TU");
}

static void test_all(void)
{
	unsigned int bi;
	int pct;

	for (bi = 0; bi <= 65535; bi++) {
		unsigned int prev = 0;

		for (pct = -1; pct <= 101; pct++) {
			unsigned int th = rtw_dig_bcn_loss_th((u16)bi, pct);

			CHECK(th == want(bi, pct), "interval %u, share %d: %u, want %u", bi, pct, th, want(bi, pct));
			/* a larger share never lowers the limit */
			CHECK(th >= prev, "interval %u, share %d: %u after %u", bi, pct, th, prev);
			prev = th;
		}
	}
}

/* a station linked to an access point, as DIG sees it in a watchdog period */
static void dig_linked(struct dm_struct *dm, u8 th)
{
	*dm = (struct dm_struct){ 0 };
	dm->is_linked = 1;
	dm->bsta_state = 1;
	dm->support_ic_type = SHIM_IC;
	dm->dm_dig_table.rx_gain_range_min = 0x20;
	dm->dm_dig_table.rx_gain_range_max = 0x5a;
	dm->dm_dig_table.dm_dig_min = 0x1c;
	phydm_dig_set_bcn_loss_th(dm, th);
}

/* one period of DIG with that many beacons: did the beacon-loss rule fire? */
static int dig_fires(struct dm_struct *dm, unsigned int beacons, u32 fa)
{
	u32 before = dm->dm_dig_table.bcn_loss_cnt;
	unsigned int by_fa = shim_by_fa_calls;
	u8 igi;
	int fired;

	dm->phy_dbg_info.num_qry_beacon_pkt = (u8)beacons;
	dm->dm_dig_table.rx_gain_range_min = 0x20;
	igi = phydm_get_new_igi(dm, 0x2a, fa, 0);
	fired = dm->dm_dig_table.bcn_loss_cnt != before;

	if (fired) {
		CHECK(dm->dm_dig_table.bcn_loss_cnt == before + 1, "one firing counted %u times",
		      dm->dm_dig_table.bcn_loss_cnt - before);
		CHECK(igi == 0x1c && dm->dm_dig_table.rx_gain_range_min == 0x1c,
		      "gain %#x, floor %#x after a firing", igi, dm->dm_dig_table.rx_gain_range_min);
		CHECK(shim_by_fa_calls == by_fa, "false-alarm step taken after a firing");
	} else {
		CHECK(igi == SHIM_IGI_BY_FA && shim_by_fa_calls == by_fa + 1,
		      "gain %#x without a firing", igi);
	}
	return fired;
}

/* the rule in phydm_get_new_igi(): which periods it fires in */
static void test_rule(void)
{
	struct dm_struct dm;

	dig_linked(&dm, 10);
	CHECK(dm.dm_dig_table.bcn_loss_th == 10, "count stored");
	CHECK(dig_fires(&dm, 9, 0), "9 beacons, limit 10");
	CHECK(dig_fires(&dm, 0, 0), "no beacon, limit 10");
	CHECK(!dig_fires(&dm, 10, 0), "10 beacons, limit 10");
	CHECK(!dig_fires(&dm, 200, 0), "200 beacons, limit 10");
	CHECK(dm.dm_dig_table.bcn_loss_cnt == 2, "firings counted: %u", dm.dm_dig_table.bcn_loss_cnt);
	/* many false alarms: the gain must not drop further */
	CHECK(dig_fires(&dm, 9, DM_DIG_FA_TH1 - 1), "false alarms below their limit");
	CHECK(!dig_fires(&dm, 9, DM_DIG_FA_TH1), "false alarms at their limit");
	/* only a station has an access point whose beacons are due */
	dm.bsta_state = 0;
	CHECK(!dig_fires(&dm, 0, 0), "not a station");
	dm.bsta_state = 1;
	dm.support_ic_type = ODM_RTL8723D;
	CHECK(!dig_fires(&dm, 0, 0), "chip without the rule");

	/* limit 0: the rule is off */
	dig_linked(&dm, 0);
	CHECK(!dig_fires(&dm, 0, 0), "no beacon, rule off");

	/* a small limit is honored: 4 beacons were a loss for the fixed 5 */
	dig_linked(&dm, 2);
	CHECK(!dig_fires(&dm, 4, 0), "4 beacons, limit 2");
	CHECK(!dig_fires(&dm, 2, 0), "2 beacons, limit 2");
	CHECK(dig_fires(&dm, 1, 0), "1 beacon, limit 2");
}

struct rig {
	struct dm_struct dm;
	struct dvobj_priv dvobj;
	struct shim_adapter ifc[SHIM_IFACES];
};

static void rig_init(struct rig *r)
{
	int i;

	*r = (struct rig){ 0 };
	dig_linked(&r->dm, 77);
	r->dvobj.iface_nums = SHIM_IFACES;
	for (i = 0; i < SHIM_IFACES; i++) {
		r->ifc[i].dvobj = &r->dvobj;
		r->ifc[i].phydm = &r->dm;
		r->dvobj.padapters[i] = &r->ifc[i];
	}
	rtw_dig_bcn_loss_pct = RTW_DIG_BCN_LOSS_PCT;
}

/* rtw_phydm_dig_bcn_loss_update(): the count DIG gets from the driver */
static void test_update(void)
{
	struct rig r;

	/* no station link: the count for an unknown interval */
	rig_init(&r);
	r.ifc[0].mlmeextpriv.mlmext_info.bcn_interval = 50;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[0]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 5, "no link: %u", r.dm.dm_dig_table.bcn_loss_th);

	/* the interval of the interface that is linked, whichever asks */
	r.ifc[1].linked = 1;
	r.ifc[1].mlmeextpriv.mlmext_info.bcn_interval = 200;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[0]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 3, "200 TU: %u", r.dm.dm_dig_table.bcn_loss_th);
	rtw_phydm_dig_bcn_loss_update(&r.ifc[2]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 3, "200 TU, other interface: %u", r.dm.dm_dig_table.bcn_loss_th);

	/* an interface slot may be empty */
	r.dvobj.padapters[0] = NULL;
	r.ifc[1].mlmeextpriv.mlmext_info.bcn_interval = 100;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[1]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 5, "100 TU: %u", r.dm.dm_dig_table.bcn_loss_th);

	/* the parameter is read on every run */
	rtw_dig_bcn_loss_pct = 50;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[1]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 10, "100 TU, half: %u", r.dm.dm_dig_table.bcn_loss_th);
	rtw_dig_bcn_loss_pct = 0;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[1]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 0, "100 TU, off: %u", r.dm.dm_dig_table.bcn_loss_th);
	rtw_dig_bcn_loss_pct = RTW_DIG_BCN_LOSS_PCT;

	/* interfaces past iface_nums are not looked at */
	r.dvobj.iface_nums = 1;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[1]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 5, "linked interface out of range: %u", r.dm.dm_dig_table.bcn_loss_th);
}

/*
 * A link that loses no beacon. A watchdog period of 1953.125 TU holds either
 * the whole number of intervals that fit into it or one beacon more,
 * depending on where the period starts. The rule must fire for neither count,
 * at any interval it is on for, for every share up to a half.
 *
 * The fixed count of 5 it replaces did fire on such a link: from 391 TU on
 * in the periods that hold the smaller count (one in eight at 400 TU, where
 * 4.9 beacons are due), and from 489 TU on, where fewer than 4 are due, in
 * every period: there the gain stayed at its floor for as long as the false
 * alarms stayed under their limit.
 */
static void test_lossless(void)
{
	struct rig r;
	unsigned int bi, n, old_first_some = 0, old_first_every = 0;
	int pct;

	rig_init(&r);
	r.ifc[0].linked = 1;

	/* 8 TU and up: below that a period holds more beacons than the 8-bit counter */
	for (bi = 8; bi <= 2000; bi++) {
		n = RTW_DIG_WD_TU_NUM / (RTW_DIG_WD_TU_DEN * bi);
		r.ifc[0].mlmeextpriv.mlmext_info.bcn_interval = (u16)bi;

		for (pct = 1; pct <= 50; pct++) {
			rtw_dig_bcn_loss_pct = pct;
			rtw_phydm_dig_bcn_loss_update(&r.ifc[0]);
			CHECK(!dig_fires(&r.dm, n, 0), "%u TU, share %d: fired on %u beacons, limit %u",
			      bi, pct, n, r.dm.dm_dig_table.bcn_loss_th);
			CHECK(!dig_fires(&r.dm, n + 1, 0), "%u TU, share %d: fired on %u beacons, limit %u",
			      bi, pct, n + 1, r.dm.dm_dig_table.bcn_loss_th);
		}

		/* the count DIG starts with is the fixed count the rule had */
		phydm_dig_set_bcn_loss_th(&r.dm, DM_DIG_BCN_LOSS_TH);
		if (dig_fires(&r.dm, n, 0) && !old_first_some)
			old_first_some = bi;
		if (dig_fires(&r.dm, n + 1, 0) && !old_first_every)
			old_first_every = bi;
		CHECK(!old_first_every || (dig_fires(&r.dm, n, 0) && dig_fires(&r.dm, n + 1, 0)),
		      "%u TU: the fixed count spares a period past %u TU", bi, old_first_every);
	}
	CHECK(old_first_some == 391, "fixed count: first interval with a loss on a lossless link %u", old_first_some);
	CHECK(old_first_every == 489, "fixed count: first interval with every period a loss %u", old_first_every);

	/* the interval the new count is 1 at: the smaller period holds 3 */
	rtw_dig_bcn_loss_pct = RTW_DIG_BCN_LOSS_PCT;
	r.ifc[0].mlmeextpriv.mlmext_info.bcn_interval = 489;
	rtw_phydm_dig_bcn_loss_update(&r.ifc[0]);
	CHECK(r.dm.dm_dig_table.bcn_loss_th == 1, "489 TU: %u", r.dm.dm_dig_table.bcn_loss_th);
	CHECK(dig_fires(&r.dm, 0, 0), "489 TU, no beacon");
}

int main(void)
{
	test_fixed();
	test_all();
	test_rule();
	test_update();
	test_lossless();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
