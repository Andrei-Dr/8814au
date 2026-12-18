// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the TX power limits on 2.4 GHz: every limit table of the 8814A
 * (tables.h) loaded row by row the way the module loads it
 * (phy_set_tx_power_limit(), then phy_txpwr_lmt_post_hdl()), and looked up
 * the way the module looks a limit up (phy_get_txpwr_lmt_abs()).
 *
 * What it holds:
 *   - the tables have no 2.4 GHz VHT rows, and a VHT rate on 2.4 GHz still
 *     has a limit: for every regulation (WW too), width, channel and count
 *     of streams, the VHT limit is the HT limit;
 *   - where a table of its own (a file) gives 2.4 GHz VHT rows, one no
 *     higher than HT's is kept and one above it is lowered to it; one with
 *     no HT limit beside it is kept;
 *   - a VHT row that follows WW, or stands beside an HT row that does,
 *     never gives VHT more than HT.
 */
#include <stdio.h>

#include "shim.h"

HAL_DATA_TYPE test_hal;
struct hal_spec_t test_hal_spec = { .txgi_max = 63 };
unsigned int test_warns;

#include "extract.h"
#include "tables.h"

static int failures;

#define EXPECT(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		if (failures <= 30) { \
			printf("FAIL %s:%d: ", __FILE__, __LINE__); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} \
} while (0)

static struct dvobj_priv test_dvobj;
static _adapter test_adapter;

static void fresh(void)
{
	struct rf_ctl_t *rfctl = &test_dvobj.rf_ctl;
	_list *cur, *next;

	if (rfctl->txpwr_lmt_list.next) {
		for (cur = rfctl->txpwr_lmt_list.next; cur != &rfctl->txpwr_lmt_list; cur = next) {
			next = cur->next;
			free(LIST_CONTAINOR(cur, struct txpwr_lmt_ent, list));
		}
	}
	memset(&test_dvobj, 0, sizeof(test_dvobj));
	memset(&test_adapter, 0, sizeof(test_adapter));
	test_adapter.dvobj = &test_dvobj;
	test_adapter.registrypriv.RegEnableTxPowerLimit = 1;
	test_dvobj.primary = &test_adapter;
	_rtw_init_listhead(&test_dvobj.rf_ctl.txpwr_lmt_list);
}

static void load(const char *const *rows, unsigned int n)
{
	struct dm_struct dm = { .adapter = &test_adapter };
	unsigned int i;

	for (i = 0; i + 7 <= n; i += 7)
		phy_set_tx_power_limit(&dm, (u8 *)rows[i], (u8 *)rows[i + 1], (u8 *)rows[i + 2],
			(u8 *)rows[i + 3], (u8 *)rows[i + 4], (u8 *)rows[i + 5], (u8 *)rows[i + 6]);
	phy_txpwr_lmt_post_hdl(&test_adapter);
}

static s8 lmt(const char *regd, u8 bw, u8 tlrs, u8 ntx, u8 ch)
{
	return phy_get_txpwr_lmt_abs(&test_adapter, regd, BAND_ON_2_4G, bw, tlrs, ntx, ch, 1);
}

