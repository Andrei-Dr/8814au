/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the channel switch of the 8814A needs from the driver, for the host
 * test: the types and fields its functions use, and register access that
 * records every operation in order. The functions themselves are the
 * module's, cut out of hal/rtl8814a/rtl8814a_phycfg.c (extract.h).
 */
#ifndef RX_REARM_SHIM_H
#define RX_REARM_SHIM_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef int BOOLEAN;

#define _TRUE 1
#define _FALSE 0
#define TRUE 1
#define FALSE 0
#define BIT(n) (1u << (n))
#define BIT0 BIT(0)
#define BIT7 BIT(7)
#define BIT8 BIT(8)
#define BIT9 BIT(9)
#define BIT16 BIT(16)
#define BIT17 BIT(17)
#define BIT18 BIT(18)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* checked against the module's headers by the Makefile */
#define rA_IGI_Jaguar 0xc50
#define rB_IGI_Jaguar 0xe50
#define rC_IGI_Jaguar2 0x1850
#define rD_IGI_Jaguar2 0x1A50
#define RF_CHNLBW_Jaguar 0x18
#define REG_CCK_CHECK_8814A 0x0454

/* any distinct values do for these */
#define rFc_area_Jaguar 0x860
#define rAGC_table_Jaguar2 0x958
#define rCCK0_TxFilter1 0xa20
#define rCCK0_TxFilter2 0xa24
#define rCCK0_DebugPort 0xa28
#define bMaskDWord 0xffffffff
#define bMaskByte0 0xff
#define H2C_CHNL_SWITCH_OFFLOAD 0x1c
#define RF_PSEUDO_11N 5

typedef enum { BAND_ON_2_4G = 0, BAND_ON_5G = 1, BAND_ON_BOTH = 2, BAND_MAX = 3 } BAND_TYPE;
enum rf_path { RF_PATH_A, RF_PATH_B, RF_PATH_C, RF_PATH_D };
enum channel_width { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80, CHANNEL_WIDTH_MAX = 7 };

/* phydm_write_dig_reg() is cut out of hal/phydm/phydm_dig.c: what it needs */
#define ODM_CE 0x04
#define DM_ODM_SUPPORT_TYPE ODM_CE
#define RTL8721D_SUPPORT 0
#define DBG_DIG 0
#define PHYDM_DBG(...) do { } while (0)

struct phydm_dig_struct { u8 cur_ig_value; };
struct dm_struct {
	struct phydm_dig_struct dm_dig_table;
	void *adapter;
};

typedef struct {
	u8 current_channel;
	enum channel_width current_channel_bw;
	BAND_TYPE current_band_type;
	u8 nCur40MhzPrimeSC, nCur80MhzPrimeSC, CurrentCenterFrequencyIndex1;
	u8 rf_chip;
	u8 RegFWOffload;
	u8 NumTotalRFPath;
	u8 bSwChnl, bSetChnlBW, bNeedIQK, bSwChnlAndSetBWInProgress, bChnlBWInitialized;
	u8 ch_bw_switched;
	struct dm_struct odmpriv;
} HAL_DATA_TYPE, *PHAL_DATA_TYPE;

struct mlme_ext_priv { int unused; };

typedef struct adapter {
	HAL_DATA_TYPE hal;
	struct { u8 mp_mode; u8 channel; } registrypriv;
	struct mlme_ext_priv mlmeextpriv;
	u8 bNotifyChannelChange;
	bool cannot_run;
} *PADAPTER;

#define GET_HAL_DATA(a) (&(a)->hal)
#define GetDefaultAdapter(a) (a)
#define HAL_IsLegalChannel(a, ch) ((void)(a), (ch) != 0)
#define RTW_CANNOT_RUN(a) ((a)->cannot_run)
#define RTW_INFO(...) do { } while (0)

/*
 * The chip's init sets its first channel through the HAL's entry, whose
 * handler for this chip is PHY_SetSwChnlBWMode8814() (the Makefile checks
 * that in rtl8814a_hal_init.c).
 */
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE 0
#define rtw_hal_set_chnl_bw(a, ch, bw, o40, o80) PHY_SetSwChnlBWMode8814(a, ch, bw, o40, o80)

/* every operation on the device, in order */
enum ev_type {
	EV_RF_W, EV_BB_W, EV_BB_R, EV_BAND, EV_BW, EV_TXPWR, EV_IQK, EV_H2C,
	EV_LOCK, EV_UNLOCK, EV_DIG_W
};
struct ev { enum ev_type type; u32 a, b, c, d; };

static struct ev evlog[512];
static unsigned int nev;
static u32 bb_reg[0x2000 / 4];
static u8 bb_band_reg; /* REG_CCK_CHECK: bit 7 = the baseband is on 5 GHz */

static void ev_add(enum ev_type type, u32 a, u32 b, u32 c, u32 d)
{
	if (nev < ARRAY_SIZE(evlog))
		evlog[nev] = (struct ev){ type, a, b, c, d };
	nev++;
}

