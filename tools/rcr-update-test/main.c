// SPDX-License-Identifier: GPL-2.0
/*
 * The driver's changes of the receive configuration register (REG_RCR),
 * against a model of the register:
 *   - a read that fails returns 0, as usb_read32() does when its control
 *     transfer fails; a write can fail and then leaves the register;
 *   - the firmware sets and clears its power-save bits (RCR_UC_MD_EN,
 *     RCR_BC_MD_EN, RCR_TIM_PARSER_EN) on its own, which the driver reads
 *     for HW_VAR_FWLPS_RF_ON.
 * The functions under test are the module's (extract.h): what they must do
 * is keep the driver's copy hal->ReceiveConfig equal to the register's bits
 * that the driver owns, change only the bits they are asked to, carry the
 * firmware's bits through a write, and never turn a failed read into a write
 * of the whole register.
 *
 *   ./rcr_update_test [ITERS [SEED]]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shim.h"

#define FW_BITS (RCR_UC_MD_EN | RCR_BC_MD_EN | RCR_TIM_PARSER_EN)

/* the station filter of the chip's init and the monitor filter (rtl8814a_hal_init.c) */
#define STA_RCR (RCR_APM | RCR_AM | RCR_AB | RCR_CBSSID_DATA | RCR_CBSSID_BCN | RCR_APP_ICV | RCR_AMF \
		 | RCR_HTC_LOC_CTRL | RCR_APP_MIC | RCR_APP_PHYST_RXFF)
#define MON_RCR (RCR_AAP | RCR_APM | RCR_AM | RCR_AB | RCR_APWRMGT | RCR_ADF | RCR_ACF | RCR_AMF \
		 | RCR_APP_PHYST_RXFF | RCR_APPFCS)

static struct {
	u32 val;
	bool fail_read, fail_write;
	unsigned int reads, writes;
} reg;

u32 rtw_read32(_adapter *adapter, u32 addr)
{
	(void)adapter;
	if (addr != REG_RCR) {
		printf("FAIL read of 0x%x, not REG_RCR\n", addr);
		exit(1);
	}
	reg.reads++;
	return reg.fail_read ? 0 : reg.val;
}

int rtw_write32(_adapter *adapter, u32 addr, u32 val)
{
	(void)adapter;
	if (addr != REG_RCR) {
		printf("FAIL write of 0x%x, not REG_RCR\n", addr);
		exit(1);
	}
	reg.writes++;
	if (reg.fail_write)
		return _FAIL;
	reg.val = val;
	return _SUCCESS;
}

#include "extract.h"

u8 rtw_hal_set_hwreg(_adapter *adapter, u8 variable, u8 *val)
{
	if (variable != HW_VAR_RCR)
		exit(2);
	return hw_var_rcr_config(adapter, *(u32 *)val);
}

void rtw_hal_get_hwreg(_adapter *adapter, u8 variable, u8 *val)
{
	if (variable != HW_VAR_RCR)
		exit(2);
	hw_var_rcr_get(adapter, (u32 *)val);
}

static HAL_DATA_TYPE hal;
static _adapter adapter = { .HalData = &hal };
static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
		failures++; \
	} \
} while (0)

/* the chip's init: the register is written through HW_VAR_RCR, as usb_halinit.c does */
static void init(u32 rcr)
{
	memset(&reg, 0, sizeof(reg));
	memset(&hal, 0, sizeof(hal));
	reg.val = 0xE;	/* the MAC table's value, before the init's own write */
	rtw_hal_set_hwreg(&adapter, HW_VAR_RCR, (u8 *)&rcr);
	reg.reads = reg.writes = 0;
}

/* rtw_hal_rcr_set_chk_bssid(): read through HW_VAR_RCR, change, write back */
static void chk_bssid(u32 set, u32 clear)
{
	u32 rcr;

	rtw_hal_get_hwreg(&adapter, HW_VAR_RCR, (u8 *)&rcr);
	rcr = (rcr | set) & ~clear;
	rtw_hal_set_hwreg(&adapter, HW_VAR_RCR, (u8 *)&rcr);
}

static void case_init(void)
{
	init(STA_RCR);
	CHECK(reg.val == STA_RCR && hal.ReceiveConfig == STA_RCR, "init: register 0x%08x, copy 0x%08x", reg.val,
	      hal.ReceiveConfig);
}

/* R-2: the monitor update adds RCR_ACRC32 while the read of the register fails */
static void case_add_failed_read(void)
{
	init(MON_RCR);
	reg.fail_read = true;
	rtw_hal_rcr_add(&adapter, RCR_ACRC32);
	CHECK(reg.val == (MON_RCR | RCR_ACRC32), "add after a failed read wrote 0x%08x, want 0x%08x", reg.val,
	      MON_RCR | RCR_ACRC32);
	CHECK(hal.ReceiveConfig == (MON_RCR | RCR_ACRC32), "copy 0x%08x after the add", hal.ReceiveConfig);
}