/* VHT's limit is HT's, read from the slots and through the lookup, for every regulation and WW */
static void expect_vht_is_ht(const char *table)
{
	struct rf_ctl_t *rfctl = &test_dvobj.rf_ctl;
	_list *cur;
	unsigned int limited = 0, regds = 0;
	u8 bw, ch, ntx;

	for (cur = rfctl->txpwr_lmt_list.next; cur != &rfctl->txpwr_lmt_list; cur = cur->next) {
		struct txpwr_lmt_ent *ent = LIST_CONTAINOR(cur, struct txpwr_lmt_ent, list);

		regds++;
		for (bw = 0; bw < MAX_2_4G_BANDWIDTH_NUM; bw++)
			for (ch = 0; ch < CENTER_CH_2G_NUM; ch++)
				for (ntx = RF_1TX; ntx < MAX_TX_COUNT; ntx++) {
					s8 ht = ent->lmt_2g[bw][TXPWR_LMT_RS_HT][ch][ntx];
					s8 vht = ent->lmt_2g[bw][TXPWR_LMT_RS_VHT][ch][ntx];
					s8 l_ht = lmt(ent->regd_name, bw, TXPWR_LMT_RS_HT, ntx, ch + 1);
					s8 l_vht = lmt(ent->regd_name, bw, TXPWR_LMT_RS_VHT, ntx, ch + 1);

					EXPECT(vht == ht, "%s %s bw %u ch %u %uT: the VHT slot holds %d, HT's %d",
						table, ent->regd_name, bw, ch + 1, ntx + 1, vht, ht);
					EXPECT(l_vht == l_ht, "%s %s bw %u ch %u %uT: VHT is limited to %d, HT to %d",
						table, ent->regd_name, bw, ch + 1, ntx + 1, l_vht, l_ht);
					if (l_ht != test_hal_spec.txgi_max)
						limited++;
				}
	}
	for (bw = 0; bw < MAX_2_4G_BANDWIDTH_NUM; bw++)
		for (ch = 1; ch <= CENTER_CH_2G_NUM; ch++)
			for (ntx = RF_1TX; ntx < MAX_TX_COUNT; ntx++)
				EXPECT(lmt("WW", bw, TXPWR_LMT_RS_VHT, ntx, ch) == lmt("WW", bw, TXPWR_LMT_RS_HT, ntx, ch),
					"%s WW bw %u ch %u %uT: VHT is limited to %d, HT to %d", table, bw, ch, ntx + 1,
					lmt("WW", bw, TXPWR_LMT_RS_VHT, ntx, ch), lmt("WW", bw, TXPWR_LMT_RS_HT, ntx, ch));

	/* the rows were read: three regulations, HT limited at both widths and every count of streams on most channels */
	EXPECT(regds >= 3, "%s: %u regulations loaded", table, regds);
	EXPECT(limited >= regds * MAX_2_4G_BANDWIDTH_NUM * MAX_TX_COUNT * 11,
		"%s: only %u HT limits loaded", table, limited);
}

static void test_tables_of_the_8814a(void)
{
	unsigned int t;

	for (t = 0; t < sizeof(test_tables) / sizeof(test_tables[0]); t++) {
		fresh();
		load(test_tables[t].rows, test_tables[t].n);
		expect_vht_is_ht(test_tables[t].name);
	}

	/* the default table's ETSI channel 1, 20 MHz, one stream: HT's row, and VHT the same */
	fresh();
	load(array_mp_8814a_txpwr_lmt, sizeof(array_mp_8814a_txpwr_lmt) / sizeof(array_mp_8814a_txpwr_lmt[0]));
	EXPECT(lmt("ETSI", CHANNEL_WIDTH_20, TXPWR_LMT_RS_HT, RF_1TX, 1) == 32, "ETSI ch 1 HT20 1T: %d",
		lmt("ETSI", CHANNEL_WIDTH_20, TXPWR_LMT_RS_HT, RF_1TX, 1));
	EXPECT(lmt("ETSI", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 1) == 32, "ETSI ch 1 VHT20 1T: %d",
		lmt("ETSI", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 1));
}

/* a table with 2.4 GHz VHT rows of its own, as a file may give */
static const char *const own_rows[] = {
	/* below HT: kept */
	"AA", "2.4G", "20M", "HT", "1T", "01", "30",
	"AA", "2.4G", "20M", "VHT", "1T", "01", "20",
	/* above HT: lowered to HT */
	"AA", "2.4G", "40M", "HT", "2T", "03", "30",
	"AA", "2.4G", "40M", "VHT", "2T", "03", "40",
	/* no HT limit beside it: kept */
	"AA", "2.4G", "20M", "VHT", "3T", "05", "25",
	/* the last channel, four streams: VHT gets HT's */
	"AA", "2.4G", "20M", "HT", "4T", "14", "22",
	/* HT follows WW, VHT has a value above WW's: VHT follows WW too */
	"BB", "2.4G", "20M", "HT", "1T", "06", "-63",
	"BB", "2.4G", "20M", "VHT", "1T", "06", "50",
	"CC", "2.4G", "20M", "HT", "1T", "06", "10",
	/* VHT follows WW, beside an HT value below the others' VHT: VHT takes HT's */
	"BB", "2.4G", "20M", "HT", "1T", "07", "30",
	"BB", "2.4G", "20M", "VHT", "1T", "07", "-63",
	"CC", "2.4G", "20M", "HT", "1T", "07", "60",
	"CC", "2.4G", "20M", "VHT", "1T", "07", "50",
};

