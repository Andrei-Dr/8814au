// SPDX-License-Identifier: GPL-2.0
/*
 * Taking a station into beamforming (beamforming_init_entry() and
 * phydm_sta_info_init(), cut out of hal/phydm/phydm_beamforming.c): a
 * station with no phydm row, or with a row that is not active, is refused
 * with no kernel warning and nothing changed; an active one gets the entry
 * its capabilities name. See the Makefile.
 */
#include "bf_shim.h"

unsigned int t_warnings;
struct t_calls t_calls;
bool t_acting_ap;
struct _RT_BEAMFORMEE_ENTRY t_bfee, *t_bfee_found;
struct _RT_BEAMFORMER_ENTRY t_bfer, *t_bfer_found;
u8 t_bfee_idx, t_bfer_idx;

#include "bf_funcs.h"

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

static struct dm_struct t_dm;
static struct cmn_sta_info rows[T_ROWS];
static u8 own_addr[6] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee };

/* a table with no rows hooked; the station info and the entry tables as the test sets them */
static void fresh(void)
{
	memset(&t_dm, 0, sizeof(t_dm));
	memset(rows, 0, sizeof(rows));
	memset(&t_calls, 0, sizeof(t_calls));
	memset(&t_bfee, 0, sizeof(t_bfee));
	memset(&t_bfer, 0, sizeof(t_bfer));
	t_bfee_found = NULL;
	t_bfer_found = NULL;
	t_bfee_idx = 1;
	t_bfer_idx = 0;
	t_acting_ap = true;
	/* what an earlier station left in the one station info the table keeps */
	memset(&t_dm.beamforming_info.beamform_sta_info, 0x5a, sizeof(t_dm.beamforming_info.beamform_sta_info));
}

/* an active row at sta_idx with the capabilities of a peer */
static struct cmn_sta_info *hook(u16 idx, enum wireless_set set, u8 ht, u16 vht)
{
	struct cmn_sta_info *r = &rows[idx];

	r->dm_ctrl = STA_DM_CTRL_ACTIVE;
	r->mac_id = (u8)idx;
	r->aid = (u16)(idx + 1);
	r->mac_addr[0] = 0x02;
	r->mac_addr[5] = (u8)idx;
	r->bw_mode = CHANNEL_WIDTH_80;
	r->support_wireless_set = set;
	r->bf_info.ht_beamform_cap = ht;
	r->bf_info.vht_beamform_cap = vht;
	t_dm.phydm_sta_info[idx] = r;
	return r;
}

static bool sta_info_untouched(void)
{
	struct _RT_BEAMFORM_STAINFO want;

	memset(&want, 0x5a, sizeof(want));
	return memcmp(&want, &t_dm.beamforming_info.beamform_sta_info, sizeof(want)) == 0;
}

static bool no_entry_calls(void)
{
	return !t_calls.get_bfer && !t_calls.add_bfer && !t_calls.get_bfee && !t_calls.add_bfee && !t_calls.update;
}

/*
 * The row of the station the caller names is missing (the entry was freed
 * and a new one with the same address made, before its row was hooked) or
 * not active: refused, with no warning, and nothing written.
 */
static void test_no_row(void)
{
	static const u16 idxs[] = { 0, 1, 7, T_ROWS - 1 };
	unsigned int i, inactive;

	for (inactive = 0; inactive < 2; inactive++)
		for (i = 0; i < sizeof(idxs) / sizeof(idxs[0]); i++) {
			u16 idx = idxs[i];
			u8 out = 0xab;
			struct _RT_BEAMFORM_STAINFO *s;
			unsigned int w0;

			fresh();
			if (inactive) {
				hook(idx, WIRELESS_HT | WIRELESS_VHT, BEAMFORMING_HT_BEAMFORMEE_ENABLE,
				     BEAMFORMING_VHT_BEAMFORMEE_ENABLE);
				rows[idx].dm_ctrl = 0;
			}
			w0 = t_warnings;
			CHECK(!beamforming_init_entry(&t_dm, idx, &out, own_addr),
			      "row %u %s: the station was taken", idx, inactive ? "inactive" : "missing");
			CHECK(out == 0xab, "row %u %s: the index became %02x", idx, inactive ? "inactive" : "missing", out);
			CHECK(no_entry_calls(), "row %u %s: an entry table was asked", idx, inactive ? "inactive" : "missing");
			CHECK(sta_info_untouched(), "row %u %s: the station info changed", idx, inactive ? "inactive" : "missing");
			CHECK(t_warnings == w0, "row %u %s: %u kernel warnings", idx, inactive ? "inactive" : "missing",
			      t_warnings - w0);

			w0 = t_warnings;
			s = phydm_sta_info_init(&t_dm, idx, own_addr);
			CHECK(s == &t_dm.beamforming_info.beamform_sta_info, "row %u: not the table's station info", idx);
			CHECK(sta_info_untouched(), "row %u %s: phydm_sta_info_init() wrote the station info", idx,
			      inactive ? "inactive" : "missing");
			CHECK(t_warnings == w0, "row %u %s: phydm_sta_info_init() gave %u kernel warnings", idx,
			      inactive ? "inactive" : "missing", t_warnings - w0);
		}
}