/* R-2: the clear while the read fails: the register keeps the rest, the copy still says FCS appended */
static void case_clear_failed_read(void)
{
	init(MON_RCR | RCR_ACRC32);
	reg.fail_read = true;
	rtw_hal_rcr_clear(&adapter, RCR_ACRC32);
	CHECK(reg.val == MON_RCR, "clear after a failed read: register 0x%08x, want 0x%08x", reg.val, MON_RCR);
	CHECK(hal.ReceiveConfig == MON_RCR, "copy 0x%08x after the clear", hal.ReceiveConfig);
	CHECK(rtw_hal_rcr_check(&adapter, RCR_APPFCS), "the copy lost RCR_APPFCS: frames carry an FCS");
}

/* a change that is already in place costs no control transfer */
static void case_noop(void)
{
	init(MON_RCR | RCR_ACRC32);
	rtw_hal_rcr_add(&adapter, RCR_ACRC32);
	CHECK(reg.reads == 0 && reg.writes == 0, "an add of a bit already set: %u reads, %u writes", reg.reads, reg.writes);
	init(MON_RCR);
	rtw_hal_rcr_clear(&adapter, RCR_ACRC32);
	CHECK(reg.reads == 0 && reg.writes == 0, "a clear of a bit already clear: %u reads, %u writes", reg.reads,
	      reg.writes);
	init(MON_RCR | RCR_AM);
	rtw_hal_rcr_add(&adapter, RCR_AM | RCR_ACRC32);
	CHECK(reg.val == (MON_RCR | RCR_ACRC32) && reg.writes == 1, "an add of two bits, one of them set: 0x%08x, %u writes",
	      reg.val, reg.writes);
	init(MON_RCR | RCR_AM);
	rtw_hal_rcr_clear(&adapter, RCR_AM | RCR_ACRC32);
	CHECK(reg.val == (MON_RCR & ~RCR_AM) && reg.writes == 1, "a clear of two bits, one of them set: 0x%08x, %u writes",
	      reg.val, reg.writes);
}

/* a change writes once */
static void case_change(void)
{
	init(MON_RCR);
	rtw_hal_rcr_add(&adapter, RCR_ACRC32);
	CHECK(reg.writes == 1 && reg.reads <= 1, "an add that changes the register: %u reads, %u writes", reg.reads,
	      reg.writes);
	CHECK(reg.val == (MON_RCR | RCR_ACRC32), "add: 0x%08x", reg.val);
	reg.reads = reg.writes = 0;
	rtw_hal_rcr_clear(&adapter, RCR_ACRC32);
	CHECK(reg.writes == 1 && reg.reads <= 1, "a clear that changes the register: %u reads, %u writes", reg.reads,
	      reg.writes);
	CHECK(reg.val == MON_RCR, "clear: 0x%08x", reg.val);
}

/* a write that fails leaves the copy, and the next request writes again */
static void case_failed_write(void)
{
	init(MON_RCR);
	reg.fail_write = true;
	rtw_hal_rcr_add(&adapter, RCR_ACRC32);
	CHECK(hal.ReceiveConfig == MON_RCR && reg.val == MON_RCR, "a failed write: copy 0x%08x, register 0x%08x",
	      hal.ReceiveConfig, reg.val);
	reg.fail_write = false;
	rtw_hal_rcr_add(&adapter, RCR_ACRC32);
	CHECK(reg.val == (MON_RCR | RCR_ACRC32) && hal.ReceiveConfig == reg.val, "the add after a failed write: 0x%08x",
	      reg.val);
}

/* a read through HW_VAR_RCR (rtw_hal_rcr_set_chk_bssid(), the monitor filter's backup) that fails */
static void case_get_failed_read(void)
{
	u32 rcr = 0;

	init(STA_RCR);
	reg.fail_read = true;
	rtw_hal_get_hwreg(&adapter, HW_VAR_RCR, (u8 *)&rcr);
	CHECK((rcr & ~FW_BITS) == STA_RCR, "a failed read through HW_VAR_RCR gave 0x%08x, want the filter 0x%08x", rcr,
	      STA_RCR);
	CHECK(hal.ReceiveConfig == STA_RCR, "a failed read changed the copy to 0x%08x", hal.ReceiveConfig);
	chk_bssid(0, RCR_CBSSID_BCN);
	CHECK(reg.val == (STA_RCR & ~RCR_CBSSID_BCN), "chk_bssid after a failed read wrote 0x%08x", reg.val);
}

