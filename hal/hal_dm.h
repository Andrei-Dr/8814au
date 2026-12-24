/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#ifndef __HAL_DM_H__
#define __HAL_DM_H__

#include <rtw_phydm_tele.h>

#define adapter_to_phydm(adapter) (&(GET_HAL_DATA(adapter)->odmpriv))
#define dvobj_to_phydm(dvobj) adapter_to_phydm(dvobj_get_primary_adapter(dvobj))
#ifdef CONFIG_TDMADIG
void rtw_phydm_tdmadig(_adapter *adapter, u8 state);
#endif
void rtw_phydm_priv_init(_adapter *adapter);
void Init_ODM_ComInfo(_adapter *adapter);
void rtw_phydm_init(_adapter *adapter);

void rtw_hal_turbo_edca(_adapter *adapter);
u8 rtw_phydm_is_iqk_in_progress(_adapter *adapter);

void GetHalODMVar(
	PADAPTER				Adapter,
	HAL_ODM_VARIABLE		eVariable,
	void						*pValue1,
	void						*pValue2);
void SetHalODMVar(
	PADAPTER				Adapter,
	HAL_ODM_VARIABLE		eVariable,
	void						*pValue1,
	BOOLEAN					bSet);

void rtw_phydm_ra_registed(_adapter *adapter, struct sta_info *psta);
struct cmn_sta_info;
u64 rtw_phydm_user_ra_mask(struct cmn_sta_info *sta, u64 mask);
u8 rtw_phydm_user_ra_sgi(struct cmn_sta_info *sta, u8 sgi);
u8 rtw_phydm_set_user_ra_mask(_adapter *adapter, const struct rtw_ra_user_mask *m);


#ifdef CONFIG_DYNAMIC_SOML
void rtw_dyn_soml_byte_update(_adapter *adapter, u8 data_rate, u32 size);
void rtw_dyn_soml_para_set(_adapter *adapter, u8 train_num, u8 intvl,
			u8 period, u8 delay);
void rtw_dyn_soml_config(_adapter *adapter);
#endif
void rtw_phydm_set_rrsr(_adapter *adapter, u32 rrsr_value, bool write_rrsr);
extern uint rtw_adaptivity_en;	/* the module parameter: rtw_edcca_mode_sync() reads it every tick */
extern u8 rtw_edcca_user_kept;	/* the setting the module last took from it: loadparam() starts a later adapter with it */
void rtw_edcca_mode_sync(_adapter *adapter);
void rtw_phydm_hold_dev_init(struct dvobj_priv *dvobj);
void rtw_phydm_hold_attach(struct dvobj_priv *dvobj);
void rtw_phydm_hold_detach(struct dvobj_priv *dvobj);
int rtw_phydm_hold_write(const char *val, size_t len);
int rtw_phydm_hold_read(char *buf, size_t size);
void rtw_phydm_watchdog(_adapter *adapter, bool in_lps);

void rtw_hal_iqk_trigger_offch(_adapter *adapter, bool recovery);
void rtw_hal_igi_lock(_adapter *adapter);
void rtw_hal_igi_unlock(_adapter *adapter);
void rtw_hal_update_iqk_fw_offload_cap(_adapter *adapter);
void dump_sta_info(void *sel, struct sta_info *psta);
void dump_sta_traffic(void *sel, _adapter *adapter, struct sta_info *psta);

#ifdef CONFIG_DBG_RF_CAL
void rtw_hal_iqk_test(_adapter *adapter, bool recovery, bool clear, bool segment);
void rtw_hal_lck_test(_adapter *adapter);
#endif

s8 rtw_dm_get_min_rssi(_adapter *adapter);
s8 rtw_phydm_get_min_rssi(_adapter *adapter);
u8 rtw_phydm_get_cur_igi(_adapter *adapter);
u8 rtw_phydm_su_bfee_peers(_adapter *adapter);

/*
 * The gain control's view of the channel, as of its last watchdog period
 * (2 s): values it keeps anyway, read without touching the hardware.
 */
struct rtw_dig_stat {
	u8 igi;			/* initial gain index in force */
	u32 fa;			/* false alarms of the period */
	u32 cca;		/* carrier detections of the period */
	u8 bcn;			/* beacons of our AP in the period */
	u8 bcn_loss_th;		/* fewer beacons than this: the link is losing them */
	u32 bcn_loss_cnt;	/* periods the gain was dropped to its floor for that, since the probe */
};
void rtw_phydm_get_dig_stat(_adapter *adapter, struct rtw_dig_stat *st);

/*
 * The phydm tick's copy of what it computed (rtw_phydm_tele.h): the
 * per-PHY-type false-alarm, CCA and CRC32 counts of the last period, the
 * noise histogram and its configuration, the channel load, the carrier
 * frequency offset phydm averaged, and the tick's own count, time and
 * period. Raw values in phydm's units; a reader derives. A field phydm has
 * for another chip and not for this one is in no row at all.
 */
void rtw_phydm_get_tele(_adapter *adapter, struct rtw_phydm_tele_read *out);

/* os_intfs.c: share of the due beacons below which DIG drops to its floor gain */
extern int rtw_dig_bcn_loss_pct;


#ifdef CONFIG_LPS_LCLK_WD_TIMER
extern void phydm_rssi_monitor_check(void *p_dm_void);

void rtw_phydm_wd_lps_lclk_hdl(_adapter *adapter);
void rtw_phydm_watchdog_in_lps_lclk(_adapter *adapter);
#endif
#ifdef CONFIG_TDMADIG
enum rtw_tdmadig_state{
	TDMADIG_INIT,
	TDMADIG_NON_INIT,
};
#endif
enum phy_cnt {
	FA_OFDM,
	FA_CCK,
	FA_TOTAL,
	CCA_OFDM,
	CCA_CCK,
	CCA_ALL,
	CRC32_OK_VHT,
	CRC32_OK_HT,
	CRC32_OK_LEGACY,
	CRC32_OK_CCK,
	CRC32_ERROR_VHT,
	CRC32_ERROR_HT,
	CRC32_ERROR_LEGACY,
	CRC32_ERROR_CCK,
};
u32 rtw_phydm_get_phy_cnt(_adapter *adapter, enum phy_cnt cnt);
#if ((RTL8822B_SUPPORT == 1) || (RTL8821C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1) || (RTL8822C_SUPPORT == 1))
void rtw_phydm_iqk_trigger(_adapter *adapter);
#endif
void rtw_phydm_read_efuse(_adapter *adapter);
bool rtw_phydm_set_crystal_cap(_adapter *adapter, u8 crystal_cap);

#ifdef CONFIG_SUPPORT_DYNAMIC_TXPWR
void rtw_phydm_set_dyntxpwr(_adapter *adapter, u8 *desc, u8 mac_id);
#endif

#ifdef CONFIG_LPS_PG
void rtw_phydm_lps_pg_hdl(_adapter *adapter, struct sta_info *sta, bool in_lpspg);
#endif
#ifdef CONFIG_LPS_PWR_TRACKING
void rtw_phydm_pwr_tracking_directly(_adapter *adapter);
#endif

#ifdef CONFIG_CTRL_TXSS_BY_TP
void rtw_phydm_trx_cfg(_adapter *adapter, bool tx_1ss);
#endif

#endif /* __HAL_DM_H__ */
