// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the order in which the 8814A is retuned, and of the receiver
 * re-arm that ends every retune. The functions under test are the module's
 * own (extract.h, cut out of hal/rtl8814a/rtl8814a_phycfg.c), run against
 * register access that records each operation (shim.h).
 *
 * What it holds, each from a measurement on the adapter:
 *   - a band change writes the RF (0x18, every path, once) before the
 *     baseband changes band; inside a band the vendor's order stays;
 *   - the chip's init makes no band change of its own: it brings the
 *     baseband up on 2.4 GHz, and a first channel on 5 GHz is reached by
 *     the band change above;
 *   - every retune ends with the initial gain of all four paths written to
 *     another value and back, after the last thing that touches the RF;
 *   - the re-arm and the gain control's own write of those registers
 *     (phydm_write_dig_reg(), cut out of hal/phydm/phydm_dig.c) exclude each
 *     other: with the gain control writing in the middle of a re-arm, the
 *     registers end up with what the gain control wrote;
 *   - after every change the driver names the band of the channel it is on
 *     (current_band_type), also when the baseband did not have to move.
 */
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"
#include "rtw_rx_rearm.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "extract.h"
#pragma GCC diagnostic pop

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static const u32 igi_regs[4] = { rA_IGI_Jaguar, rB_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2 };

static struct adapter ad;

static void reset(void)
{
	memset(&ad, 0, sizeof(ad));
	memset(bb_reg, 0, sizeof(bb_reg));
	bb_band_reg = 0;
	ad.hal.odmpriv.adapter = &ad;
	ad.hal.NumTotalRFPath = 4;
}

/* the log starts here; the gains differ per path */
static void start_log(void)
{
	static const u32 igi[4] = { 0x1c, 0x20, 0x00, 0x7f };
	unsigned int i;

	nev = 0;
	igi_depth = igi_lock_errors = igi_unlocked = 0;
	igi_waiter = NULL;
	bb_w_hook = NULL;
	for (i = 0; i < 4; i++)
		bb_reg[igi_regs[i] / 4] = igi[i] | 0xabcd00; /* other bits of the register stay */
}

/*
 * A device on @from with a change to @to pending, the flags set by hand: for
 * the cases the driver's entry does not produce in one request.
 */
static void setup(u8 from, u8 to)
{
	reset();
	bb_band_reg = from > 14 ? BIT7 : 0;
	ad.hal.current_channel = to;
	ad.hal.bSwChnl = from != to;
	start_log();
}

/*
 * A device brought to @from, 20 MHz, through the driver's own entry
 * (PHY_SetSwChnlBWMode8814()): its record of the channel, the center and the
 * width, and so the flags of the next request, are the module's.
 */
static void arrive(u8 from)
{
	reset();
	PHY_SetSwChnlBWMode8814(&ad, from, CHANNEL_WIDTH_20, 0, 0);
	start_log();
}

static u32 rf18_want(u8 ch)
{
	u32 ag = ch <= 14 ? 0 : ch <= 64 ? 0x101 : ch <= 140 ? 0x301 : 0x501;

	return ch | (ag << 8);
}

static int first(enum ev_type type)
{
	unsigned int i;

	for (i = 0; i < nev; i++)
		if (evlog[i].type == type)
			return (int)i;
	return -1;
}

static int last(enum ev_type type)
{
	int i;

	for (i = (int)nev - 1; i >= 0; i--)
		if (evlog[i].type == type)
			return i;
	return -1;
}

static unsigned int count(enum ev_type type)
{
	unsigned int i, n = 0;

	for (i = 0; i < nev; i++)
		n += evlog[i].type == type;
	return n;
}

/* RF 0x18: each path once, in path order, with the band and channel bits of @ch */
static void check_rf18(u8 ch, const char *what)
{
	unsigned int i, seen = 0;

	for (i = 0; i < nev; i++) {
		if (evlog[i].type != EV_RF_W)
			continue;
		CHECK(evlog[i].a == seen, "%s: RF write %u is for path %u", what, seen, evlog[i].a);
		CHECK(evlog[i].b == RF_CHNLBW_Jaguar, "%s: RF register 0x%x", what, evlog[i].b);
		CHECK(evlog[i].c == (BIT18 | BIT17 | BIT16 | BIT9 | BIT8 | bMaskByte0), "%s: RF mask 0x%x", what, evlog[i].c);
		CHECK(evlog[i].d == rf18_want(ch), "%s: RF 0x18 = 0x%x, want 0x%x", what, evlog[i].d, rf18_want(ch));
		seen++;
	}
	CHECK(seen == 4, "%s: RF 0x18 written %u times, want once per path", what, seen);
}