/*
 * The lock of the initial gain registers (rtw_hal_igi_lock()), as one
 * thread sees it: how deep it is held, every access to an initial gain
 * register without it, every unlock without a lock and lock inside a lock.
 * A second thread that wants the lock while it is held waits in igi_waiter
 * and runs when it is released.
 */
static unsigned int igi_depth, igi_lock_errors, igi_unlocked;
static void (*igi_waiter)(void);
static void (*bb_w_hook)(u32 reg); /* after every baseband write of the code under test */

static bool is_igi_reg(u32 reg)
{
	return reg == rA_IGI_Jaguar || reg == rB_IGI_Jaguar || reg == rC_IGI_Jaguar2 || reg == rD_IGI_Jaguar2;
}

static void igi_access(u32 reg)
{
	if (is_igi_reg(reg) && !igi_depth)
		igi_unlocked++;
}

static u32 mask_shift(u32 mask)
{
	u32 i = 0;

	while (i < 32 && !(mask & BIT(i)))
		i++;
	return i;
}

static u32 PHY_CalculateBitShift(u32 mask)
{
	return mask_shift(mask);
}

static u32 phy_query_bb_reg(PADAPTER a, u32 reg, u32 mask)
{
	(void)a;
	igi_access(reg);
	ev_add(EV_BB_R, reg, mask, 0, 0);
	return (bb_reg[reg / 4] & mask) >> mask_shift(mask);
}

static void phy_set_bb_reg(PADAPTER a, u32 reg, u32 mask, u32 val)
{
	(void)a;
	igi_access(reg);
	bb_reg[reg / 4] = (bb_reg[reg / 4] & ~mask) | ((val << mask_shift(mask)) & mask);
	ev_add(EV_BB_W, reg, mask, val, 0);
	if (bb_w_hook)
		bb_w_hook(reg);
}

static void rtw_hal_igi_lock(PADAPTER a)
{
	(void)a;
	if (igi_depth++)
		igi_lock_errors++;
	ev_add(EV_LOCK, 0, 0, 0, 0);
}

/* the event keeps the gain control's record as it is when the lock goes */
static void rtw_hal_igi_unlock(PADAPTER a)
{
	void (*waiter)(void) = igi_waiter;

	if (!igi_depth) {
		igi_lock_errors++;
		return;
	}
	igi_depth--;
	ev_add(EV_UNLOCK, a->hal.odmpriv.dm_dig_table.cur_ig_value, 0, 0, 0);
	if (!igi_depth && waiter) {
		igi_waiter = NULL;
		waiter();
	}
}

/* the gain control's registers: one initial gain on all four paths */
static void phydm_write_dig_reg_c50(void *dm_void, u8 igi)
{
	static const u32 reg[] = { rA_IGI_Jaguar, rB_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2 };
	unsigned int i;

	(void)dm_void;
	for (i = 0; i < ARRAY_SIZE(reg); i++) {
		igi_access(reg[i]);
		bb_reg[reg[i] / 4] = (bb_reg[reg[i] / 4] & ~0x7fu) | (igi & 0x7f);
	}
	ev_add(EV_DIG_W, igi, 0, 0, 0);
}

static void phy_set_rf_reg(PADAPTER a, enum rf_path path, u32 reg, u32 mask, u32 val)
{
	(void)a;
	ev_add(EV_RF_W, path, reg, mask, val);
}

static u8 rtw_read8(PADAPTER a, u32 reg)
{
	(void)a;
	return reg == REG_CCK_CHECK_8814A ? bb_band_reg : 0;
}

/*
 * the baseband's side of a band change: it is what moves REG_CCK_CHECK, and it
 * names the band as the module's does (the Makefile holds that line)
 */
static int PHY_SwitchWirelessBand8814A(PADAPTER a, u8 band)
{
	a->hal.current_band_type = (BAND_TYPE)band;
	bb_band_reg = band == BAND_ON_5G ? BIT7 : 0;
	ev_add(EV_BAND, band, 0, 0, 0);
	return 1;
}

static void FillH2CCmd_8814(PADAPTER a, u8 id, u32 len, u8 *buf)
{
	(void)a; (void)len;
	ev_add(EV_H2C, id, *buf, 0, 0);
}

static void phy_SetBwMode8814A(PADAPTER a)
{
	ev_add(EV_BW, a->hal.current_channel_bw, 0, 0, 0);
}

static void rtw_hal_set_tx_power_level(PADAPTER a, u8 ch)
{
	(void)a;
	ev_add(EV_TXPWR, ch, 0, 0, 0);
}

static void halrf_iqk_trigger(struct dm_struct *dm, int recovery)
{
	(void)dm; (void)recovery;
	ev_add(EV_IQK, 0, 0, 0, 0);
}

static void odm_clear_txpowertracking_state(struct dm_struct *dm) { (void)dm; }
static void phy_ADC_CLK_8814A(PADAPTER a) { (void)a; }
static void phy_SpurCalibration_8814A(PADAPTER a) { (void)a; }
static void phy_ModifyInitialGain_8814A(PADAPTER a) { (void)a; }

#endif /* RX_REARM_SHIM_H */
