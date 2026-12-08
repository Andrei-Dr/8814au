// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the receiver re-arm that ends every retune of the 8814A. The
 * functions under test are the module's own (extract.h, cut out of
 * hal/rtl8814a/rtl8814a_phycfg.c), run against register access that records
 * each operation (shim.h).
 *
 * What it holds, from measurements on the adapter: every retune ends with
 * the initial gain of all four paths written to another value and back,
 * after the last thing that touches the RF.
 */
#include <stdio.h>
#include <stdlib.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "shim.h"
#include "rtw_rx_rearm.h"

/* the channel half of a retune is not under test here: it writes the RF */
static void phy_SwChnl8814A(PADAPTER a)
{
	ev_add(EV_RF_W, RF_PATH_A, RF_CHNLBW_Jaguar, bMaskByte0, a->hal.current_channel);
}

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

/* a device on @from, asked to go to @to; the gains differ per path */
static void setup(u8 from, u8 to)
{
	static const u32 igi[4] = { 0x1c, 0x20, 0x00, 0x7f };
	unsigned int i;

	memset(&ad, 0, sizeof(ad));
	memset(bb_reg, 0, sizeof(bb_reg));
	nev = 0;
	bb_band_reg = from > 14 ? BIT7 : 0;
	ad.hal.NumTotalRFPath = 4;
	ad.hal.current_channel = to;
	ad.hal.bSwChnl = from != to;
	for (i = 0; i < 4; i++)
		bb_reg[igi_regs[i] / 4] = igi[i] | 0xabcd00; /* other bits of the register stay */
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

/*
 * The re-arm: the last eight operations are, for A, B, C and D in turn, the
 * initial gain written to another value, then to the value it had.
 */
static void check_rearm_last(const u32 *igi_before, const char *what)
{
	unsigned int p;

	CHECK(nev >= 8, "%s: %u operations", what, nev);
	if (nev < 8)
		return;
	for (p = 0; p < 4; p++) {
		const struct ev *w1 = &evlog[nev - 8 + 2 * p], *w2 = w1 + 1;
		u32 old = igi_before[p] & RTW_RX_REARM_IGI_MASK;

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

static void test_channel_switch(u8 from, u8 to)
{
	char what[32];
	u32 igi[4];

	snprintf(what, sizeof(what), "%u -> %u", from, to);
	setup(from, to);
	snapshot_igi(igi);
	phy_SwChnlAndSetBwMode8814A(&ad);

	CHECK(count(EV_RF_W) == 1, "%s: the channel was not switched", what);
	CHECK(count(EV_TXPWR) == 1 && last(EV_TXPWR) < (int)nev - 8, "%s: transmit power set after the re-arm", what);
	check_rearm_last(igi, what);
	CHECK(!ad.hal.bSwChnl && !ad.hal.bSwChnlAndSetBWInProgress, "%s: switch left pending", what);
}

static void test_bw_only_and_iqk(void)
{
	u32 igi[4];

	setup(40, 40);
	ad.hal.bSetChnlBW = 1;
	ad.hal.bNeedIQK = 1;
	snapshot_igi(igi);
	phy_SwChnlAndSetBwMode8814A(&ad);
	CHECK(count(EV_RF_W) == 0, "bandwidth only: the channel was written");
	CHECK(count(EV_BW) == 1 && count(EV_IQK) == 1, "bandwidth only: bandwidth or IQK missing");
	CHECK(last(EV_IQK) < (int)nev - 8, "the IQK runs after the re-arm");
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
}

int main(void)
{
	static const u8 sw[][2] = { { 6, 36 }, { 6, 104 }, { 36, 6 }, { 104, 6 }, { 1, 6 }, { 36, 40 }, { 40, 149 } };
	unsigned int i;

	test_rule();
	for (i = 0; i < ARRAY_SIZE(sw); i++)
		test_channel_switch(sw[i][0], sw[i][1]);
	test_bw_only_and_iqk();
	test_mp_mode();
	test_cannot_run();

	if (failures) {
		printf("rx-rearm-test: %d checks failed\n", failures);
		return 1;
	}
	printf("rx-rearm-test: %zu channel switches, 3 special cases, the gain rule over its whole field: ok\n", ARRAY_SIZE(sw));
	return 0;
}