/* where the re-arm starts: everything else of a retune comes before it */
static int rearm_at(void)
{
	return last(EV_LOCK);
}

/*
 * The re-arm: the last operations are the lock of the initial gain
 * registers, for A, B, C and D in turn the initial gain read, written to
 * another value, then to the value it had, and the unlock.
 */
static void check_rearm_last(const u32 *igi_before, const char *what)
{
	unsigned int p;
	int l = rearm_at();

	CHECK(nev >= 14 && l == (int)nev - 14 && evlog[nev - 1].type == EV_UNLOCK,
	      "%s: the retune does not end with the re-arm under the lock of the gain registers (%u operations, lock at %d)", what, nev, l);
	CHECK(!igi_unlocked && !igi_lock_errors && !igi_depth, "%s: %u accesses to an initial gain without the lock, %u lock errors, depth %u",
	      what, igi_unlocked, igi_lock_errors, igi_depth);
	if (nev < 14 || l != (int)nev - 14)
		return;
	for (p = 0; p < 4; p++) {
		const struct ev *r = &evlog[l + 1 + 3 * p], *w1 = r + 1, *w2 = r + 2;
		u32 old = igi_before[p] & RTW_RX_REARM_IGI_MASK;

		CHECK(r->type == EV_BB_R && r->a == igi_regs[p] && r->b == RTW_RX_REARM_IGI_MASK, "%s: path %u: the gain is not read first", what, p);
		CHECK(w1->type == EV_BB_W && w2->type == EV_BB_W, "%s: path %u: the retune does not end with the re-arm", what, p);
		CHECK(w1->a == igi_regs[p] && w2->a == igi_regs[p], "%s: path %u: registers 0x%x 0x%x", what, p, w1->a, w2->a);
		CHECK(w1->b == RTW_RX_REARM_IGI_MASK && w2->b == RTW_RX_REARM_IGI_MASK, "%s: path %u: mask", what, p);
		CHECK(w1->c != old, "%s: path %u: the first write is the value the register holds (0x%x)", what, p, old);
		CHECK(w1->c <= RTW_RX_REARM_IGI_MASK, "%s: path %u: gain 0x%x outside the field", what, p, w1->c);
		CHECK(w2->c == old, "%s: path %u: gain left at 0x%x, was 0x%x", what, p, w2->c, old);
		CHECK(bb_reg[igi_regs[p] / 4] == igi_before[p], "%s: path %u: register 0x%x, was 0x%x", what, p,
		      bb_reg[igi_regs[p] / 4], igi_before[p]);
	}
}

static void snapshot_igi(u32 *igi)
{
	unsigned int p;

	for (p = 0; p < 4; p++)
		igi[p] = bb_reg[igi_regs[p] / 4];
}

static void test_rule(void)
{
	unsigned int igi;

	for (igi = 0; igi <= RTW_RX_REARM_IGI_MASK; igi++) {
		unsigned int v = rtw_rx_rearm_igi(igi);

		CHECK(v != igi, "gain 0x%x: the same value", igi);
		CHECK(v <= RTW_RX_REARM_IGI_MASK, "gain 0x%x: 0x%x is outside the field", igi, v);
		CHECK(v + RTW_RX_REARM_IGI_STEP == igi || igi + RTW_RX_REARM_IGI_STEP == v, "gain 0x%x: 0x%x is not one step away", igi, v);
	}
	CHECK(rtw_rx_rearm_igi(0x1c) == 0x1a, "the step goes down where it can");
}

/*
 * What the driver's own flags make of a request for another channel: the HAL
 * keeps the old channel as the center, so the bandwidth is set too, in the
 * same retune, after the channel. EV_BW stands for that step, which writes RF
 * 0x18 once more on every path (its width bits, read and written back) under
 * a baseband that has changed band already: every measured switch had it.
 */
static void check_bw_follows(enum channel_width bw, const char *what)
{
	CHECK(count(EV_BW) == 1 && evlog[first(EV_BW)].a == (u32)bw, "%s: the bandwidth is set %u times", what, count(EV_BW));
	CHECK(first(EV_BW) > last(EV_RF_W) && first(EV_BW) > last(EV_BAND) && first(EV_BW) < rearm_at(),
	      "%s: the bandwidth is set at %d: not after the channel and before the re-arm", what, first(EV_BW));
	CHECK(!ad.hal.bSwChnl && !ad.hal.bSetChnlBW && !ad.hal.bSwChnlAndSetBWInProgress, "%s: switch left pending", what);
}

