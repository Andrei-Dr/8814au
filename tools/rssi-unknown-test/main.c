// SPDX-License-Identifier: GPL-2.0
/*
 * A peer's RSSI before the first of its frames is measured: rssi_stat.rssi
 * is -1 from the station's allocation (core/rtw_sta_mgt.c) and from phydm's
 * reset (hal/phydm/phydm_phystatus.c) until then. The functions that read it
 * for the rate adaptation (cut out of the source by extract.sh) take -1 as
 * "not measured", never as the unsigned 255, the strongest signal:
 * - the registration of a peer with the firmware's rate adaptation picks the
 *   start level by the signal, and a peer not measured yet gets level 1, the
 *   level it took while the -1 read as 255: the start level does not change;
 * - the RSSI command (H2C 0x42) is not sent for such a peer;
 * - the smallest and largest RSSI over the peers leave it out, and when no
 *   peer is measured yet they keep the values they had.
 * See the Makefile.
 */
#include "ru_shim.h"

unsigned int t_warnings;
struct t_ra_h2c t_ra_h2c;
struct t_rssi_h2c t_rssi_h2c;

#include "ru_funcs.h"

static unsigned int checks, failures;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		if (failures <= 20) { \
			printf("FAIL %s:%d: ", __func__, __LINE__); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} \
} while (0)

static _adapter adapter;
static struct sta_info stas[ODM_ASSOCIATE_ENTRY_NUM];

static struct dm_struct *dm(void)
{
	return &adapter.hal.odmpriv;
}

static void reset(void)
{
	memset(&adapter, 0, sizeof(adapter));
	memset(stas, 0, sizeof(stas));
	memset(&t_ra_h2c, 0, sizeof(t_ra_h2c));
	memset(&t_rssi_h2c, 0, sizeof(t_rssi_h2c));
	t_warnings = 0;
}

/* an active phydm row for the station of index i, with that RSSI */
static void peer(u8 i, s8 rssi)
{
	stas[i].cmn.mac_id = i;
	stas[i].cmn.dm_ctrl = STA_DM_CTRL_ACTIVE;
	stas[i].cmn.rssi_stat.rssi = rssi;
	dm()->phydm_sta_info[i] = &stas[i].cmn;
}

/* the start level a registration hands the firmware, by the peer's RSSI */
static void test_register(void)
{
	static const struct {
		s8 rssi;
		u8 level;
	} c[] = {
		{ -1, 1 },	/* not measured yet */
		{ 0, 0 }, { 1, 0 }, { 2, 3 }, { 20, 3 }, { 21, 2 }, { 40, 2 }, { 41, 1 }, { 100, 1 },
	};
	unsigned int i;

	for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
		reset();
		peer(3, c[i].rssi);
		rtw_phydm_ra_registed(&adapter, &stas[3]);
		CHECK(t_ra_h2c.calls == 1, "RSSI %d: %u registrations, not 1", c[i].rssi, t_ra_h2c.calls);
		CHECK(t_ra_h2c.sta_idx == 3, "RSSI %d: registered row %u, not 3", c[i].rssi, t_ra_h2c.sta_idx);
		CHECK(t_ra_h2c.init_ra_lv == c[i].level, "RSSI %d: start level %u, not %u", c[i].rssi,
		      t_ra_h2c.init_ra_lv, c[i].level);
		/* ethtool -S ra_reg_rssi_unknown: the registrations of a peer not measured yet */
		CHECK(ATOMIC_READ(&adapter.hal.ra_reg_rssi_unknown) == (c[i].rssi < 0),
		      "RSSI %d: ra_reg_rssi_unknown is %d, not %d", c[i].rssi,
		      ATOMIC_READ(&adapter.hal.ra_reg_rssi_unknown), c[i].rssi < 0);
	}

	/* phydm takes the RSSI signed, as its callers hold it: a -1 arrives as -1 */
	CHECK(__builtin_types_compatible_p(__typeof__(&phydm_ra_registed), void (*)(void *, u8, s8)),
	      "phydm_ra_registed() does not take the RSSI as an s8");

	/* the count runs over registrations */
	reset();
	peer(3, -1);
	rtw_phydm_ra_registed(&adapter, &stas[3]);
	rtw_phydm_ra_registed(&adapter, &stas[3]);
	stas[3].cmn.rssi_stat.rssi = 25;
	rtw_phydm_ra_registed(&adapter, &stas[3]);
	CHECK(ATOMIC_READ(&adapter.hal.ra_reg_rssi_unknown) == 2, "two of three registrations unmeasured: ra_reg_rssi_unknown is %d",
	      ATOMIC_READ(&adapter.hal.ra_reg_rssi_unknown));

	/* an entry with no row of its own registers nothing, and is not counted */
	reset();
	peer(3, -1);
	stas[3].cmn.mac_id = ODM_ASSOCIATE_ENTRY_NUM;
	rtw_phydm_ra_registed(&adapter, &stas[3]);
	CHECK(t_ra_h2c.calls == 0, "an entry without a row: %u registrations", t_ra_h2c.calls);
	CHECK(ATOMIC_READ(&adapter.hal.ra_reg_rssi_unknown) == 0, "an entry without a row: ra_reg_rssi_unknown is %d",
	      ATOMIC_READ(&adapter.hal.ra_reg_rssi_unknown));
}

