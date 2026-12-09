// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the TX power index the tables give a channel
 * (phy_get_pg_txpwr_idx() and phy_GetChnlIndex(), cut out of
 * hal/hal_com_phycfg.c whole into extract.h).
 *
 * What it holds:
 *   - every channel number 0..255, at every width, path and kind of rate,
 *     reads the tables inside their rows (UBSan checks every index against
 *     its array);
 *   - a channel the tables have no row for gets no power (index 0): channel
 *     0, the one the chip is on between its init and its first channel, the
 *     numbers between the bands, and 5 GHz numbers outside the tables;
 *   - a channel with a row gets its own row's index, in either band and at
 *     80 MHz from the table of 80 MHz centers.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shim.h"

HAL_DATA_TYPE test_hal;
unsigned int test_warns;

#include "extract.h"

static int failures;

#define EXPECT(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* each row its own values, so that a read from another row shows */
static void fill_tables(void)
{
	int p, i;

	memset(&test_hal, 0, sizeof(test_hal));
	for (p = 0; p < MAX_RF_PATH; p++) {
		for (i = 0; i < CENTER_CH_2G_NUM; i++) {
			test_hal.Index24G_CCK_Base[p][i] = 10 + i;
			test_hal.Index24G_BW40_Base[p][i] = 30 + i;
		}
		for (i = 0; i < CENTER_CH_5G_ALL_NUM; i++)
			test_hal.Index5G_BW40_Base[p][i] = 60 + i;
		for (i = 0; i < CENTER_CH_5G_80M_NUM; i++)
			test_hal.Index5G_BW80_Base[p][i] = 120 + i;
	}
}

static int row_5g(u8 ch)
{
	int i;

	for (i = 0; i < CENTER_CH_5G_ALL_NUM; i++)
		if (center_ch_5g_all[i] == ch)
			return i;
	return -1;
}

static int row_80m(u8 ch)
{
	int i;

	for (i = 0; i < CENTER_CH_5G_80M_NUM; i++)
		if (center_ch_5g_80m[i] == ch)
			return i;
	return -1;
}

static u8 idx(ADAPTER *a, enum rf_path path, u8 rate, enum channel_width bw, unsigned int ch, BOOLEAN *in24g)
{
	return phy_get_pg_txpwr_idx(a, path, rate, RF_1TX, bw, (u8)ch, in24g);
}

int main(void)
{
	static const u8 rates[] = { MGN_1M, MGN_6M, MGN_MCS0, MGN_MCS15, MGN_VHT1SS_MCS0, MGN_VHT4SS_MCS9 };
	static const enum channel_width bws[] = { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80 };
	ADAPTER a = { .registrypriv = { .wireless_mode = SUPPORTED_24G_NETTYPE_MSK | SUPPORTED_5G_NETTYPE_MSK } };
	unsigned int ch, b, r, p, checks = 0;
	BOOLEAN in24g;
	u8 v;

	fill_tables();

	/* the row of every number, on its own: one for 1..14 and the 5 GHz table's numbers, inside its table */
	for (ch = 0; ch <= 255; ch++) {
		BOOLEAN has = (ch >= 1 && ch <= 14) || row_5g((u8)ch) >= 0, got;
		u8 row = 0xff;

		got = phy_GetChnlIndex((u8)ch, &row, &in24g);
		EXPECT(!got == !has, "channel %u: a row %u, want %u", ch, got, has);
		if (got && ch <= 14)
			EXPECT(row == ch - 1 && in24g, "channel %u: row %u (2.4 GHz %u), want %u", ch, row, in24g, ch - 1);
		else if (got)
			EXPECT((int)row == row_5g((u8)ch) && !in24g, "channel %u: row %u (2.4 GHz %u)", ch, row, in24g);
		checks++;
	}

	/* every number, width, path and rate: the reads stay inside the rows (UBSan stops the run otherwise) */
	for (ch = 0; ch <= 255; ch++)
		for (b = 0; b < sizeof(bws) / sizeof(bws[0]); b++)
			for (p = 0; p < MAX_RF_PATH; p++)
				for (r = 0; r < sizeof(rates); r++) {
					v = idx(&a, (enum rf_path)p, rates[r], bws[b], ch, &in24g);
					checks++;
					if (ch >= 1 && ch <= 14)
						continue;
					if (row_5g((u8)ch) >= 0)
						continue;
					EXPECT(v == 0, "channel %u (no row) width %u path %u rate 0x%02x: index %u, want 0",
					       ch, (unsigned int)bws[b], p, rates[r], v);
				}

	/* channel 0: the chip's channel between its init and its first channel */
	v = idx(&a, RF_PATH_A, MGN_6M, CHANNEL_WIDTH_20, 0, &in24g);
	EXPECT(v == 0, "channel 0: index %u, want 0", v);

	/* a channel with a row reads its own row */
	for (ch = 1; ch <= 14; ch++) {
		v = idx(&a, RF_PATH_B, MGN_1M, CHANNEL_WIDTH_20, ch, &in24g);
		EXPECT(v == 10 + ch - 1 && in24g, "channel %u CCK: index %u (2.4 GHz %u), want %u", ch, v, in24g, 10 + ch - 1);
		v = idx(&a, RF_PATH_C, MGN_6M, CHANNEL_WIDTH_20, ch, &in24g);
		EXPECT(v == 30 + ch - 1, "channel %u OFDM: index %u, want %u", ch, v, 30 + ch - 1);
		checks += 2;
	}
	for (ch = 15; ch <= 255; ch++) {
		int row = row_5g((u8)ch), row80 = row_80m((u8)ch);

		if (row < 0)
			continue;
		v = idx(&a, RF_PATH_D, MGN_6M, CHANNEL_WIDTH_20, ch, &in24g);
		EXPECT(v == 60 + row && !in24g, "channel %u OFDM: index %u (2.4 GHz %u), want %d", ch, v, in24g, 60 + row);
		checks++;
		if (row80 < 0)
			continue;
		v = idx(&a, RF_PATH_A, MGN_VHT1SS_MCS0, CHANNEL_WIDTH_80, ch, &in24g);
		EXPECT(v == 120 + row80, "channel %u at 80 MHz: index %u, want %d", ch, v, 120 + row80);
		checks++;
	}

	if (failures) {
		printf("txpwr-ch-test: %d of %u checks FAILED\n", failures, checks);
		return 1;
	}
	printf("txpwr-ch-test: %u checks: every channel number reads the tables inside their rows, one without a row gets no power\n",
	       checks);
	return 0;
}