/* an active VHT station that takes our sounding (an SU beamformee): a beamformee entry, made once */
static void test_vht_beamformee(void)
{
	struct _RT_BEAMFORM_STAINFO *s = &t_dm.beamforming_info.beamform_sta_info;
	u8 out = 0;

	fresh();
	hook(5, WIRELESS_HT | WIRELESS_VHT, 0, BEAMFORMING_VHT_BEAMFORMEE_ENABLE);
	CHECK(beamforming_init_entry(&t_dm, 5, &out, own_addr), "an active beamformee was refused");
	CHECK(t_calls.get_bfee == 1 && t_calls.add_bfee == 1 && t_calls.update == 1,
	      "beamformee entry: looked up %u, made %u, updated %u, not 1 each", t_calls.get_bfee, t_calls.add_bfee,
	      t_calls.update);
	CHECK(!t_calls.get_bfer && !t_calls.add_bfer, "a beamformee got a beamformer entry");
	CHECK(t_bfee.beamform_entry_state == BEAMFORMING_ENTRY_STATE_INITIALIZED, "entry state %d, not initialized",
	      t_bfee.beamform_entry_state);
	CHECK(out == (u8)((0xF << 4) | 1), "index %02x, not f1", out);
	CHECK(s->mac_id == 5 && s->aid == 6 && s->ra == rows[5].mac_addr, "station info: mac_id %u, aid %u",
	      s->mac_id, s->aid);
	CHECK(!memcmp(s->my_mac_addr, own_addr, 6), "station info: not our address");

	/* the entry is there and mid-setup: refused */
	fresh();
	hook(5, WIRELESS_HT | WIRELESS_VHT, 0, BEAMFORMING_VHT_BEAMFORMEE_ENABLE);
	t_bfee.beamform_entry_state = BEAMFORMING_ENTRY_STATE_PROGRESSING;
	t_bfee_found = &t_bfee;
	CHECK(!beamforming_init_entry(&t_dm, 5, &out, own_addr), "an entry being set up was taken again");
	CHECK(!t_calls.add_bfee && !t_calls.update, "an entry being set up was made again");
}

/* an active HT station that sounds us (a beamformer): a beamformer entry, no beamformee entry */
static void test_ht_beamformer(void)
{
	u8 out = 0;

	fresh();
	t_bfer_idx = 1;
	hook(3, WIRELESS_HT, BEAMFORMING_HT_BEAMFORMER_ENABLE, 0);
	CHECK(beamforming_init_entry(&t_dm, 3, &out, own_addr), "an active beamformer was refused");
	CHECK(t_calls.get_bfer == 1 && t_calls.add_bfer == 1, "beamformer entry: looked up %u, made %u",
	      t_calls.get_bfer, t_calls.add_bfer);
	CHECK(!t_calls.get_bfee && !t_calls.add_bfee && !t_calls.update, "a beamformer got a beamformee entry");
	CHECK(out == (u8)((1 << 4) | 0xF), "index %02x, not 1f", out);
}

/* an active station without beamforming, or without HT: refused, no entry */
static void test_no_cap(void)
{
	u8 out = 0xab;

	fresh();
	hook(2, WIRELESS_HT | WIRELESS_VHT, 0, 0);
	CHECK(!beamforming_init_entry(&t_dm, 2, &out, own_addr), "a station without beamforming was taken");
	CHECK(no_entry_calls() && out == 0xab, "a station without beamforming changed an entry");

	fresh();
	hook(2, WIRELESS_OFDM, BEAMFORMING_HT_BEAMFORMEE_ENABLE, BEAMFORMING_VHT_BEAMFORMEE_ENABLE);
	CHECK(!beamforming_init_entry(&t_dm, 2, &out, own_addr), "a station without HT was taken");
	CHECK(no_entry_calls() && out == 0xab, "a station without HT changed an entry");
}

int main(void)
{
	test_no_row();
	test_vht_beamformee();
	test_ht_beamformer();
	test_no_cap();
	CHECK(t_warnings == 0, "%u kernel warnings", t_warnings);
	printf("bf-entry-test: %u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