static void test_own_vht_rows(void)
{
	fresh();
	load(own_rows, sizeof(own_rows) / sizeof(own_rows[0]));

	EXPECT(lmt("AA", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 1) == 20, "a VHT row below HT is not kept: %d",
		lmt("AA", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 1));
	EXPECT(lmt("AA", CHANNEL_WIDTH_40, TXPWR_LMT_RS_VHT, RF_2TX, 3) == 30, "a VHT row above HT is not lowered: %d",
		lmt("AA", CHANNEL_WIDTH_40, TXPWR_LMT_RS_VHT, RF_2TX, 3));
	EXPECT(lmt("AA", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_3TX, 5) == 25, "a VHT row with no HT limit is not kept: %d",
		lmt("AA", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_3TX, 5));
	EXPECT(lmt("AA", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_4TX, 9) == test_hal_spec.txgi_max,
		"a VHT slot with no row and no HT row got a limit: %d",
		lmt("AA", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_4TX, 9));

	/* channel 6: BB's HT follows WW (10, CC's) */
	EXPECT(lmt("BB", CHANNEL_WIDTH_20, TXPWR_LMT_RS_HT, RF_1TX, 6) == 10, "BB ch 6 HT: %d",
		lmt("BB", CHANNEL_WIDTH_20, TXPWR_LMT_RS_HT, RF_1TX, 6));
	EXPECT(lmt("BB", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 6) <= 10,
		"VHT beside an HT that follows WW is limited to %d, above HT's 10",
		lmt("BB", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 6));
	/* channel 7: BB's VHT follows WW, which would be CC's 50, above BB's HT of 30 */
	EXPECT(lmt("BB", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 7) == 30,
		"VHT that followed WW is limited to %d, not HT's 30",
		lmt("BB", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 7));
	EXPECT(lmt("CC", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 7) == 50, "CC ch 7 VHT: %d",
		lmt("CC", CHANNEL_WIDTH_20, TXPWR_LMT_RS_VHT, RF_1TX, 7));

	/* the rule over the whole table: VHT never above HT where HT has a limit */
	{
		const char *regds[] = { "AA", "BB", "CC", "WW" };
		unsigned int r;
		u8 bw, ch, ntx;

		for (r = 0; r < sizeof(regds) / sizeof(regds[0]); r++)
			for (bw = 0; bw < MAX_2_4G_BANDWIDTH_NUM; bw++)
				for (ch = 1; ch <= CENTER_CH_2G_NUM; ch++)
					for (ntx = RF_1TX; ntx < MAX_TX_COUNT; ntx++) {
						s8 ht = lmt(regds[r], bw, TXPWR_LMT_RS_HT, ntx, ch);
						s8 vht = lmt(regds[r], bw, TXPWR_LMT_RS_VHT, ntx, ch);

						EXPECT(ht == test_hal_spec.txgi_max || vht <= ht,
							"%s bw %u ch %u %uT: VHT %d above HT %d", regds[r], bw, ch, ntx + 1, vht, ht);
					}
	}
}

int main(void)
{
	test_tables_of_the_8814a();
	test_own_vht_rows();
	fresh();

	EXPECT(test_warns == 0, "%u warnings", test_warns);
	if (failures) {
		printf("txpwr-lmt-test: %d failures\n", failures);
		return 1;
	}
	printf("txpwr-lmt-test: ok (%u tables)\n", (unsigned int)(sizeof(test_tables) / sizeof(test_tables[0])));
	return 0;
}