/* @to is the center channel the HAL is given for @bw */
static void test_band_change(u8 from, u8 to, enum channel_width bw)
{
	char what[32];
	u32 igi[4];

	snprintf(what, sizeof(what), "%u -> %u", from, to);
	arrive(from);
	snapshot_igi(igi);
	PHY_SetSwChnlBWMode8814(&ad, to, bw, 0, 0);

	CHECK(ad.hal.current_channel == to && ad.hal.current_channel_bw == bw, "%s: on %u", what, ad.hal.current_channel);
	CHECK(count(EV_BAND) == 1, "%s: %u baseband band switches", what, count(EV_BAND));
	CHECK(evlog[first(EV_BAND)].a == (to > 14 ? BAND_ON_5G : BAND_ON_2_4G), "%s: wrong band", what);
	CHECK(ad.hal.current_band_type == (to > 14 ? BAND_ON_5G : BAND_ON_2_4G), "%s: the band is named %u", what,
	      ad.hal.current_band_type);
	check_rf18(to, what);
	CHECK(last(EV_RF_W) < first(EV_BAND), "%s: RF 0x18 written after the baseband changed band", what);
	check_bw_follows(bw, what);
	CHECK(count(EV_TXPWR) == 1 && last(EV_TXPWR) < rearm_at(), "%s: transmit power set after the re-arm", what);
	check_rearm_last(igi, what);
}

static void test_same_band(u8 from, u8 to)
{
	char what[32];
	u32 igi[4];
	int fc = -1, agc = -1;
	unsigned int i;

	snprintf(what, sizeof(what), "%u -> %u", from, to);
	arrive(from);
	snapshot_igi(igi);
	PHY_SetSwChnlBWMode8814(&ad, to, CHANNEL_WIDTH_20, 0, 0);

	CHECK(count(EV_BAND) == 0, "%s: baseband band switch inside a band", what);
	CHECK(ad.hal.current_band_type == (to > 14 ? BAND_ON_5G : BAND_ON_2_4G), "%s: the band is named %u", what,
	      ad.hal.current_band_type);
	check_rf18(to, what);
	check_bw_follows(CHANNEL_WIDTH_20, what);
	for (i = 0; i < nev; i++) {
		if (evlog[i].type == EV_BB_W && evlog[i].a == rFc_area_Jaguar)
			fc = (int)i;
		if (evlog[i].type == EV_BB_W && evlog[i].a == rAGC_table_Jaguar2)
			agc = (int)i;
	}
	/* the vendor's order inside a band: it never left the receiver deaf */
	CHECK(fc >= 0 && fc < first(EV_RF_W), "%s: RF 0x18 written before the fc area", what);
	if (to > 14)
		CHECK(agc > last(EV_RF_W), "%s: AGC table set before RF 0x18", what);
	check_rearm_last(igi, what);
}

/*
 * The chip's init, from the baseband's configuration to the first channel
 * (the lines of rtl8814au_hal_init(), cut out of usb_halinit.c), with
 * rtw_channel = @ch. The HAL's record of the channel is 0 there, as the init
 * sets it. Whatever the band register held, the baseband comes up on 2.4 GHz
 * first, and a channel on 5 GHz gets the RF written before the baseband
 * changes to 5 GHz, once.
 */
static void test_init(u8 ch)
{
	char what[32];
	u32 igi[4];

	snprintf(what, sizeof(what), "init on %u", ch);
	reset();
	bb_band_reg = BIT7; /* left over: the init must not go by it */
	ad.registrypriv.channel = ch;
	start_log();
	snapshot_igi(igi);
	init_band_and_channel(&ad);

	CHECK(ad.hal.current_channel == ch && ad.hal.current_channel_bw == CHANNEL_WIDTH_20, "%s: on %u", what, ad.hal.current_channel);
	CHECK(nev && evlog[0].type == EV_BAND && evlog[0].a == BAND_ON_2_4G, "%s: the baseband does not come up on 2.4 GHz first", what);
	CHECK(count(EV_BAND) == (ch > 14 ? 2u : 1u), "%s: %u baseband band switches", what, count(EV_BAND));
	check_rf18(ch, what);
	if (ch > 14) {
		CHECK(evlog[last(EV_BAND)].a == BAND_ON_5G, "%s: the baseband does not end on 5 GHz", what);
		CHECK(first(EV_RF_W) > first(EV_BAND) && last(EV_RF_W) < last(EV_BAND),
		      "%s: RF 0x18 is not written between the baseband coming up on 2.4 GHz and its change to 5 GHz", what);
	} else {
		CHECK(first(EV_RF_W) > last(EV_BAND), "%s: RF 0x18 written before the baseband is up", what);
	}
	check_bw_follows(CHANNEL_WIDTH_20, what);
	CHECK(count(EV_TXPWR) == 1 && last(EV_TXPWR) < rearm_at(), "%s: transmit power set after the re-arm", what);
	check_rearm_last(igi, what);
}

