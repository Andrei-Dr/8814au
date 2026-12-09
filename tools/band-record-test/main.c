// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the HAL's record of the band (current_band_type) across the
 * chip's init, the MLME's init that follows it, later channel changes and a
 * later init of the same adapter (a resume, or an IPS leave through
 * ips_netdrv_open()). The functions under test are the module's own
 * (extract.h): init_hw_mlme_ext(), the band switch with the transmit swing
 * it sets, the TX power level of a path and the lines of the chip's init
 * that bring the baseband up and set the first channel.
 *
 * What it holds, after every init and every channel change:
 *   - the record is the band the chip is on (the MAC's REG_CCK_CHECK_8814A
 *     bit 7, which phy_SwBand8814A() decides the band change on);
 *   - the base index of the TX power tracking (default_ofdm_index) is the
 *     one a fresh load takes for that band: each band switch moves it by the
 *     difference of the two bands' swing values only when the band does
 *     change, so a later init does not move it again;
 *   - a channel on 2.4 GHz gets its CCK TX power written on every path.
 *
 * The power tracking's init is modeled (power_tracking_init()): it takes the
 * base index from the swing register of path A once and keeps it at every
 * later init (halrf_powertracking_ce.c, checked by the Makefile). The swing
 * value stands for its index in the TX scaling table: 24 is 0 dB, one step
 * is 0.5 dB.
 */
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"

#define CONFIG_IEEE80211_BAND_5GHZ

static s32 PHY_SwitchWirelessBand8814A(PADAPTER Adapter, u8 Band);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "extract.h"
#pragma GCC diagnostic pop

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL %s: ", ctx); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char ctx[160];

/* the chip: its MAC bytes, path A's swing register, the CCK TX power last written per path */
static u8 mac[0x2000];
static u32 swing_a;
static int cck_ch[RF_PATH_MAX];
static s8 efuse_db[2];	/* the TX BB swing of each band, in dB, as PHY_GetTxBBSwing_8814A() reads it */

u8 rtw_read8(PADAPTER a, u32 addr)
{
	(void)a;
	if (addr >= sizeof(mac))
		abort();
	return mac[addr];
}

void rtw_write8(PADAPTER a, u32 addr, u8 v)
{
	(void)a;
	if (addr >= sizeof(mac))
		abort();
	mac[addr] = v;
}

void phy_set_bb_reg(PADAPTER a, u32 addr, u32 mask, u32 data)
{
	(void)a;
	if (addr == rA_TxScale_Jaguar && mask == 0xFFE00000)
		swing_a = data;
}

static u32 swing_index(s8 db)
{
	return (u32)(24 + 2 * db);
}

/* as the module's: the band's swing, and that band's difference kept for the band switch */
u32 PHY_GetTxBBSwing_8814A(PADAPTER a, BAND_TYPE band, enum rf_path path)
{
	struct dm_rf_calibration_struct *c = &a->hal.odmpriv.rf_calibrate_info;

	(void)path;
	if (band == BAND_ON_2_4G)
		c->bb_swing_diff_2g = efuse_db[0];
	else
		c->bb_swing_diff_5g = efuse_db[1];
	return swing_index(efuse_db[band == BAND_ON_5G]);
}

static u8 rates_cck[4], rates_ofdm[8], rates_ht1[8], rates_ht2[8], rates_ht3[8], rates_ht4[8];
static u8 rates_vht1[10], rates_vht2[10], rates_vht3[10], rates_vht4[10];
struct rate_section_ent rates_by_sections[RATE_SECTION_NUM] = {
	{ 1, 4, rates_cck }, { 1, 8, rates_ofdm }, { 1, 8, rates_ht1 }, { 2, 8, rates_ht2 }, { 3, 8, rates_ht3 },
	{ 4, 8, rates_ht4 }, { 1, 10, rates_vht1 }, { 2, 10, rates_vht2 }, { 3, 10, rates_vht3 }, { 4, 10, rates_vht4 },
};

void PHY_SetTxPowerIndexByRateArray(PADAPTER a, enum rf_path path, enum channel_width bw, u8 ch, u8 *rates, u8 n)
{
	(void)a; (void)bw; (void)n;
	if (rates == rates_cck)
		cck_ch[path] = ch;
}

/*
 * The HAL's channel set as phy_SwChnlAndSetBwMode8814A() runs it: the band
 * change, if any, on the MAC's band (phy_SwChnl8814A() -> phy_SwBand8814A()),
 * then the TX power level of the channel on every path
 * (rtw_hal_set_tx_power_level() -> PHY_SetTxPowerLevel8814()).
 */
void rtw_hal_set_chnl_bw(PADAPTER a, u8 ch, enum channel_width bw, u8 off40, u8 off80)
{
	u8 path;

	(void)off40; (void)off80;
	a->hal.current_channel = ch;
	a->hal.current_channel_bw = bw;
	phy_SwBand8814A(a, ch);
	for (path = RF_PATH_A; path <= RF_PATH_D; path++)
		phy_set_tx_power_level_by_path(a, ch, path);
}

