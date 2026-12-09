/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the band switch of the 8814A, the MLME's init and the TX power level
 * need from the driver, for the host test: the types and fields their
 * functions use, a register file for the MAC bytes and the baseband words
 * they write, and a log of the TX power writes by rate section. The
 * functions themselves are the module's, cut out of its sources
 * (extract.h).
 */
#ifndef BAND_RECORD_SHIM_H
#define BAND_RECORD_SHIM_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint32_t u32;
typedef int32_t s32;
typedef int BOOLEAN;

#define _TRUE 1
#define _FALSE 0
#define TRUE 1
#define FALSE 0
#define _SUCCESS 1
#define BIT(n) (1u << (n))
#define BIT0 BIT(0)
#define BIT7 BIT(7)
#define BIT18 BIT(18)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* checked against the module's headers by the Makefile */
#define REG_CCK_CHECK_8814A 0x0454
#define REG_SYS_CFG3_8814A 0x1000
#define rA_TxScale_Jaguar 0xc1c

/* any distinct values do for these */
#define rB_TxScale_Jaguar 0xe1c
#define rC_TxScale_Jaguar2 0x181c
#define rD_TxScale_Jaguar2 0x1a1c
#define rAGC_table_Jaguar2 0x958
#define rTxPath_Jaguar 0x80c
#define rCCK_RX_Jaguar 0xa04
#define rOFDMCCKEN_Jaguar 0x808
#define bOFDMEN_Jaguar 0x20000000
#define bCCKEN_Jaguar 0x10000000
#define HW_VAR_ENABLE_RX_BAR 1
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE 0

/* as the module has them (include/rtw_rf.h, include/ieee80211.h) */
typedef enum { BAND_ON_2_4G = 0, BAND_ON_5G = 1, BAND_ON_BOTH = 2, BAND_MAX = 3 } BAND_TYPE;
enum rf_path { RF_PATH_A, RF_PATH_B, RF_PATH_C, RF_PATH_D, RF_PATH_MAX };
enum channel_width { CHANNEL_WIDTH_20, CHANNEL_WIDTH_40, CHANNEL_WIDTH_80, CHANNEL_WIDTH_MAX = 7 };
enum {
	CCK = 0, OFDM = 1, HT_MCS0_MCS7 = 2, HT_MCS8_MCS15 = 3, HT_MCS16_MCS23 = 4, HT_MCS24_MCS31 = 5,
	VHT_1SSMCS0_1SSMCS9 = 6, VHT_2SSMCS0_2SSMCS9 = 7, VHT_3SSMCS0_3SSMCS9 = 8, VHT_4SSMCS0_4SSMCS9 = 9,
	RATE_SECTION_NUM,
};

struct rate_section_ent {
	u8 tx_num;
	u8 rate_num;
	u8 *rates;
};
extern struct rate_section_ent rates_by_sections[];

/* the part of the power tracking's state the band switch moves (halrf_powertracking_ce.h) */
struct dm_rf_calibration_struct {
	s8 bb_swing_diff_2g, bb_swing_diff_5g;
	u8 default_ofdm_index;
	bool default_bb_swing_index_flag;
};
struct dm_struct {
	struct dm_rf_calibration_struct rf_calibrate_info;
};

typedef struct {
	u8 current_channel;
	enum channel_width current_channel_bw;
	BAND_TYPE current_band_type;
	u8 NumTotalRFPath;
	struct dm_struct odmpriv;
} HAL_DATA_TYPE, *PHAL_DATA_TYPE;

struct mlme_ext_priv {
	u8 cur_channel;
	u8 cur_ch_offset;
	u8 cur_bwmode;
};

/* the channel lock: a count of holds, 0 when free */
struct dvobj_priv {
	int setch_mutex;
};

typedef struct adapter {
	HAL_DATA_TYPE hal;
	struct dvobj_priv dvobj;
	struct { u8 mp_mode; u8 channel; } registrypriv;
	struct mlme_ext_priv mlmeextpriv;
} _adapter, *PADAPTER;

#define GET_HAL_DATA(a) (&(a)->hal)
#define adapter_to_dvobj(a) (&(a)->dvobj)
#define _enter_critical_mutex_lock(m, i) do { (void)(i); (*(m))++; } while (0)
#define _exit_critical_mutex(m, i) do { (void)(i); (*(m))--; } while (0)
#define IS_HARDWARE_TYPE_JAGUAR(a) 0
#define IS_HARDWARE_TYPE_8814A(a) 1

#define RTW_INFO(...) do { } while (0)
#define rtw_warn_on(c) do { } while (0)

/* the MAC bytes and the baseband words the functions under test touch */
u8 rtw_read8(PADAPTER a, u32 addr);
void rtw_write8(PADAPTER a, u32 addr, u8 v);
void phy_set_bb_reg(PADAPTER a, u32 addr, u32 mask, u32 data);

/* stand-ins for what the band switch calls that does not touch the band */
static inline void rtw_btcoex_wifionly_switchband_notify(PADAPTER a) { (void)a; }
static inline void PHY_SetRFEReg8814A(PADAPTER a, BOOLEAN init, u8 band) { (void)a; (void)init; (void)band; }
static inline void phy_SetBwRegAdc_8814A(PADAPTER a, u8 band, enum channel_width bw) { (void)a; (void)band; (void)bw; }
static inline void phy_SetBwRegAgc_8814A(PADAPTER a, u8 band, enum channel_width bw) { (void)a; (void)band; (void)bw; }
static inline void odm_clear_txpowertracking_state(struct dm_struct *dm) { (void)dm; }
u32 PHY_GetTxBBSwing_8814A(PADAPTER a, BAND_TYPE band, enum rf_path path);

/* the TX power level's surroundings */
static inline u8 phy_check_under_survey_ch(PADAPTER a) { (void)a; return 0; }
void PHY_SetTxPowerIndexByRateArray(PADAPTER a, enum rf_path path, enum channel_width bw, u8 ch, u8 *rates, u8 n);

/* the MLME's init calls these */
static inline void rtw_hal_set_hwreg(PADAPTER a, u8 var, u8 *val) { (void)a; (void)var; (void)val; }
void set_channel_bwmode(PADAPTER a, unsigned char ch, unsigned char off, unsigned short bw);
void rtw_hal_set_chnl_bw(PADAPTER a, u8 ch, enum channel_width bw, u8 off40, u8 off80);

#endif