/*
 * The band the driver names (current_band_type: the TX power read-back, the
 * response rates and the gain control read it) after the chip is brought up.
 * The chip's init (the lines of usb_halinit.c) sets rtw_channel = @first;
 * init_hw_mlme_ext() then forgets the channel and the width, so that its
 * channel set is made in full, keeps the band, and sets the MLME's channel,
 * which is rtw_channel again (init_mlme_ext_priv_value(); the Makefile holds
 * those lines). The baseband is on the band of @first already and does not
 * move, on 2.4 GHz and on 5 GHz alike: that set must name the band, from the
 * record the init left (@rec 0), and from one that names no band (1) or the
 * other band (2). A later change to @ch (0: none) must leave the band of @ch
 * named, also when it stays inside the band.
 */
static void test_band_after_init_rec(u8 first, u8 ch, int rec)
{
	char what[64];

	snprintf(what, sizeof(what), "init on %u (record %d), then %u", first, rec, ch);
	reset();
	ad.registrypriv.channel = first;
	init_band_and_channel(&ad);
	ad.hal.current_channel = 0;
	ad.hal.current_channel_bw = CHANNEL_WIDTH_MAX;
	if (rec == 1)
		ad.hal.current_band_type = BAND_MAX;
	else if (rec == 2)
		ad.hal.current_band_type = first > 14 ? BAND_ON_2_4G : BAND_ON_5G;
	start_log();
	PHY_SetSwChnlBWMode8814(&ad, first, CHANNEL_WIDTH_20, 0, 0);

	CHECK(ad.hal.current_channel == first && ad.hal.current_channel_bw == CHANNEL_WIDTH_20, "%s: on %u", what,
	      ad.hal.current_channel);
	CHECK(ad.hal.current_band_type == (first > 14 ? BAND_ON_5G : BAND_ON_2_4G),
	      "%s: after init_hw_mlme_ext() the band is named %u", what, ad.hal.current_band_type);
	CHECK(count(EV_BAND) == 0, "%s: %u baseband band switches in init_hw_mlme_ext()", what, count(EV_BAND));
	check_rf18(first, what);
	if (!ch)
		return;

	start_log();
	PHY_SetSwChnlBWMode8814(&ad, ch, CHANNEL_WIDTH_20, 0, 0);

	CHECK(ad.hal.current_channel == ch && ad.hal.current_channel_bw == CHANNEL_WIDTH_20, "%s: on %u", what,
	      ad.hal.current_channel);
	CHECK(ad.hal.current_band_type == (ch > 14 ? BAND_ON_5G : BAND_ON_2_4G), "%s: the band is named %u", what,
	      ad.hal.current_band_type);
	CHECK(count(EV_BAND) == ((first > 14) != (ch > 14)), "%s: %u baseband band switches", what, count(EV_BAND));
	check_rf18(ch, what);
}

static void test_band_after_init(u8 first, u8 ch)
{
	int rec;

	for (rec = 0; rec < 3; rec++)
		test_band_after_init_rec(first, ch, rec);
}

/*
 * The branch for a channel switch by the firmware. Nothing in this driver
 * sets RegFWOffload to 2, so it never runs: this only holds that the branch
 * was left as it was (the firmware would write the RF, the driver does not).
 */
static void test_fw_offload(void)
{
	u32 igi[4];

	setup(6, 104);
	ad.hal.RegFWOffload = 2;
	snapshot_igi(igi);
	phy_SwChnlAndSetBwMode8814A(&ad);
	CHECK(count(EV_RF_W) == 0, "the unused firmware-switch branch: the driver writes the RF there now");
	CHECK(count(EV_H2C) == 1 && count(EV_BAND) == 1 && first(EV_BAND) < first(EV_H2C), "the unused firmware-switch branch: order changed");
	check_rearm_last(igi, "the unused firmware-switch branch");
}