void set_channel_bwmode(PADAPTER a, unsigned char ch, unsigned char off, unsigned short bw)
{
	(void)off; (void)bw;
	rtw_hal_set_chnl_bw(a, ch, CHANNEL_WIDTH_20, 0, 0);
}

/* odm_txpowertracking_thermal_meter_init(): the base index from 0xc1c, once */
static void power_tracking_init(PADAPTER a)
{
	struct dm_rf_calibration_struct *c = &a->hal.odmpriv.rf_calibrate_info;

	if (!c->default_bb_swing_index_flag) {
		c->default_ofdm_index = (u8)swing_a;
		c->default_bb_swing_index_flag = true;
	}
}

/*
 * One init of the chip as rtw_hal_init() runs it: the chip comes up with its
 * registers reset, the init's band and first channel (usb_halinit.c), the
 * power tracking's init (rtl8814_InitHalDm(), later in the same init), then
 * the MLME's init (hal_intf.c).
 */
static void hal_init(PADAPTER a)
{
	memset(mac, 0, sizeof(mac));
	swing_a = 0;
	init_band_and_channel(a);
	power_tracking_init(a);
	init_hw_mlme_ext(a);
}

static u8 chip_band(void)
{
	return (mac[REG_CCK_CHECK_8814A] & BIT7) ? BAND_ON_5G : BAND_ON_2_4G;
}

static void check_state(PADAPTER a)
{
	struct dm_rf_calibration_struct *c = &a->hal.odmpriv.rf_calibrate_info;
	u8 band = chip_band(), ch = a->hal.current_channel;
	int p;

	CHECK(band == (ch > 14 ? BAND_ON_5G : BAND_ON_2_4G), "the chip is on band %u for channel %u", band, ch);
	CHECK(a->hal.current_band_type == band, "the HAL's record of the band is %u, the chip is on %u",
	      a->hal.current_band_type, band);
	CHECK(c->default_ofdm_index == swing_index(efuse_db[band == BAND_ON_5G]),
	      "the power tracking's base index is %u, a fresh load takes %u", c->default_ofdm_index,
	      swing_index(efuse_db[band == BAND_ON_5G]));
	if (band == BAND_ON_2_4G)
		for (p = RF_PATH_A; p <= RF_PATH_D; p++)
			CHECK(cck_ch[p] == ch, "path %d: the CCK TX power was last written for channel %d, on channel %u",
			      p, cck_ch[p], ch);
}

static void retune(PADAPTER a, u8 ch)
{
	a->mlmeextpriv.cur_channel = ch;
	set_channel_bwmode(a, ch, 0, 0);
}

static const s8 swings[][2] = { { 0, -3 }, { -3, 0 }, { 0, 0 }, { -6, -3 }, { -9, 0 } };
static const u8 first_ch[] = { 1, 6, 13, 36, 100, 149 };
static const u8 moves[] = { 11, 1, 36, 6, 149, 165, 13, 2 };

static int runs;

static void scenario(const s8 db[2], u8 first)
{
	static struct adapter ad;
	PADAPTER a = &ad;
	unsigned int i, r;

	memset(&ad, 0, sizeof(ad));
	memset(cck_ch, 0, sizeof(cck_ch));
	efuse_db[0] = db[0];
	efuse_db[1] = db[1];
	ad.registrypriv.channel = first;
	ad.mlmeextpriv.cur_channel = first;
	ad.hal.NumTotalRFPath = 4;

	snprintf(ctx, sizeof(ctx), "swing 2.4 GHz %d dB, 5 GHz %d dB, rtw_channel %u, fresh load", db[0], db[1], first);
	hal_init(a);
	check_state(a);
	runs++;

	for (r = 1; r <= 3; r++) {
		snprintf(ctx, sizeof(ctx), "swing %d/%d dB, rtw_channel %u, init %u on channel %u", db[0], db[1], first,
			 r + 1, first);
		hal_init(a);
		check_state(a);
		runs++;
	}

	for (i = 0; i < ARRAY_SIZE(moves); i++) {
		snprintf(ctx, sizeof(ctx), "swing %d/%d dB, rtw_channel %u, channel %u", db[0], db[1], first, moves[i]);
		retune(a, moves[i]);
		check_state(a);
		snprintf(ctx, sizeof(ctx), "swing %d/%d dB, rtw_channel %u, init on channel %u", db[0], db[1], first,
			 moves[i]);
		hal_init(a);
		check_state(a);
		runs += 2;
	}
}

int main(void)
{
	unsigned int s, f;

	for (s = 0; s < ARRAY_SIZE(swings); s++)
		for (f = 0; f < ARRAY_SIZE(first_ch); f++)
			scenario(swings[s], first_ch[f]);

	if (failures) {
		printf("band-record-test: %d checks failed\n", failures);
		return 1;
	}
	printf("band-record-test: %d inits and channel changes over %zu swing pairs and %zu first channels: the record is the chip's band, the power tracking's base is a fresh load's, CCK TX power is written on 2.4 GHz: ok\n",
	       runs, ARRAY_SIZE(swings), ARRAY_SIZE(first_ch));
	return 0;
}