/* the firmware's power-save bits: read through HW_VAR_RCR, carried by a write, never part of the copy */
static void case_firmware_bits(void)
{
	u32 rcr = 0;

	init(STA_RCR);
	reg.val |= FW_BITS;	/* the firmware enters power save */
	rtw_hal_get_hwreg(&adapter, HW_VAR_RCR, (u8 *)&rcr);
	CHECK((rcr & FW_BITS) == FW_BITS, "HW_VAR_RCR hides the firmware's bits (HW_VAR_FWLPS_RF_ON reads them): 0x%08x",
	      rcr);
	CHECK(hal.ReceiveConfig == STA_RCR, "a read took the firmware's bits into the copy: 0x%08x", hal.ReceiveConfig);

	/* the periodic TSF check runs in power save */
	chk_bssid(0, RCR_CBSSID_BCN);
	CHECK(reg.val == ((STA_RCR & ~RCR_CBSSID_BCN) | FW_BITS), "chk_bssid in power save wrote 0x%08x", reg.val);
	CHECK(hal.ReceiveConfig == (STA_RCR & ~RCR_CBSSID_BCN), "the write took the firmware's bits into the copy: 0x%08x",
	      hal.ReceiveConfig);

	/* a change while the firmware is in power save keeps its bits */
	rtw_hal_rcr_clear(&adapter, RCR_AM);
	CHECK((reg.val & FW_BITS) == FW_BITS, "a clear in power save dropped the firmware's bits: 0x%08x", reg.val);

	/* the firmware leaves power save: a later change must not write its bits back */
	reg.val &= ~FW_BITS;
	rtw_hal_rcr_add(&adapter, RCR_AM);
	CHECK(reg.val == (STA_RCR & ~RCR_CBSSID_BCN), "after power save an add wrote 0x%08x", reg.val);
	chk_bssid(RCR_CBSSID_BCN, 0);
	CHECK(reg.val == STA_RCR, "after power save chk_bssid wrote 0x%08x", reg.val);
}

/* the init's value goes in whole, the MAC table's value before it is not kept */
static void case_init_overwrites(void)
{
	init(MON_RCR);
	CHECK(reg.val == MON_RCR && hal.ReceiveConfig == MON_RCR, "init: 0x%08x / 0x%08x", reg.val, hal.ReceiveConfig);
}

static u32 rnd(void)
{
	return (u32)rand();
}

/*
 * Random operations of every kind against a model of the driver's bits;
 * reads fail at random while the firmware is not in power save (a failed
 * read in power save loses the firmware's bits from the next write, which
 * the model does not follow; case_firmware_bits covers power save).
 */
static void random_ops(long iters)
{
	static const u32 pool[] = { RCR_ACRC32, RCR_AM, RCR_AB, RCR_ENMBID, RCR_CBSSID_BCN, RCR_CBSSID_DATA, RCR_APPFCS };
	u32 drv = MON_RCR;
	bool ps = false;
	long i;

	init(drv);
	for (i = 0; i < iters && failures == 0; i++) {
		u32 bits = pool[rnd() % 7] | (rnd() % 4 == 0 ? pool[rnd() % 7] : 0);
		unsigned int r0 = reg.reads, w0 = reg.writes;
		bool noop;

		reg.fail_read = !ps && rnd() % 3 == 0;
		switch (rnd() % 5) {
		case 0:
			noop = (drv | bits) == drv;
			rtw_hal_rcr_add(&adapter, bits);
			drv |= bits;
			CHECK(!noop || (reg.reads == r0 && reg.writes == w0), "op %ld: an add that changes nothing transferred", i);
			break;
		case 1:
			noop = (drv & ~bits) == drv;
			rtw_hal_rcr_clear(&adapter, bits);
			drv &= ~bits;
			CHECK(!noop || (reg.reads == r0 && reg.writes == w0), "op %ld: a clear that changes nothing transferred",
			      i);
			break;
		case 2:
			chk_bssid(bits & (RCR_CBSSID_BCN | RCR_CBSSID_DATA), ~bits & (RCR_CBSSID_BCN | RCR_CBSSID_DATA));
			drv = (drv | (bits & (RCR_CBSSID_BCN | RCR_CBSSID_DATA))) & ~(~bits & (RCR_CBSSID_BCN | RCR_CBSSID_DATA));
			break;
		case 3:
			ps = true;
			reg.val |= FW_BITS;
			break;
		default:
			ps = false;
			reg.val &= ~FW_BITS;
			break;
		}
		CHECK((reg.val & ~FW_BITS) == drv, "op %ld: register 0x%08x, the driver's bits should be 0x%08x", i, reg.val,
		      drv);
		CHECK((reg.val & FW_BITS) == (ps ? FW_BITS : 0), "op %ld: the firmware's bits 0x%08x, power save %d", i,
		      reg.val & FW_BITS, ps);
		CHECK(hal.ReceiveConfig == drv, "op %ld: copy 0x%08x, want 0x%08x", i, hal.ReceiveConfig, drv);
	}
}

int main(int argc, char **argv)
{
	long iters = argc > 1 ? atol(argv[1]) : 20000;
	unsigned int seed = argc > 2 ? (unsigned int)atoi(argv[2]) : 0;

	srand(seed);
	case_init();
	case_init_overwrites();
	case_add_failed_read();
	case_clear_failed_read();
	case_noop();
	case_change();
	case_failed_write();
	case_get_failed_read();
	case_firmware_bits();
	random_ops(iters);

	if (failures) {
		printf("rcr-update-test: %d failures\n", failures);
		return 1;
	}
	printf("rcr-update-test: all cases and %ld random operations pass (seed %u)\n", iters, seed);
	return 0;
}