static void test_pseudo_rf(void)
{
	setup(6, 104);
	ad.hal.rf_chip = RF_PSEUDO_11N;
	phy_SwChnlAndSetBwMode8814A(&ad);
	CHECK(count(EV_RF_W) == 0, "pseudo RF: RF 0x18 written");
	CHECK(count(EV_BAND) == 1, "pseudo RF: no baseband band switch");
}

static void test_bw_only_and_iqk(void)
{
	u32 igi[4];

	setup(40, 40);
	ad.hal.bSetChnlBW = 1;
	ad.hal.bNeedIQK = 1;
	snapshot_igi(igi);
	phy_SwChnlAndSetBwMode8814A(&ad);
	CHECK(count(EV_RF_W) == 0 && count(EV_BAND) == 0, "bandwidth only: the channel was written");
	CHECK(count(EV_BW) == 1 && count(EV_IQK) == 1, "bandwidth only: bandwidth or IQK missing");
	CHECK(last(EV_IQK) < rearm_at(), "the IQK runs after the re-arm");
	check_rearm_last(igi, "bandwidth only, with IQK");
	CHECK(!ad.hal.bNeedIQK && !ad.hal.bSetChnlBW, "bandwidth only: left pending");
}

static void test_mp_mode(void)
{
	u32 igi[4];

	setup(6, 36);
	ad.registrypriv.mp_mode = 1;
	snapshot_igi(igi);
	phy_SwChnlAndSetBwMode8814A(&ad);
	CHECK(count(EV_IQK) == 1, "MP mode: no IQK");
	check_rearm_last(igi, "MP mode");
}

static void test_cannot_run(void)
{
	setup(6, 104);
	ad.cannot_run = true;
	phy_SwChnlAndSetBwMode8814A(&ad);
	CHECK(nev == 0, "a device that cannot run: %u operations", nev);

	arrive(6);
	ad.cannot_run = true;
	PHY_SetSwChnlBWMode8814(&ad, 104, CHANNEL_WIDTH_20, 0, 0);
	CHECK(nev == 0 && ad.hal.current_channel == 6, "a device that cannot run, asked for 104: %u operations, on %u", nev, ad.hal.current_channel);
}

/* the channel and width the device is on, asked for again: nothing is written, the receiver is left as it is */
static void test_same_request(void)
{
	arrive(6);
	PHY_SetSwChnlBWMode8814(&ad, 6, CHANNEL_WIDTH_20, 0, 0);
	CHECK(nev == 0, "the same channel again: %u operations", nev);
}

/* the gain control's write: the registers and its record of them inside one hold of the lock */
static void test_gain_control_write(void)
{
	setup(6, 6);
	ad.hal.odmpriv.dm_dig_table.cur_ig_value = 0x20;
	phydm_write_dig_reg(&ad.hal.odmpriv, 0x2a);
	CHECK(nev == 3 && evlog[0].type == EV_LOCK && evlog[1].type == EV_DIG_W && evlog[2].type == EV_UNLOCK,
	      "the gain control: not lock, registers, unlock (%u operations)", nev);
	CHECK(nev == 3 && evlog[1].a == 0x2a && evlog[2].a == 0x2a, "the gain control: its record changes after the lock is released");
	CHECK(ad.hal.odmpriv.dm_dig_table.cur_ig_value == 0x2a, "the gain control: record 0x%x", ad.hal.odmpriv.dm_dig_table.cur_ig_value);
	CHECK(!igi_unlocked && !igi_lock_errors && !igi_depth, "the gain control: %u accesses without the lock, %u lock errors, depth %u",
	      igi_unlocked, igi_lock_errors, igi_depth);
}

/*
 * The gain control, in another thread, wants to write a new gain right after
 * the @race_at-th write of the re-arm. A thread that finds the lock held
 * waits and runs when it is released; one that finds it free runs at once,
 * in the middle of the re-arm.
 */
#define RACE_OLD 0x20
#define RACE_NEW 0x22
static unsigned int race_at, race_seen;

static void race_gain_control(void)
{
	phydm_write_dig_reg(&ad.hal.odmpriv, RACE_NEW);
}

static void race_hook(u32 reg)
{
	if (!is_igi_reg(reg) || ++race_seen != race_at)
		return;
	if (igi_depth)
		igi_waiter = race_gain_control;
	else
		race_gain_control();
}