/* the RSSI command for one peer */
static void test_rssi_h2c(void)
{
	reset();
	peer(2, -1);
	phydm_rssi_monitor_h2c(dm(), 2);
	CHECK(t_rssi_h2c.calls == 0, "a peer not measured yet: %u RSSI commands, the last says RSSI %u",
	      t_rssi_h2c.calls, t_rssi_h2c.last[2]);

	reset();
	peer(2, 37);
	phydm_rssi_monitor_h2c(dm(), 2);
	CHECK(t_rssi_h2c.calls == 1, "a measured peer: %u RSSI commands, not 1", t_rssi_h2c.calls);
	CHECK(t_rssi_h2c.cmd == ODM_H2C_RSSI_REPORT, "the command is 0x%02x, not 0x42", t_rssi_h2c.cmd);
	CHECK(t_rssi_h2c.last[0] == 2 && t_rssi_h2c.last[2] == 37, "the command names id %u RSSI %u, not 2 and 37",
	      t_rssi_h2c.last[0], t_rssi_h2c.last[2]);
}

/* the smallest and largest RSSI over the peers, each tick */
static void test_min_max(void)
{
	/* a peer not measured yet beside two that are */
	reset();
	dm()->is_linked = 1;
	dm()->number_linked_client = 3;
	peer(0, -1);
	peer(1, 30);
	peer(2, 60);
	phydm_calculate_rssi_min_max(dm());
	CHECK(dm()->rssi_min == 30 && dm()->rssi_min_macid == 1, "smallest RSSI %u of row %u, not 30 of row 1",
	      dm()->rssi_min, dm()->rssi_min_macid);
	CHECK(dm()->rssi_max == 60 && dm()->rssi_max_macid == 2, "largest RSSI %u of row %u, not 60 of row 2",
	      dm()->rssi_max, dm()->rssi_max_macid);
	CHECK(t_rssi_h2c.calls == 2 && !t_rssi_h2c.saw_unknown, "%u RSSI commands (not 2), %s",
	      t_rssi_h2c.calls, t_rssi_h2c.saw_unknown ? "one says 255" : "none says 255");

	/* no peer measured yet: the values of the last tick stand */
	reset();
	dm()->is_linked = 1;
	dm()->number_linked_client = 1;
	dm()->rssi_min = 45;
	dm()->rssi_min_macid = 5;
	dm()->rssi_max = 50;
	dm()->rssi_max_macid = 6;
	peer(0, -1);
	phydm_calculate_rssi_min_max(dm());
	CHECK(dm()->rssi_min == 45 && dm()->rssi_min_macid == 5, "no peer measured: smallest RSSI %u of row %u, not 45 of row 5",
	      dm()->rssi_min, dm()->rssi_min_macid);
	CHECK(dm()->rssi_max == 50 && dm()->rssi_max_macid == 6, "no peer measured: largest RSSI %u of row %u, not 50 of row 6",
	      dm()->rssi_max, dm()->rssi_max_macid);
	CHECK(dm()->pre_rssi_min == 45, "no peer measured: the previous smallest RSSI is %u, not 45", dm()->pre_rssi_min);
	CHECK(t_rssi_h2c.calls == 0, "no peer measured: %u RSSI commands", t_rssi_h2c.calls);

	/* a peer not measured yet still counts toward the linked clients the walk stops at */
	reset();
	dm()->is_linked = 1;
	dm()->number_linked_client = 2;
	peer(0, -1);
	peer(1, 40);
	peer(2, 10);	/* behind the count: not looked at */
	phydm_calculate_rssi_min_max(dm());
	CHECK(dm()->rssi_min == 40 && dm()->rssi_min_macid == 1, "the walk past its count: smallest RSSI %u of row %u, not 40 of row 1",
	      dm()->rssi_min, dm()->rssi_min_macid);

	/* linked with no active row: what it was (100 and 0) */
	reset();
	dm()->is_linked = 1;
	dm()->number_linked_client = 1;
	dm()->rssi_min = 45;
	dm()->rssi_max = 50;
	phydm_calculate_rssi_min_max(dm());
	CHECK(dm()->rssi_min == 100 && dm()->rssi_max == 0, "no active row: smallest RSSI %u and largest %u, not 100 and 0",
	      dm()->rssi_min, dm()->rssi_max);

	/* not linked: nothing changes */
	reset();
	dm()->rssi_min = 45;
	peer(0, -1);
	phydm_calculate_rssi_min_max(dm());
	CHECK(dm()->rssi_min == 45 && t_rssi_h2c.calls == 0, "not linked: smallest RSSI %u, %u RSSI commands",
	      dm()->rssi_min, t_rssi_h2c.calls);
}

int main(void)
{
	test_register();
	test_rssi_h2c();
	test_min_max();
	CHECK(t_warnings == 0, "%u kernel warnings", t_warnings);

	printf("rssi-unknown: %u of %u checks failed\n", failures, checks);
	return failures ? 1 : 0;
}