static void test_rearm_against_gain_control(void)
{
	unsigned int n, p;

	for (n = 1; n <= 8; n++) {
		setup(6, 104);
		for (p = 0; p < 4; p++)
			bb_reg[igi_regs[p] / 4] = RACE_OLD | 0xabcd00;
		ad.hal.odmpriv.dm_dig_table.cur_ig_value = RACE_OLD;
		race_at = n;
		race_seen = 0;
		bb_w_hook = race_hook;
		phy_SwChnlAndSetBwMode8814A(&ad);
		bb_w_hook = NULL;

		CHECK(race_seen == 8, "write %u: the re-arm made %u writes", n, race_seen);
		CHECK(count(EV_DIG_W) == 1 && ad.hal.odmpriv.dm_dig_table.cur_ig_value == RACE_NEW, "write %u: the gain control did not write", n);
		for (p = 0; p < 4; p++)
			CHECK(bb_reg[igi_regs[p] / 4] == (RACE_NEW | 0xabcd00),
			      "the gain control writing after write %u of the re-arm: path %u holds 0x%x, the gain control's record says 0x%x",
			      n, p, bb_reg[igi_regs[p] / 4] & RTW_RX_REARM_IGI_MASK, RACE_NEW);
		CHECK(!igi_unlocked && !igi_lock_errors && !igi_depth, "write %u: %u accesses without the lock, %u lock errors, depth %u",
		      n, igi_unlocked, igi_lock_errors, igi_depth);
	}
}

int main(void)
{
	static const u8 cross[][2] = {
		{ 6, 36 }, { 6, 104 }, { 1, 140 }, { 11, 149 }, { 14, 165 },
		{ 36, 6 }, { 104, 6 }, { 140, 1 }, { 161, 11 }, { 64, 13 },
	};
	static const u8 inside[][2] = {
		{ 1, 6 }, { 6, 11 }, { 13, 14 }, { 36, 40 }, { 40, 104 }, { 104, 100 }, { 100, 140 }, { 140, 149 }, { 165, 36 },
	};
	/* a band change that also changes the width: from, the center the HAL is given, the width */
	static const u8 wide[][3] = {
		{ 6, 42, CHANNEL_WIDTH_80 }, { 6, 38, CHANNEL_WIDTH_40 }, { 11, 106, CHANNEL_WIDTH_80 },
		{ 1, 155, CHANNEL_WIDTH_80 }, { 161, 3, CHANNEL_WIDTH_40 },
	};
	/* rtw_channel: the first channel the chip's init sets */
	static const u8 first_ch[] = { 1, 6, 14, 36, 64, 104, 140, 149, 165 };
	/* rtw_channel, then the first change after init_hw_mlme_ext() (0: none) */
	static const u8 after_init[][2] = {
		{ 1, 0 }, { 6, 11 }, { 14, 1 }, { 36, 0 }, { 104, 149 }, { 165, 36 }, { 1, 36 }, { 149, 6 },
	};
	unsigned int i;

	/*
	 * A sanitizer that stops the run ends the process at once, with no
	 * flush of stdio: the failure lines printed before must already be
	 * out, not in a buffer.
	 */
	setvbuf(stdout, NULL, _IONBF, 0);
	test_rule();
	for (i = 0; i < ARRAY_SIZE(cross); i++)
		test_band_change(cross[i][0], cross[i][1], CHANNEL_WIDTH_20);
	for (i = 0; i < ARRAY_SIZE(wide); i++)
		test_band_change(wide[i][0], wide[i][1], (enum channel_width)wide[i][2]);
	for (i = 0; i < ARRAY_SIZE(inside); i++)
		test_same_band(inside[i][0], inside[i][1]);
	for (i = 0; i < ARRAY_SIZE(first_ch); i++)
		test_init(first_ch[i]);
	for (i = 0; i < ARRAY_SIZE(after_init); i++)
		test_band_after_init(after_init[i][0], after_init[i][1]);
	test_fw_offload();
	test_pseudo_rf();
	test_bw_only_and_iqk();
	test_mp_mode();
	test_cannot_run();
	test_same_request();
	test_gain_control_write();
	test_rearm_against_gain_control();

	if (failures) {
		printf("rx-rearm-test: %d checks failed\n", failures);
		return 1;
	}
	printf("rx-rearm-test: %zu band changes, %zu moves inside a band, the chip's init on %zu first channels, the band named after it on %zu, 6 special cases, the gain rule over its whole field, the gain control writing at each of the 8 writes of a re-arm: ok\n",
	       ARRAY_SIZE(cross) + ARRAY_SIZE(wide), ARRAY_SIZE(inside), ARRAY_SIZE(first_ch), ARRAY_SIZE(after_init));
	return 0;
}
