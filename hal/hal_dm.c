/******************************************************************************
 *
 * Copyright(c) 2014 - 2017 Realtek Corporation.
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

#include <drv_types.h>
#include <hal_data.h>
#include <rtw_dig_bcn.h>
#include <rtw_edcca_mode.h>
#include <rtw_phydm_tele.h>

/* A mapping from HalData to ODM. */
enum odm_board_type boardType(u8 InterfaceSel)
{
	enum odm_board_type        board	= ODM_BOARD_DEFAULT;

#ifdef CONFIG_PCI_HCI
	INTERFACE_SELECT_PCIE   pcie	= (INTERFACE_SELECT_PCIE)InterfaceSel;
	switch (pcie) {
	case INTF_SEL0_SOLO_MINICARD:
		board |= ODM_BOARD_MINICARD;
		break;
	case INTF_SEL1_BT_COMBO_MINICARD:
		board |= ODM_BOARD_BT;
		board |= ODM_BOARD_MINICARD;
		break;
	default:
		board = ODM_BOARD_DEFAULT;
		break;
	}

#elif defined(CONFIG_USB_HCI)
	INTERFACE_SELECT_USB    usb	= (INTERFACE_SELECT_USB)InterfaceSel;
	switch (usb) {
	case INTF_SEL1_USB_High_Power:
		board |= ODM_BOARD_EXT_LNA;
		board |= ODM_BOARD_EXT_PA;
		break;
	case INTF_SEL2_MINICARD:
		board |= ODM_BOARD_MINICARD;
		break;
	case INTF_SEL4_USB_Combo:
		board |= ODM_BOARD_BT;
		break;
	case INTF_SEL5_USB_Combo_MF:
		board |= ODM_BOARD_BT;
		break;
	case INTF_SEL0_USB:
	case INTF_SEL3_USB_Solo:
	default:
		board = ODM_BOARD_DEFAULT;
		break;
	}

#endif
	/* RTW_INFO("===> boardType(): (pHalData->InterfaceSel, pDM_Odm->BoardType) = (%d, %d)\n", InterfaceSel, board); */

	return board;
}

/*
 * An IQK that is not part of a channel switch: the thermal one of the
 * watchdog, the offload switch below, the phydm rf command, the proc test
 * and MP.
 *
 * It takes the receiver and the transmitter off the channel for 150 ms and
 * more. An AP that is not told keeps transmitting to us, exhausts its
 * retries and drops or holds our frames; some then treat us as asleep until
 * we transmit. So when linked as a station, go away the way a scan does and
 * come back when the calibration is done. Not when halrf_iqk_trigger() is
 * going to return without calibrating.
 *
 * The IQK at a channel switch runs inside set_channel_bwmode(), under
 * setch_mutex, and calls halrf_iqk_trigger() itself. This one runs in
 * another thread, and a channel switch must not retune the radio in the
 * middle of it. Not interruptible: the calibration must not run without the
 * lock. Sleeps; never call it with setch_mutex held.
 *
 * A device that has gone does not hold the waiters of the lock long. The
 * poll loops of the 8814A calibration are counted: the LOK is 4 paths of at
 * most 11 ms, the IQK 2 kinds x 4 paths x at most 4 tries of at most 30 ms,
 * 1.0 s together whatever the registers read. Register I/O gives up after
 * five control transfers in a row failed (at once at an unplug, after 0.5 s
 * each on a device that stopped answering): that sets the surprise-removed
 * flag, and every access after it returns at once and reads 0, which ends
 * each poll at its first read (about 0.1 s for the whole calibration).
 */
void rtw_hal_iqk_trigger_offch(_adapter *adapter, bool recovery)
{
	struct dm_struct *dm = adapter_to_phydm(adapter);
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	bool away = false;

	/*
	 * The lock spans the whole absence, not only the calibration: two of
	 * these may run at once (the watchdog's in the command thread, a proc
	 * or MP one in a user thread), and the second to leave would find the
	 * device away already and take the absence over, so the first would
	 * not come back and the second never left (rtw_offch_leave()). A scan
	 * that starts meanwhile takes the absence over
	 * (sitesurvey_set_offch_state()). Lock order setch_mutex ->
	 * offch_mutex: nothing that holds offch_mutex takes setch_mutex. With
	 * MCC that is not so (rtw_ps_annc() can switch the channel), so an MCC
	 * build calibrates without leaving.
	 */
	_enter_critical_mutex_lock(&dvobj->setch_mutex, NULL);

#ifndef CONFIG_MCC_MODE
	if ((dm->rf_table.rf_supportability & HAL_RF_IQK) && !dm->IQK_info.rfk_forbidden
	    && rtw_mi_check_status(adapter, MI_STA_LINKED))
		away = rtw_rfk_leave_opch(adapter);
#endif

	halrf_iqk_trigger(dm, recovery);

	if (away) {
		adapter_to_rfctl(adapter)->rfk_away_cnt++;
		rtw_rfk_back_opch(adapter);
	}

	_exit_critical_mutex(&dvobj->setch_mutex, NULL);
}

/*
 * The initial gain registers of the four paths, and the gain control's
 * record of what it wrote there (dm_dig_table.cur_ig_value).
 *
 * The gain control writes the registers when its target differs from that
 * record (phydm_write_dig_reg()). The receiver re-arm that ends a retune
 * (phy_rx_rearm_8814a()) reads each register, writes another value and the
 * one it read back. The gain control runs in the command thread, from the
 * watchdog and from a scan. A retune runs there too, and in the thread of an
 * open, a resume or the nl80211 request that sends an SAE confirm.
 * Interleaved, the re-arm writes back a value the gain control has just
 * replaced, and the gain control, whose record says the new one, does not
 * write again before its target moves. Both hold this lock from their first
 * access to their last.
 *
 * A leaf: taken with setch_mutex held (a retune) and without (the
 * watchdog), and nothing is taken under it but the lock of the register
 * I/O. Not interruptible: neither section may be skipped.
 */
void rtw_hal_igi_lock(_adapter *adapter)
{
	_enter_critical_mutex_lock(&adapter_to_dvobj(adapter)->igi_mutex, NULL);
}

void rtw_hal_igi_unlock(_adapter *adapter)
{
	_exit_critical_mutex(&adapter_to_dvobj(adapter)->igi_mutex, NULL);
}

void rtw_hal_update_iqk_fw_offload_cap(_adapter *adapter)
{
	PHAL_DATA_TYPE hal = GET_HAL_DATA(adapter);
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);

	if (hal->RegIQKFWOffload) {
		rtw_sctx_init(&hal->iqk_sctx, 0);
		phydm_fwoffload_ability_init(p_dm_odm, PHYDM_RF_IQK_OFFLOAD);
	} else
		phydm_fwoffload_ability_clear(p_dm_odm, PHYDM_RF_IQK_OFFLOAD);

	RTW_INFO("IQK FW offload:%s\n", hal->RegIQKFWOffload ? "enable" : "disable");

	if (rtw_mi_check_status(adapter, MI_LINKED)) {
		#ifdef CONFIG_LPS
		LPS_Leave(adapter, "SWITCH_IQK_OFFLOAD");
		#endif
		rtw_hal_iqk_trigger_offch(adapter, false);
	}
}

#if ((RTL8822B_SUPPORT == 1) || (RTL8821C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1) || (RTL8822C_SUPPORT == 1))
void rtw_phydm_iqk_trigger(_adapter *adapter)
{
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);
	u8 clear = _TRUE;
	u8 segment = _FALSE;
	u8 rfk_forbidden = _FALSE;

	halrf_cmn_info_set(p_dm_odm, HALRF_CMNINFO_RFK_FORBIDDEN, rfk_forbidden);
#if (RTL8822C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1)
	/* halrf_cmn_info_set(p_dm_odm, HALRF_CMNINFO_IQK_SEGMENT, segment); to do */
	halrf_rf_k_connect_trigger(p_dm_odm, _TRUE, SEGMENT_FREE);
#else
	/*segment = _rtw_phydm_iqk_segment_chk(adapter);*/
	halrf_cmn_info_set(p_dm_odm, HALRF_CMNINFO_IQK_SEGMENT, segment);
	halrf_segment_iqk_trigger(p_dm_odm, clear, segment);
#endif
}
#endif

void rtw_phydm_iqk_trigger_dbg(_adapter *adapter, bool recovery, bool clear, bool segment)
{
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);

#if ((RTL8822B_SUPPORT == 1) || (RTL8821C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1) || (RTL8822C_SUPPORT == 1))
		halrf_segment_iqk_trigger(p_dm_odm, clear, segment);
#else
		rtw_hal_iqk_trigger_offch(adapter, recovery);
#endif
}
void rtw_phydm_lck_trigger(_adapter *adapter)
{
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);

	halrf_lck_trigger(p_dm_odm);
}
#ifdef CONFIG_DBG_RF_CAL
void rtw_hal_iqk_test(_adapter *adapter, bool recovery, bool clear, bool segment)
{
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);

	rtw_ps_deny(adapter, PS_DENY_IOCTL);
	LeaveAllPowerSaveModeDirect(adapter);

	rtw_phydm_ability_backup(adapter);
	rtw_phydm_func_disable_all(adapter);

	halrf_cmn_info_set(p_dm_odm, HALRF_CMNINFO_ABILITY, HAL_RF_IQK);

	rtw_phydm_iqk_trigger_dbg(adapter, recovery, clear, segment);
	rtw_phydm_ability_restore(adapter);

	rtw_ps_deny_cancel(adapter, PS_DENY_IOCTL);
}

void rtw_hal_lck_test(_adapter *adapter)
{
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);

	rtw_ps_deny(adapter, PS_DENY_IOCTL);
	LeaveAllPowerSaveModeDirect(adapter);

	rtw_phydm_ability_backup(adapter);
	rtw_phydm_func_disable_all(adapter);

	halrf_cmn_info_set(p_dm_odm, HALRF_CMNINFO_ABILITY, HAL_RF_LCK);

	rtw_phydm_lck_trigger(adapter);

	rtw_phydm_ability_restore(adapter);
	rtw_ps_deny_cancel(adapter, PS_DENY_IOCTL);
}
#endif

#ifdef CONFIG_FW_OFFLOAD_PARAM_INIT
void rtw_hal_update_param_init_fw_offload_cap(_adapter *adapter)
{
	struct dm_struct *p_dm_odm = adapter_to_phydm(adapter);

	if (adapter->registrypriv.fw_param_init)
		phydm_fwoffload_ability_init(p_dm_odm, PHYDM_PHY_PARAM_OFFLOAD);
	else
		phydm_fwoffload_ability_clear(p_dm_odm, PHYDM_PHY_PARAM_OFFLOAD);

	RTW_INFO("Init-Parameter FW offload:%s\n", adapter->registrypriv.fw_param_init ? "enable" : "disable");
}
#endif

void record_ra_info(void *p_dm_void, u8 macid, struct cmn_sta_info *p_sta, u64 ra_mask)
{
	struct dm_struct *p_dm = (struct dm_struct *)p_dm_void;
	_adapter *adapter = p_dm->adapter;
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct macid_ctl_t *macid_ctl = dvobj_to_macidctl(dvobj);

	if (p_sta) {
		rtw_macid_ctl_set_bw(macid_ctl, macid, p_sta->ra_info.ra_bw_mode);
		rtw_macid_ctl_set_vht_en(macid_ctl, macid, p_sta->ra_info.is_vht_enable);
		rtw_macid_ctl_set_rate_bmp0(macid_ctl, macid, ra_mask);
		rtw_macid_ctl_set_rate_bmp1(macid_ctl, macid, ra_mask >> 32);

		rtw_update_tx_rate_bmp(adapter_to_dvobj(adapter));
	}
}

#ifdef CONFIG_SUPPORT_DYNAMIC_TXPWR
void rtw_phydm_fill_desc_dpt(void *dm, u8 *desc, u8 dpt_lv)
{
	struct dm_struct *p_dm = (struct dm_struct *)dm;
	_adapter *adapter = p_dm->adapter;

	switch (rtw_get_chip_type(adapter)) {
/*
	#ifdef CONFIG_RTL8188F
	case RTL8188F:
		break;
	#endif

	#ifdef CONFIG_RTL8723B
	case RTL8723B :
		break;
	#endif

	#ifdef CONFIG_RTL8703B
	case RTL8703B :
		break;
	#endif

	#ifdef CONFIG_RTL8812A
	case RTL8812 :
		break;
	#endif

	#ifdef CONFIG_RTL8821A
	case RTL8821:
		break;
	#endif

	#ifdef CONFIG_RTL8814A
	case RTL8814A :
		break;
	#endif

	#ifdef CONFIG_RTL8192F
	case RTL8192F :
		break;
	#endif
*/
/*
	#ifdef CONFIG_RTL8192E
	case RTL8192E :
		SET_TX_DESC_TX_POWER_0_PSET_92E(desc, dpt_lv);
		break;
	#endif
*/
	#ifdef CONFIG_RTL8822B
	case RTL8822B :
		SET_TX_DESC_TXPWR_OFSET_8822B(desc, dpt_lv);
	break;
	#endif

	#ifdef CONFIG_RTL8821C
	case RTL8821C :
		SET_TX_DESC_TXPWR_OFSET_8821C(desc, dpt_lv);
	break;
	#endif

	default :
		RTW_ERR("%s IC not support dynamic tx power\n", __func__);
		break;
	}
}
void rtw_phydm_set_dyntxpwr(_adapter *adapter, u8 *desc, u8 mac_id)
{
	struct dm_struct *dm = adapter_to_phydm(adapter);

	odm_set_dyntxpwr(dm, desc, mac_id);
}
#endif

#ifdef CONFIG_TDMADIG
void rtw_phydm_tdmadig(_adapter *adapter, u8 state)
{
	struct registry_priv	*pregistrypriv = &adapter->registrypriv;
	struct mlme_priv		*pmlmepriv = &(adapter->mlmepriv);
	struct dm_struct *dm = adapter_to_phydm(adapter);
	u8 tdma_dig_en;

	switch (state) {
	case TDMADIG_INIT:
		phydm_tdma_dig_para_upd(dm, ENABLE_TDMA, pregistrypriv->tdmadig_en);
		phydm_tdma_dig_para_upd(dm, MODE_DECISION, pregistrypriv->tdmadig_mode);
		break;
	case TDMADIG_NON_INIT:
		if(pregistrypriv->tdmadig_dynamic) {
			if(pmlmepriv->LinkDetectInfo.bBusyTraffic == _TRUE)
				tdma_dig_en = 0;
			else
				tdma_dig_en = pregistrypriv->tdmadig_en;
			phydm_tdma_dig_para_upd(dm, ENABLE_TDMA, tdma_dig_en);
		}
		break;
	default:
		break;

	}
}
#endif/*CONFIG_TDMADIG*/
void rtw_phydm_ops_func_init(struct dm_struct *p_phydm)
{
	struct ra_table *p_ra_t = &p_phydm->dm_ra_table;

	p_ra_t->record_ra_info = record_ra_info;
	#ifdef CONFIG_SUPPORT_DYNAMIC_TXPWR
	p_phydm->fill_desc_dyntxpwr = rtw_phydm_fill_desc_dpt;
	#endif
}
void rtw_phydm_priv_init(_adapter *adapter)
{
	PHAL_DATA_TYPE hal = GET_HAL_DATA(adapter);
	struct dm_struct *phydm = &(hal->odmpriv);

	phydm->adapter = adapter;
	odm_cmn_info_init(phydm, ODM_CMNINFO_PLATFORM, ODM_CE);
}

/*
 * Put the EDCCA forgetting-factor bits of R_0x8a0 back to the value the
 * 8814A BB table brings the radio up with: what phydm's init cleared on the
 * way into ETSI adaptivity, and the only place outside phydm that writes
 * this register. Like phydm_set_forgetting_factor() on the way in, it
 * checks the mode in force, not only the edge its caller saw: a write
 * never leaves the bits of a mode that is not the one in force.
 */
static void rtw_edcca_forgetting_factor_restore(struct dm_struct *phydm)
{
	if (*phydm->edcca_mode == PHYDM_EDCCA_ADAPT_MODE)
		return;
	odm_set_bb_reg(phydm, R_0x8a0, BIT(1) | BIT(0), RTW_EDCCA_8A0_FORGET_POWER_ON);
}

/*
 * One log line for a value of rtw_adaptivity_en that the sync ignores: when
 * it first sees the value, not on every tick that still finds it there, and
 * again only for another such value or after a valid one came in between.
 * The parameter is the module's, so this is too; two adapters that race here
 * print the line twice at worst. Two adapters are two command threads, so
 * the word is read and written once each, marked so.
 */
static void rtw_edcca_user_note(unsigned int live)
{
	static unsigned int noted;	/* the ignored value last reported; 0 (a valid one): none */

	if (rtw_edcca_user_valid(live)) {
		WRITE_ONCE(noted, 0);
		return;
	}
	if (READ_ONCE(noted) == live)
		return;
	WRITE_ONCE(noted, live);
	RTW_WARN("rtw_adaptivity_en=%u is not 0, 1 or 2: ignored, the EDCCA mode stays as it was set\n", live);
}

/*
 * The EDCCA mode phydm is to use for this adapter: what the rtw_adaptivity_en
 * setting means under the channel plan in force (rtw_edcca_mode_eff()). The
 * setting is the module parameter, which a write changes while the module
 * runs: it is read here, once, and a value in 0..2 becomes this adapter's
 * setting (registrypriv.adaptivity_en, which the config message and every
 * other reader use), a value outside is ignored and the setting stays
 * (rtw_edcca_user_take()). The mode in force is what phydm reads through
 * the hook and what the config message reports next to the setting.
 * Recomputed before every use, so a plan change and a write of the setting
 * take hold within one tick. No lock: the parameter is one word, read once,
 * and the registry copy is written only here, on the paths that already
 * write the mode in force. A change across ETSI adaptivity takes the radio
 * with it: entering it applies what booting in it applies, leaving it undoes
 * that, so the same mode gives the same radio whatever order it came in.
 * The value is stored before the writes so that phydm acts on the mode that
 * is now in force; until Init_ODM_ComInfo hooks phydm to it there is no
 * phydm to follow the change, and the first sync at init only leaves the
 * value ready - phydm_adaptivity_init() applies the boot state, ahead of
 * any tick, and after the hook a repeated write of these bits is idempotent.
 */
void rtw_edcca_mode_sync(_adapter *adapter)
{
	struct registry_priv *regsty = &adapter->registrypriv;
	struct dm_struct *phydm = adapter_to_phydm(adapter);
	u8 prev_eff = regsty->adaptivity_eff;
	unsigned int live = READ_ONCE(rtw_adaptivity_en);
	u8 new_eff;

	/* the rule's own name for the regulation (a host test compiles it) is the plan table's value */
	BUILD_BUG_ON(RTW_EDCCA_REGD_ETSI != TXPWR_LMT_ETSI);

	rtw_edcca_user_note(live);
	if (rtw_edcca_user_valid(live))
		WRITE_ONCE(rtw_edcca_user_kept, (u8)live);
	regsty->adaptivity_en = rtw_edcca_user_take(regsty->adaptivity_en, live);

	new_eff = rtw_edcca_mode_eff(regsty->adaptivity_en,
		rtw_chplan_get_default_regd(adapter_to_rfctl(adapter)->ChannelPlan));

	regsty->adaptivity_eff = new_eff;

	if (phydm->edcca_mode != &regsty->adaptivity_eff)
		return;

	/*
	 * No register of a radio that is down: the watchdogs call this ahead
	 * of their own check. Nothing is owed for the change then: the next
	 * hardware init loads the BB table and phydm's init applies the mode
	 * stored above.
	 */
	if (!rtw_is_hw_init_completed(adapter))
		return;

	if (rtw_edcca_mode_transition(prev_eff, new_eff) == RTW_EDCCA_ADAPT_ENTER)
		phydm_set_forgetting_factor(phydm);
	if (rtw_edcca_mode_transition(prev_eff, new_eff) == RTW_EDCCA_ADAPT_LEAVE)
		rtw_edcca_forgetting_factor_restore(phydm);

	/*
	 * A crossing that reached the radio leaves a line in the log: the
	 * config message says the mode only when it is printed, and leaving
	 * ETSI adaptivity under an ETSI plan is a choice a log should show.
	 */
	if (rtw_edcca_mode_transition(prev_eff, new_eff) != RTW_EDCCA_ADAPT_NONE)
		RTW_WARN(FUNC_ADPT_FMT ": EDCCA mode %s ETSI adaptivity (setting %u, plan regulation %u)\n",
			 FUNC_ADPT_ARG(adapter), new_eff == RTW_EDCCA_MODE_ETSI ? "now" : "no longer",
			 regsty->adaptivity_en, rtw_chplan_get_default_regd(adapter_to_rfctl(adapter)->ChannelPlan));
}

/*
 * The module parameter rtw_phydm_hold: a subsystem of phydm held at a value
 * the user wrote (include/rtw_phydm_hold.h has the grammar; phydm_hold() in
 * hal/phydm/phydm.c the registers).
 *
 * The holds asked for are the module's, not a device's: a write is kept here
 * whether or not a device is there (a modprobe option is a write before any
 * is), and every device takes them
 * - at the write: the command thread of each device brings its phydm to the
 *   holds and the writer waits for it. That thread runs the 2 s watchdog
 *   too, so no tick is under way while a register is written, and none
 *   writes after it;
 * - at every tick, ahead of phydm: a write that found the thread busy for
 *   longer than the wait, or the hardware down, is taken here;
 * - at every HAL init, whose own values the held ones replace.
 * A read asks the command thread of the first device for the registers and
 * prints what they hold; a register nobody could read prints `?`, never the
 * value that was asked for.
 */
static DEFINE_MUTEX(rtw_phydm_hold_mutex);	/* one write or read at a time; the list of devices */
static LIST_HEAD(rtw_phydm_hold_devs);
static DEFINE_SPINLOCK(rtw_phydm_hold_lock);	/* the holds asked for, and what a device read back */
static struct rtw_phydm_hold_set rtw_phydm_hold_req;
static u32 rtw_phydm_hold_seq[RTW_PHYDM_HOLD_NUM];	/* counts the writes that named each subsystem */

#define RTW_PHYDM_HOLD_WAIT_MS	1000	/* a write or read waits this long for the command thread */

/*
 * Bring this device's phydm to the holds asked for: a hold named by a write
 * this device has not taken yet is written (again, when its value is the
 * same: the write asked for it), and one that is no longer asked for is
 * handed back. Nothing while the hardware is down: its init comes here.
 */
static void rtw_phydm_hold_sync(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct dm_struct *dm = adapter_to_phydm(adapter);
	struct rtw_phydm_hold_set req;
	u32 seq[RTW_PHYDM_HOLD_NUM];
	int id;

	spin_lock(&rtw_phydm_hold_lock);
	req = rtw_phydm_hold_req;
	_rtw_memcpy(seq, rtw_phydm_hold_seq, sizeof(seq));
	spin_unlock(&rtw_phydm_hold_lock);

	mutex_lock(&dvobj->phydm_hold_sync_mutex);
	if (!rtw_is_hw_init_completed(adapter) || rtw_is_surprise_removed(adapter))
		goto out;

	for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
		if (!(req.held & BIT(id)))
			phydm_hold_release(dm, id);
		else if (dvobj->phydm_hold_force || dvobj->phydm_hold_seq[id] != seq[id])
			phydm_hold(dm, id, req.val[id]);
		dvobj->phydm_hold_seq[id] = seq[id];
	}
	dvobj->phydm_hold_force = 0;
out:
	mutex_unlock(&dvobj->phydm_hold_sync_mutex);
}

/*
 * The HAL init ran phydm's: the registers hold its values. The holds are
 * written over them here, where the hardware is up but not yet said to be,
 * and once more by the first tick, for what the rest of the init writes.
 */
static void rtw_phydm_hold_init(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct dm_struct *dm = adapter_to_phydm(adapter);
	struct rtw_phydm_hold_set req;
	int id;

	spin_lock(&rtw_phydm_hold_lock);
	req = rtw_phydm_hold_req;
	spin_unlock(&rtw_phydm_hold_lock);

	mutex_lock(&dvobj->phydm_hold_sync_mutex);
	for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
		if (req.held & BIT(id))
			phydm_hold(dm, id, req.val[id]);
		else
			phydm_hold_release(dm, id);
	}
	dvobj->phydm_hold_force = 1;
	mutex_unlock(&dvobj->phydm_hold_sync_mutex);
}

/* of the type rtw_run_in_thread_cmd() calls through (kCFI) */
static void rtw_phydm_hold_hdl(void *ctx)
{
	_adapter *adapter = ctx;
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct dm_struct *dm = adapter_to_phydm(adapter);
	struct rtw_phydm_hold_set hw;
	u32 asked = READ_ONCE(dvobj->phydm_hold_asked);
	u8 unread = 0;
	int id;

	rtw_phydm_hold_sync(adapter);

	/* what the registers hold now: read after the write, from the hardware */
	_rtw_memset(&hw, 0, sizeof(hw));
	mutex_lock(&dvobj->phydm_hold_sync_mutex);
	spin_lock(&rtw_phydm_hold_lock);
	hw.held = rtw_phydm_hold_req.held;
	spin_unlock(&rtw_phydm_hold_lock);
	for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
		if (!(hw.held & BIT(id)))
			continue;
		if (!rtw_is_hw_init_completed(adapter) || rtw_is_surprise_removed(adapter) ||
		    !phydm_hold_read(dm, id, hw.val[id]))
			unread |= BIT(id);
	}
	mutex_unlock(&dvobj->phydm_hold_sync_mutex);

	spin_lock(&rtw_phydm_hold_lock);
	dvobj->phydm_hold_hw = hw;
	dvobj->phydm_hold_unread = unread;
	/* every request put before this run began is served by it */
	WRITE_ONCE(dvobj->phydm_hold_served, asked);
	spin_unlock(&rtw_phydm_hold_lock);
	wake_up(&dvobj->phydm_hold_wq);
}

/*
 * Have the device's command thread take the holds and read the registers
 * back, and wait for it. False when it did not within the wait: the thread
 * is not there (the hardware is down), or is busy for longer.
 * Under rtw_phydm_hold_mutex.
 */
static bool rtw_phydm_hold_run(struct dvobj_priv *dvobj)
{
	_adapter *adapter = dvobj_get_primary_adapter(dvobj);
	u32 ticket = dvobj->phydm_hold_asked + 1;

	WRITE_ONCE(dvobj->phydm_hold_asked, ticket);
	if (rtw_run_in_thread_cmd(adapter, rtw_phydm_hold_hdl, adapter) != _SUCCESS)
		return false;
	return wait_event_timeout(dvobj->phydm_hold_wq,
				  (s32)(READ_ONCE(dvobj->phydm_hold_served) - ticket) >= 0,
				  msecs_to_jiffies(RTW_PHYDM_HOLD_WAIT_MS)) != 0;
}

void rtw_phydm_hold_dev_init(struct dvobj_priv *dvobj)
{
	INIT_LIST_HEAD(&dvobj->phydm_hold_node);
	mutex_init(&dvobj->phydm_hold_sync_mutex);
	init_waitqueue_head(&dvobj->phydm_hold_wq);
}

void rtw_phydm_hold_attach(struct dvobj_priv *dvobj)
{
	mutex_lock(&rtw_phydm_hold_mutex);
	list_add_tail(&dvobj->phydm_hold_node, &rtw_phydm_hold_devs);
	mutex_unlock(&rtw_phydm_hold_mutex);
}

/* After it no write or read waits on the device, and none starts. */
void rtw_phydm_hold_detach(struct dvobj_priv *dvobj)
{
	mutex_lock(&rtw_phydm_hold_mutex);
	list_del_init(&dvobj->phydm_hold_node);
	mutex_unlock(&rtw_phydm_hold_mutex);
}

/*
 * A write of the parameter: the LEN bytes at VAL. -EINVAL, with every hold
 * as it was and no register written, when any part of it is refused.
 */
int rtw_phydm_hold_write(const char *val, size_t len)
{
	struct rtw_phydm_hold_set set;
	struct dvobj_priv *dvobj;
	u8 named;
	int id;

	mutex_lock(&rtw_phydm_hold_mutex);
	/* the holds change under the mutex only: read without the lock */
	if (rtw_phydm_hold_parse(val, rtw_phydm_hold_trim(val, len), &rtw_phydm_hold_req, &set, &named)) {
		mutex_unlock(&rtw_phydm_hold_mutex);
		return -EINVAL;
	}

	spin_lock(&rtw_phydm_hold_lock);
	rtw_phydm_hold_req = set;
	for (id = 0; id < RTW_PHYDM_HOLD_NUM; id++) {
		if (named & BIT(id))
			rtw_phydm_hold_seq[id]++;
	}
	spin_unlock(&rtw_phydm_hold_lock);

	list_for_each_entry(dvobj, &rtw_phydm_hold_devs, phydm_hold_node)
		rtw_phydm_hold_run(dvobj);
	mutex_unlock(&rtw_phydm_hold_mutex);
	return 0;
}

/*
 * A read of the parameter, into the SIZE bytes at BUF: every held subsystem
 * with the value the first device's register holds, `?` for a register that
 * could not be read. The length, with the newline.
 */
int rtw_phydm_hold_read(char *buf, size_t size)
{
	struct rtw_phydm_hold_set hw;
	struct dvobj_priv *dvobj;
	u8 unread;
	size_t n;

	mutex_lock(&rtw_phydm_hold_mutex);
	hw = rtw_phydm_hold_req;
	unread = hw.held;
	dvobj = list_first_entry_or_null(&rtw_phydm_hold_devs, struct dvobj_priv, phydm_hold_node);
	if (dvobj && hw.held && rtw_phydm_hold_run(dvobj)) {
		spin_lock(&rtw_phydm_hold_lock);
		hw = dvobj->phydm_hold_hw;
		unread = dvobj->phydm_hold_unread;
		spin_unlock(&rtw_phydm_hold_lock);
	}
	mutex_unlock(&rtw_phydm_hold_mutex);

	n = rtw_phydm_hold_format(buf, size > 1 ? size - 1 : 0, &hw, unread);
	if (!n)
		return -EINVAL;
	buf[n++] = '\n';
	buf[n] = '\0';
	return (int)n;
}

void Init_ODM_ComInfo(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	PHAL_DATA_TYPE	pHalData = GET_HAL_DATA(adapter);
	struct dm_struct	*pDM_Odm = &(pHalData->odmpriv);
	struct pwrctrl_priv *pwrctl = adapter_to_pwrctl(adapter);
	int i;

	/*phydm_op_mode could be change for different scenarios: ex: SoftAP - PHYDM_BALANCE_MODE*/
	pHalData->phydm_op_mode = PHYDM_PERFORMANCE_MODE;/*Service one device*/
	rtw_odm_init_ic_type(adapter);

	if (rtw_get_intf_type(adapter) == RTW_GSPI)
		odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_INTERFACE, ODM_ITRF_SDIO);
	else
		odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_INTERFACE, rtw_get_intf_type(adapter));

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_MP_TEST_CHIP, IS_NORMAL_CHIP(pHalData->version_id));

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_PATCH_ID, pHalData->CustomerID);

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_BWIFI_TEST, adapter->registrypriv.wifi_spec);

#ifdef CONFIG_ADVANCE_OTA
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_ADVANCE_OTA, adapter->registrypriv.adv_ota);
#endif
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_RF_TYPE, pHalData->rf_type);

	{
		/* 1 ======= BoardType: ODM_CMNINFO_BOARD_TYPE ======= */
		u8 odm_board_type = ODM_BOARD_DEFAULT;

		if (pHalData->ExternalLNA_2G != 0) {
			odm_board_type |= ODM_BOARD_EXT_LNA;
			odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_EXT_LNA, 1);
		}
		if (pHalData->external_lna_5g != 0) {
			odm_board_type |= ODM_BOARD_EXT_LNA_5G;
			odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_5G_EXT_LNA, 1);
		}
		if (pHalData->ExternalPA_2G != 0) {
			odm_board_type |= ODM_BOARD_EXT_PA;
			odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_EXT_PA, 1);
		}
		if (pHalData->external_pa_5g != 0) {
			odm_board_type |= ODM_BOARD_EXT_PA_5G;
			odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_5G_EXT_PA, 1);
		}
		if (pHalData->EEPROMBluetoothCoexist)
			odm_board_type |= ODM_BOARD_BT;

		odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_BOARD_TYPE, odm_board_type);
		/* 1 ============== End of BoardType ============== */
	}

	rtw_hal_set_odm_var(adapter, HAL_ODM_REGULATION, NULL, _TRUE);

#ifdef CONFIG_DFS_MASTER
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_DFS_REGION_DOMAIN, adapter->registrypriv.dfs_region_domain);
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_DFS_MASTER_ENABLE, &(adapter_to_rfctl(adapter)->radar_detect_enabled));
#endif

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_GPA, pHalData->TypeGPA);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_APA, pHalData->TypeAPA);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_GLNA, pHalData->TypeGLNA);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_ALNA, pHalData->TypeALNA);

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_RFE_TYPE, pHalData->rfe_type);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_X_CAP_SETTING, pHalData->crystal_cap);

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_EXT_TRSW, 0);

	/*Add by YuChen for kfree init*/
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_REGRFKFREEENABLE, adapter->registrypriv.RegPwrTrimEnable);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_RFKFREEENABLE, pHalData->RfKFreeEnable);

	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_RF_ANTENNA_TYPE, pHalData->TRxAntDivType);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_BE_FIX_TX_ANT, pHalData->b_fix_tx_ant);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_WITH_EXT_ANTENNA_SWITCH, pHalData->with_extenal_ant_switch);

	/* (8822B) efuse 0x3D7 & 0x3D8 for TX PA bias */
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_EFUSE0X3D7, pHalData->efuse0x3d7);
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_EFUSE0X3D8, pHalData->efuse0x3d8);

	/* waiting for PhyDMV034 support*/
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_MANUAL_SUPPORTABILITY, &(adapter->registrypriv.phydm_ability));
	/*Add by YuChen for adaptivity init*/
	rtw_edcca_mode_sync(adapter);
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_ADAPTIVITY, &(adapter->registrypriv.adaptivity_eff));
	phydm_adaptivity_info_init(pDM_Odm, PHYDM_ADAPINFO_CARRIER_SENSE_ENABLE, (adapter->registrypriv.adaptivity_mode != 0) ? TRUE : FALSE);
	phydm_adaptivity_info_init(pDM_Odm, PHYDM_ADAPINFO_TH_L2H_INI, adapter->registrypriv.adaptivity_th_l2h_ini);
	phydm_adaptivity_info_init(pDM_Odm, PHYDM_ADAPINFO_TH_EDCCA_HL_DIFF, adapter->registrypriv.adaptivity_th_edcca_hl_diff);

	/*halrf info init*/
	halrf_cmn_info_init(pDM_Odm, HALRF_CMNINFO_EEPROM_THERMAL_VALUE, pHalData->eeprom_thermal_meter);
	halrf_cmn_info_init(pDM_Odm, HALRF_CMNINFO_PWT_TYPE, 0);

	if (rtw_odm_adaptivity_needed(adapter) == _TRUE)
		rtw_odm_adaptivity_config_msg(RTW_DBGDUMP, adapter);

#ifdef CONFIG_IQK_PA_OFF
	odm_cmn_info_init(pDM_Odm, ODM_CMNINFO_IQKPAOFF, 1);
#endif
	rtw_hal_update_iqk_fw_offload_cap(adapter);
	#ifdef CONFIG_FW_OFFLOAD_PARAM_INIT
	rtw_hal_update_param_init_fw_offload_cap(adapter);
	#endif

	/* Pointer reference */
	/*Antenna diversity relative parameters*/
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_ANT_DIV, &(pHalData->AntDivCfg));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_MP_MODE, &(adapter->registrypriv.mp_mode));

	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_BB_OPERATION_MODE, &(pHalData->phydm_op_mode));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_TX_UNI, &(dvobj->traffic_stat.tx_bytes));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_RX_UNI, &(dvobj->traffic_stat.rx_bytes));

	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_BAND, &(pHalData->current_band_type));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_FORCED_RATE, &(pHalData->ForcedDataRate));

	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_SEC_CHNL_OFFSET, &(pHalData->nCur40MhzPrimeSC));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_SEC_MODE, &(adapter->securitypriv.dot11PrivacyAlgrthm));
#ifdef CONFIG_NARROWBAND_SUPPORTING
	if ((adapter->registrypriv.rtw_nb_config == RTW_NB_CONFIG_WIDTH_10)
		|| (adapter->registrypriv.rtw_nb_config == RTW_NB_CONFIG_WIDTH_5)) {
		odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_BW, &(adapter->registrypriv.rtw_nb_config));
	}
	else
#endif
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_BW, &(pHalData->current_channel_bw));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_CHNL, &(pHalData->current_channel));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_NET_CLOSED, &(adapter->net_closed));

	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_SCAN, &(pHalData->bScanInProcess));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_POWER_SAVING, &(pwrctl->bpower_saving));
	/*Add by Yuchen for phydm beamforming*/
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_TX_TP, &(dvobj->traffic_stat.cur_tx_tp));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_RX_TP, &(dvobj->traffic_stat.cur_rx_tp));
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_ANT_TEST, &(pHalData->antenna_test));
#ifdef CONFIG_RTL8723B
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_IS1ANTENNA, &pHalData->EEPROMBluetoothAntNum);
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_RFDEFAULTPATH, &pHalData->ant_path);
#endif /*CONFIG_RTL8723B*/
#ifdef CONFIG_USB_HCI
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_HUBUSBMODE, &(dvobj->usb_speed));
#endif

#ifdef CONFIG_DYNAMIC_SOML
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_ADAPTIVE_SOML, &(adapter->registrypriv.dyn_soml_en));
#endif
#ifdef CONFIG_RTW_PATH_DIV
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_PATH_DIV, &(adapter->registrypriv.path_div));
#endif
	odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_FCS_MODE, &(pHalData->multi_ch_switch_mode));

	/*halrf info hook*/
	/* waiting for PhyDMV034 support*/
	halrf_cmn_info_hook(pDM_Odm, HALRF_CMNINFO_MANUAL_RF_SUPPORTABILITY, &(adapter->registrypriv.halrf_ability));
#ifdef CONFIG_MP_INCLUDED
	halrf_cmn_info_hook(pDM_Odm, HALRF_CMNINFO_CON_TX, &(adapter->mppriv.mpt_ctx.is_start_cont_tx));
	halrf_cmn_info_hook(pDM_Odm, HALRF_CMNINFO_SINGLE_TONE, &(adapter->mppriv.mpt_ctx.is_single_tone));
	halrf_cmn_info_hook(pDM_Odm, HALRF_CMNINFO_CARRIER_SUPPRESSION, &(adapter->mppriv.mpt_ctx.is_carrier_suppression));
	halrf_cmn_info_hook(pDM_Odm, HALRF_CMNINFO_MP_RATE_INDEX, &(adapter->mppriv.mpt_ctx.mpt_rate_index));
#endif/*CONFIG_MP_INCLUDED*/
	for (i = 0; i < ODM_ASSOCIATE_ENTRY_NUM; i++)
		phydm_cmn_sta_info_hook(pDM_Odm, i, NULL);

	rtw_phydm_ops_func_init(pDM_Odm);
	phydm_dm_early_init(pDM_Odm);
	/* TODO */
	/* odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_BT_OPERATION, _FALSE); */
	/* odm_cmn_info_hook(pDM_Odm, ODM_CMNINFO_BT_DISABLE_EDCA, _FALSE); */
}


static u32 edca_setting_UL[HT_IOT_PEER_MAX] =
/*UNKNOWN, REALTEK_90, REALTEK_92SE, BROADCOM,*/
/*RALINK, ATHEROS, CISCO, MERU, MARVELL, 92U_AP, SELF_AP(DownLink/Tx) */
{ 0x5e4322, 0xa44f, 0x5e4322, 0x5ea32b, 0x5ea422, 0x5ea322, 0x3ea430, 0x5ea42b, 0x5ea44f, 0x5e4322, 0x5e4322};

static u32 edca_setting_DL[HT_IOT_PEER_MAX] =
/*UNKNOWN, REALTEK_90, REALTEK_92SE, BROADCOM,*/
/*RALINK, ATHEROS, CISCO, MERU, MARVELL, 92U_AP, SELF_AP(UpLink/Rx)*/
{ 0xa44f, 0x5ea44f,	 0x5e4322, 0x5ea42b, 0xa44f, 0xa630, 0x5ea630, 0x5ea42b, 0xa44f, 0xa42b, 0xa42b};

static u32 edca_setting_dl_g_mode[HT_IOT_PEER_MAX] =
/*UNKNOWN, REALTEK_90, REALTEK_92SE, BROADCOM,*/
/*RALINK, ATHEROS, CISCO, MERU, MARVELL, 92U_AP, SELF_AP */
{ 0x4322, 0xa44f, 0x5e4322, 0xa42b, 0x5e4322, 0x4322,	 0xa42b, 0x5ea42b, 0xa44f, 0x5e4322, 0x5ea42b};


struct turbo_edca_setting{
	u32 edca_ul; /* uplink, tx */
	u32 edca_dl; /* downlink, rx */
};

#define TURBO_EDCA_ENT(UL, DL) {UL, DL}

#if 0
#define TURBO_EDCA_MODE_NUM 18
static struct turbo_edca_setting rtw_turbo_edca[TURBO_EDCA_MODE_NUM] = {
	TURBO_EDCA_ENT(0xa42b, 0xa42b), /* mode 0 */
	TURBO_EDCA_ENT(0x431c, 0x431c), /* mode 1 */
	TURBO_EDCA_ENT(0x4319, 0x4319), /* mode 2 */

	TURBO_EDCA_ENT(0x5ea42b, 0x5ea42b), /* mode 3 */
	TURBO_EDCA_ENT(0x5e431c, 0x5e431c), /* mode 4 */
	TURBO_EDCA_ENT(0x5e4319, 0x5e4319), /* mode 5 */

	TURBO_EDCA_ENT(0x6ea42b, 0x6ea42b), /* mode 6 */
	TURBO_EDCA_ENT(0x6e431c, 0x6e431c), /* mode 7 */
	TURBO_EDCA_ENT(0x6e4319, 0x6e4319), /* mode 8 */

	TURBO_EDCA_ENT(0x5ea42b, 0xa42b), /* mode 9 */
	TURBO_EDCA_ENT(0x5e431c, 0x431c), /* mode 10 */
	TURBO_EDCA_ENT(0x5e4319, 0x4319), /* mode 11 */

	TURBO_EDCA_ENT(0x6ea42b, 0xa42b), /* mode 12 */
	TURBO_EDCA_ENT(0x6e431c, 0x431c), /* mode 13 */
	TURBO_EDCA_ENT(0x6e4319, 0x4319), /* mode 14 */

	TURBO_EDCA_ENT(0x431c, 0x5e431c), /* mode 15 */

	TURBO_EDCA_ENT(0xa42b, 0x5ea42b), /* mode 16 */

	TURBO_EDCA_ENT(0x138642b, 0x431c), /* mode 17 */
};
#else
#define TURBO_EDCA_MODE_NUM 8
static struct turbo_edca_setting rtw_turbo_edca[TURBO_EDCA_MODE_NUM] = {
	/* { UL, DL } */
	TURBO_EDCA_ENT(0x5e431c, 0x431c), /* mode 0 */

	TURBO_EDCA_ENT(0x431c, 0x431c), /* mode 1 */

	TURBO_EDCA_ENT(0x5e431c, 0x5e431c), /* mode 2 */

	TURBO_EDCA_ENT(0x5ea42b, 0x5ea42b), /* mode 3 */

	TURBO_EDCA_ENT(0x5ea42b, 0x431c), /* mode 4 */

	TURBO_EDCA_ENT(0x6ea42b, 0x6ea42b), /* mode 5 */

	TURBO_EDCA_ENT(0xa42b, 0xa42b), /* mode 6 */

	TURBO_EDCA_ENT(0x5e431c, 0xa42b), /* mode 7 */
};
#endif

void rtw_hal_turbo_edca(_adapter *adapter)
{
	HAL_DATA_TYPE		*hal_data = GET_HAL_DATA(adapter);
	struct dvobj_priv		*dvobj = adapter_to_dvobj(adapter);
	struct recv_priv		*precvpriv = &(adapter->recvpriv);
	struct registry_priv		*pregpriv = &adapter->registrypriv;
	struct mlme_ext_priv	*pmlmeext = &(adapter->mlmeextpriv);
	struct mlme_ext_info	*pmlmeinfo = &(pmlmeext->mlmext_info);

	/* Parameter suggested by Scott  */
#if 0
	u32	EDCA_BE_UL = edca_setting_UL[p_mgnt_info->iot_peer];
	u32	EDCA_BE_DL = edca_setting_DL[p_mgnt_info->iot_peer];
#endif
	u32	EDCA_BE_UL = 0x5ea42b;
	u32	EDCA_BE_DL = 0x00a42b;
	u8	ic_type = rtw_get_chip_type(adapter);

	u8	iot_peer = 0;
	u8	wireless_mode = 0xFF;                 /* invalid value */
	u8	traffic_index;
	u32	edca_param;
	u64	cur_tx_bytes = 0;
	u64	cur_rx_bytes = 0;
	u8	bbtchange = _TRUE;
	u8	is_bias_on_rx = _FALSE;
	u8	is_linked = _FALSE;
	u8	interface_type;

	if (hal_data->dis_turboedca == 1)
		return;

	if (rtw_mi_check_status(adapter, MI_ASSOC))
		is_linked = _TRUE;

	if (is_linked != _TRUE) {
		precvpriv->is_any_non_be_pkts = _FALSE;
		return;
	}

	if (pregpriv->wifi_spec == 1) { /* || (pmlmeinfo->HT_enable == 0)) */
		precvpriv->is_any_non_be_pkts = _FALSE;
		return;
	}

	interface_type = rtw_get_intf_type(adapter);
	wireless_mode = pmlmeext->cur_wireless_mode;

	iot_peer = pmlmeinfo->assoc_AP_vendor;

	if (iot_peer >=  HT_IOT_PEER_MAX) {
		precvpriv->is_any_non_be_pkts = _FALSE;
		return;
	}

	if (ic_type == RTL8188E) {
		if ((iot_peer == HT_IOT_PEER_RALINK) || (iot_peer == HT_IOT_PEER_ATHEROS))
			is_bias_on_rx = _TRUE;
	}

	/* Check if the status needs to be changed. */
	if ((bbtchange) || (!precvpriv->is_any_non_be_pkts)) {
		cur_tx_bytes = dvobj->traffic_stat.cur_tx_bytes;
		cur_rx_bytes = dvobj->traffic_stat.cur_rx_bytes;

		/* traffic, TX or RX */
		if (is_bias_on_rx) {
			if (cur_tx_bytes > (cur_rx_bytes << 2)) {
				/* Uplink TP is present. */
				traffic_index = UP_LINK;
			} else {
				/* Balance TP is present. */
				traffic_index = DOWN_LINK;
			}
		} else {
			if (cur_rx_bytes > (cur_tx_bytes << 2)) {
				/* Downlink TP is present. */
				traffic_index = DOWN_LINK;
			} else {
				/* Balance TP is present. */
				traffic_index = UP_LINK;
			}
		}
#if 0
		if ((p_dm_odm->dm_edca_table.prv_traffic_idx != traffic_index)
			|| (!p_dm_odm->dm_edca_table.is_current_turbo_edca))
#endif
		{
			if (interface_type == RTW_PCIE) {
				EDCA_BE_UL = 0x6ea42b;
				EDCA_BE_DL = 0x6ea42b;
			}

			/* 92D txop can't be set to 0x3e for cisco1250 */
			if ((iot_peer == HT_IOT_PEER_CISCO) && (wireless_mode == ODM_WM_N24G)) {
				EDCA_BE_DL = edca_setting_DL[iot_peer];
				EDCA_BE_UL = edca_setting_UL[iot_peer];
			}
			/* merge from 92s_92c_merge temp*/
			else if ((iot_peer == HT_IOT_PEER_CISCO) && ((wireless_mode == ODM_WM_G) || (wireless_mode == (ODM_WM_B | ODM_WM_G)) || (wireless_mode == ODM_WM_A) || (wireless_mode == ODM_WM_B)))
				EDCA_BE_DL = edca_setting_dl_g_mode[iot_peer];
			else if ((iot_peer == HT_IOT_PEER_AIRGO) && ((wireless_mode == ODM_WM_G) || (wireless_mode == ODM_WM_A)))
				EDCA_BE_DL = 0xa630;
			else if (iot_peer == HT_IOT_PEER_MARVELL) {
				EDCA_BE_DL = edca_setting_DL[iot_peer];
				EDCA_BE_UL = edca_setting_UL[iot_peer];
			} else if (iot_peer == HT_IOT_PEER_ATHEROS) {
				/* Set DL EDCA for Atheros peer to 0x3ea42b.*/
				/* Suggested by SD3 Wilson for ASUS TP issue.*/
				EDCA_BE_DL = edca_setting_DL[iot_peer];
			}

			if ((ic_type == RTL8812) || (ic_type == RTL8821) || (ic_type == RTL8192E) || (ic_type == RTL8192F)) { /* add 8812AU/8812AE */
				EDCA_BE_UL = 0x5ea42b;
				EDCA_BE_DL = 0x5ea42b;

				RTW_DBG("8812A: EDCA_BE_UL=0x%x EDCA_BE_DL =0x%x\n", EDCA_BE_UL, EDCA_BE_DL);
			}

			if (interface_type == RTW_PCIE &&
				((ic_type == RTL8822B)
				|| (ic_type == RTL8822C)
				|| (ic_type == RTL8814A) || (ic_type == RTL8814B))) {
				EDCA_BE_UL = 0x6ea42b;
				EDCA_BE_DL = 0x6ea42b;
			}

			if ((ic_type == RTL8822B)
			    && (interface_type == RTW_SDIO))
				EDCA_BE_DL = 0x00431c;

#ifdef CONFIG_RTW_TPT_MODE
			if ( dvobj->tpt_mode > 0 ) {
				EDCA_BE_UL = dvobj->edca_be_ul;
				EDCA_BE_DL = dvobj->edca_be_dl;
			}
#endif /* CONFIG_RTW_TPT_MODE */

			/* keep this condition at last check */
			if (hal_data->dis_turboedca == 2) {

					if (hal_data->edca_param_mode < TURBO_EDCA_MODE_NUM) {

						struct turbo_edca_setting param;

						param = rtw_turbo_edca[hal_data->edca_param_mode];

						EDCA_BE_UL = param.edca_ul;
						EDCA_BE_DL = param.edca_dl;

					} else {

						EDCA_BE_UL = hal_data->edca_param_mode;
						EDCA_BE_DL = hal_data->edca_param_mode;
					}
			}

			if (traffic_index == DOWN_LINK)
				edca_param = EDCA_BE_DL;
			else
				edca_param = EDCA_BE_UL;

#ifdef CONFIG_EXTEND_LOWRATE_TXOP
#define TXOP_CCK1M			0x01A6
#define TXOP_CCK2M			0x00E6
#define TXOP_CCK5M			0x006B
#define TXOP_OFD6M			0x0066
#define TXOP_MCS6M			0x0061
{
			struct sta_info *psta;
			struct macid_ctl_t *macid_ctl = dvobj_to_macidctl(dvobj);
			u8 mac_id, role, current_rate_id;

			/*	search all used & connect2AP macid	*/
			for (mac_id = 0; mac_id < macid_ctl->num; mac_id++) {
				if (rtw_macid_is_used(macid_ctl, mac_id))  {
					role = GET_H2CCMD_MSRRPT_PARM_ROLE(&(macid_ctl->h2c_msr[mac_id]));
					if (role != H2C_MSR_ROLE_AP)
						continue;

					psta = macid_ctl->sta[mac_id];
					current_rate_id = rtw_get_current_tx_rate(adapter, psta);
					/*  Check init tx_rate==1M and set 0x508[31:16]==0x019B(unit 32us) if it is 	*/
					switch (current_rate_id) {
						case DESC_RATE1M:
							edca_param &= 0x0000FFFF;
							edca_param |= (TXOP_CCK1M<<16);
							break;
						case DESC_RATE2M:
							edca_param &= 0x0000FFFF;
							edca_param |= (TXOP_CCK2M<<16);
							break;
						case DESC_RATE5_5M:
							edca_param &= 0x0000FFFF;
							edca_param |= (TXOP_CCK5M<<16);
							break;
						case DESC_RATE6M:
							edca_param &= 0x0000FFFF;
							edca_param |= (TXOP_OFD6M<<16);
							break;
						case DESC_RATEMCS0:
							edca_param &= 0x0000FFFF;
							edca_param |= (TXOP_MCS6M<<16);
							break;
						default:
							break;
					}
				}
			}
}
#endif /* CONFIG_EXTEND_LOWRATE_TXOP */

#ifdef 	CONFIG_RTW_CUSTOMIZE_BEEDCA
			edca_param = CONFIG_RTW_CUSTOMIZE_BEEDCA;
#endif

			if ( edca_param != hal_data->ac_param_be) {

				rtw_hal_set_hwreg(adapter, HW_VAR_AC_PARAM_BE, (u8 *)(&edca_param));

				RTW_DBG("Turbo EDCA =0x%x\n", edca_param);
			}

			hal_data->prv_traffic_idx = traffic_index;
		}

		hal_data->is_turbo_edca = _TRUE;
	} else {
		/*  */
		/* Turn Off EDCA turbo here. */
		/* Restore original EDCA according to the declaration of AP. */
		/*  */
		if (hal_data->is_turbo_edca) {
			edca_param = hal_data->ac_param_be;
			rtw_hal_set_hwreg(adapter, HW_VAR_AC_PARAM_BE, (u8 *)(&edca_param));
			hal_data->is_turbo_edca = _FALSE;
		}
	}

}

s8 rtw_dm_get_min_rssi(_adapter *adapter)
{
	struct macid_ctl_t *macid_ctl = adapter_to_macidctl(adapter);
	struct sta_info *sta;
	s8 min_rssi = 127, rssi;
	int i;

	for (i = 0; i < MACID_NUM_SW_LIMIT; i++) {
		sta = macid_ctl->sta[i];
		if (!sta || !GET_H2CCMD_MSRRPT_PARM_OPMODE(macid_ctl->h2c_msr + i)
			|| is_broadcast_mac_addr(sta->cmn.mac_addr))
			continue;
		rssi = sta->cmn.rssi_stat.rssi;
		if (rssi >= 0 && min_rssi > rssi)
			min_rssi = rssi;
	}

	return min_rssi == 127 ? 0 : min_rssi;
}

s8 rtw_phydm_get_min_rssi(_adapter *adapter)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);
	s8 rssi_min = 0;

	rssi_min = phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_RSSI_MIN);
	return rssi_min;
}

u8 rtw_phydm_get_cur_igi(_adapter *adapter)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);
	u8 cur_igi = 0;

	cur_igi = phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CURR_IGI);
	return cur_igi;
}

/*
 * How many peers we are the beamformee of: the peer said it is a beamformer
 * (VHT SU or HT explicit), we said we are a beamformee, and phydm holds an
 * entry for it. The count rises when the entry is taken at the join, before
 * the work item that programs the MAC for it has run. 0 when beamforming was
 * not negotiated, when the entry table (two peers) was full, or when
 * beamforming is not built.
 */
u8 rtw_phydm_su_bfee_peers(_adapter *adapter)
{
#if defined(CONFIG_BEAMFORMING) && defined(PHYDM_BEAMFORMING_SUPPORT)
	return adapter_to_phydm(adapter)->beamforming_info.beamformer_su_cnt;
#else
	return 0;
#endif
}

void rtw_phydm_get_dig_stat(_adapter *adapter, struct rtw_dig_stat *st)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);

	st->igi = phydm->dm_dig_table.cur_ig_value;
	st->fa = phydm->false_alm_cnt.cnt_all;
	st->cca = phydm->false_alm_cnt.cnt_cca_all;
	st->bcn = phydm->phy_dbg_info.beacon_cnt_in_period;
	st->bcn_loss_th = phydm->dm_dig_table.bcn_loss_th;
	st->bcn_loss_cnt = phydm->dm_dig_table.bcn_loss_cnt;
}

void rtw_phydm_tele_setup(struct rtw_phydm_tele *t)
{
	seqlock_init(&t->seq);
	t->period_ms = RTW_DYNAMIC_CHECK_MS; /* the constant the tick is rearmed with: written once, never re-zeroed */
}

/* the values of a fresh phydm, in one write section; tick and tick_ns keep their values (rtw_phydm_tele.h) */
void rtw_phydm_tele_reset(struct rtw_phydm_tele *t)
{
	write_seqlock(&t->seq);
	t->inits = t->inits + 1;
	t->ticked = 0;
	t->fa_fresh = 0;
	t->fa_cck = 0;
	t->fa_ofdm = 0;
	t->cca_cck = 0;
	t->cca_ofdm = 0;
	t->crc_ok_cck = 0;
	t->crc_err_cck = 0;
	t->crc_ok_ofdm = 0;
	t->crc_err_ofdm = 0;
	t->crc_ok_ht = 0;
	t->crc_err_ht = 0;
	t->crc_ok_vht = 0;
	t->crc_err_vht = 0;
	t->crc_ok_all = 0;
	t->crc_err_all = 0;
	t->edcca = 0;
	t->clm_ratio = 0;
	t->clm_result = 0;
	t->clm_period = 0;
	t->clm_stamp = 0;
	t->cfo_khz = 0;
	t->cfo_crystal_cap = 0;
	t->cfo_adjusted = 0;
	memset(t->nhm_bin, 0, sizeof(t->nhm_bin));
	memset(t->nhm_th, 0, sizeof(t->nhm_th));
	t->nhm_period = 0;
	t->nhm_igi = 0;
	t->nhm_ratio = 0;
	t->nhm_sum = 0;
	t->nhm_stamp = 0;
	t->nhm_incl_cca = 0;
	t->nhm_incl_txon = 0;
	t->nhm_divider = 0;
	write_sequnlock(&t->seq);
}

/*
 * Now, in ns of CLOCK_BOOTTIME, the clock tick_ns is stamped with: the
 * same version walk the tree's other boottime caller uses
 * (rtw_get_systime_us, os_dep/linux/ioctl_cfg80211.c).
 */
static u64 rtw_phydm_tele_boottime_ns(void)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 20, 0))
	return ktime_to_ns(ktime_get_boottime());
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 39))
	struct timespec ts;

	get_monotonic_boottime(&ts);
	return (u64)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
#else
	struct timeval tv;

	do_gettimeofday(&tv);
	return (u64)tv.tv_sec * 1000000000ULL + tv.tv_usec * 1000;
#endif
}

/*
 * The tick's last act: copy what phydm computed on this tick (rtw_phydm_tele.h
 * says what the fields are and how a reader uses them). Field by field, not
 * the whole dm_struct: only what a reader is shown, and only from memory.
 */
void rtw_phydm_tele_fill(struct rtw_phydm_tele *t, struct dm_struct *phydm)
{
	struct phydm_fa_struct *f = &phydm->false_alm_cnt;
	struct phydm_cfo_track_struct *cfo = &phydm->dm_cfo_track;
	struct ccx_info *ccx = &phydm->dm_ccx_info;
	u8 fa_fresh;
	int i;

	BUILD_BUG_ON(RTW_TELE_NHM_BINS != NHM_RPT_NUM);
	BUILD_BUG_ON(RTW_TELE_NHM_THS != NHM_TH_NUM);

	/*
	 * Nothing was computed this tick: the phydm watchdog was disabled.
	 * Publishing would republish last period's numbers under a stamp
	 * this tick never earned.
	 */
	if (phydm->disable_phydm_watchdog)
		return; /* phydm skipped this tick: the record keeps its age */

	/*
	 * The false-alarm statistics - the one phydm function that refreshes
	 * the FA/CCA/CRC counts and the only caller of the dbg-port read of
	 * the EDCCA flag - return without touching them when ODM_BB_FA_CNT
	 * is off in the ability mask (phydm_dig.c): the dbg-port read behind
	 * the flag runs nowhere else, so it is frozen with them. NHM, CLM and
	 * CFO are other functions' work, so the mask freezes exactly what it
	 * gates, flagged by fa_fresh, not the whole tick.
	 */
	fa_fresh = (phydm->support_ability & ODM_BB_FA_CNT) ? 1 : 0;

	write_seqlock(&t->seq);
	t->tick_ns = rtw_phydm_tele_boottime_ns();
	t->fa_fresh = fa_fresh;

	if (fa_fresh) {
		t->fa_cck = f->cnt_cck_fail;
		t->fa_ofdm = f->cnt_ofdm_fail;
		t->cca_cck = f->cnt_cck_cca;
		t->cca_ofdm = f->cnt_ofdm_cca;
		t->crc_ok_cck = f->cnt_cck_crc32_ok;
		t->crc_err_cck = f->cnt_cck_crc32_error;
		t->crc_ok_ofdm = f->cnt_ofdm_crc32_ok;
		t->crc_err_ofdm = f->cnt_ofdm_crc32_error;
		t->crc_ok_ht = f->cnt_ht_crc32_ok;
		t->crc_err_ht = f->cnt_ht_crc32_error;
		t->crc_ok_vht = f->cnt_vht_crc32_ok;
		t->crc_err_vht = f->cnt_vht_crc32_error;
		t->crc_ok_all = f->cnt_crc32_ok_all;
		t->crc_err_all = f->cnt_crc32_error_all;
		t->edcca = f->edcca_flag;
	}

#ifdef CLM_SUPPORT
	t->clm_ratio = ccx->clm_ratio;
	t->clm_result = ccx->clm_result;
	t->clm_period = ccx->clm_period;
	t->clm_stamp = ccx->clm_rpt_stamp;
#else
	t->clm_ratio = 0;
	t->clm_result = 0;
	t->clm_period = 0;
	t->clm_stamp = 0;
#endif

	t->cfo_khz = cfo->CFO_ave_pre; /* signed kHz, the average phydm itself computed */
	t->cfo_crystal_cap = cfo->crystal_cap;
	t->cfo_adjusted = cfo->is_adjust ? 1 : 0;

#ifdef NHM_SUPPORT
	for (i = 0; i < RTW_TELE_NHM_BINS; i++)
		t->nhm_bin[i] = ccx->nhm_result[i];
	for (i = 0; i < RTW_TELE_NHM_THS; i++)
		t->nhm_th[i] = ccx->nhm_th[i];
	t->nhm_period = ccx->nhm_period;
	t->nhm_igi = ccx->nhm_igi;
	t->nhm_ratio = ccx->nhm_ratio;
	t->nhm_sum = ccx->nhm_rpt_sum;
	t->nhm_stamp = ccx->nhm_rpt_stamp;
	t->nhm_incl_cca = ccx->nhm_include_cca;
	t->nhm_incl_txon = ccx->nhm_include_txon;
	t->nhm_divider = ccx->nhm_divider_opt;
#else
	memset(t->nhm_bin, 0, sizeof(t->nhm_bin));
	memset(t->nhm_th, 0, sizeof(t->nhm_th));
	t->nhm_period = 0;
	t->nhm_igi = 0;
	t->nhm_ratio = 0;
	t->nhm_sum = 0;
	t->nhm_stamp = 0;
	t->nhm_incl_cca = 0;
	t->nhm_incl_txon = 0;
	t->nhm_divider = 0;
#endif

	t->ticked = 1; /* the values are a tick's numbers again: nothing but this fill clears it */
	t->tick = t->tick + 1; /* last: the newest field a straddle-free reader sees */
	write_sequnlock(&t->seq);
}

void rtw_phydm_tele_copy(const struct rtw_phydm_tele *t, struct rtw_phydm_tele_read *out)
{
	unsigned int seq;
	int i;

	do {
		seq = read_seqbegin(&t->seq);
		out->tick = t->tick;
		out->tick_ns = t->tick_ns;
		out->inits = t->inits;
		out->ticked = t->ticked;
		out->fa_fresh = t->fa_fresh;
		out->period_ms = t->period_ms;
		out->fa_cck = t->fa_cck;
		out->fa_ofdm = t->fa_ofdm;
		out->cca_cck = t->cca_cck;
		out->cca_ofdm = t->cca_ofdm;
		out->crc_ok_cck = t->crc_ok_cck;
		out->crc_err_cck = t->crc_err_cck;
		out->crc_ok_ofdm = t->crc_ok_ofdm;
		out->crc_err_ofdm = t->crc_err_ofdm;
		out->crc_ok_ht = t->crc_ok_ht;
		out->crc_err_ht = t->crc_err_ht;
		out->crc_ok_vht = t->crc_ok_vht;
		out->crc_err_vht = t->crc_err_vht;
		out->crc_ok_all = t->crc_ok_all;
		out->crc_err_all = t->crc_err_all;
		out->edcca = t->edcca;
		out->clm_ratio = t->clm_ratio;
		out->clm_result = t->clm_result;
		out->clm_period = t->clm_period;
		out->clm_stamp = t->clm_stamp;
		out->cfo_khz = t->cfo_khz;
		out->cfo_crystal_cap = t->cfo_crystal_cap;
		out->cfo_adjusted = t->cfo_adjusted;
		for (i = 0; i < RTW_TELE_NHM_BINS; i++)
			out->nhm_bin[i] = t->nhm_bin[i];
		for (i = 0; i < RTW_TELE_NHM_THS; i++)
			out->nhm_th[i] = t->nhm_th[i];
		out->nhm_period = t->nhm_period;
		out->nhm_igi = t->nhm_igi;
		out->nhm_ratio = t->nhm_ratio;
		out->nhm_sum = t->nhm_sum;
		out->nhm_stamp = t->nhm_stamp;
		out->nhm_incl_cca = t->nhm_incl_cca;
		out->nhm_incl_txon = t->nhm_incl_txon;
		out->nhm_divider = t->nhm_divider;
	} while (read_seqretry(&t->seq, seq));
}

void rtw_phydm_get_tele(_adapter *adapter, struct rtw_phydm_tele_read *out)
{
	rtw_phydm_tele_copy(&GET_HAL_DATA(adapter)->phydm_tele, out);
}

u32 rtw_phydm_get_phy_cnt(_adapter *adapter, enum phy_cnt cnt)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);

	if (cnt == FA_OFDM)
		return  phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_FA_OFDM);
	else if (cnt == FA_CCK)
		return  phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_FA_CCK);
	else if (cnt == FA_TOTAL)
		return  phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_FA_TOTAL);
	else if (cnt == CCA_OFDM)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CCA_OFDM);
	else if (cnt == CCA_CCK)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CCA_CCK);
	else if (cnt == CCA_ALL)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CCA_ALL);
	else if (cnt == CRC32_OK_VHT)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_OK_VHT);
	else if (cnt == CRC32_OK_HT)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_OK_HT);
	else if (cnt == CRC32_OK_LEGACY)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_OK_LEGACY);
	else if (cnt == CRC32_OK_CCK)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_OK_CCK);
	else if (cnt == CRC32_ERROR_VHT)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_ERROR_VHT);
	else if (cnt == CRC32_ERROR_HT)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_ERROR_HT);
	else if (cnt == CRC32_ERROR_LEGACY)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_ERROR_LEGACY);
	else if (cnt == CRC32_ERROR_CCK)
		return	phydm_cmn_info_query(phydm, (enum phydm_info_query) PHYDM_INFO_CRC32_ERROR_CCK);
	else
		return 0;
}

u8 rtw_phydm_is_iqk_in_progress(_adapter *adapter)
{
	u8 rts = _FALSE;
	struct dm_struct *podmpriv = adapter_to_phydm(adapter);

	odm_acquire_spin_lock(podmpriv, RT_IQK_SPINLOCK);
	if (podmpriv->rf_calibrate_info.is_iqk_in_progress == _TRUE) {
		RTW_ERR("IQK InProgress\n");
		rts = _TRUE;
	}
	odm_release_spin_lock(podmpriv, RT_IQK_SPINLOCK);

	return rts;
}

void SetHalODMVar(
	PADAPTER				Adapter,
	HAL_ODM_VARIABLE		eVariable,
	void						*pValue1,
	BOOLEAN					bSet)
{
	struct dm_struct *podmpriv = adapter_to_phydm(Adapter);
	/* _irqL irqL; */
	switch (eVariable) {
	case HAL_ODM_STA_INFO: {
		struct sta_info *psta = (struct sta_info *)pValue1;

		if (bSet) {
			RTW_INFO("### Set STA_(%d) info ###\n", psta->cmn.mac_id);
			psta->cmn.dm_ctrl = STA_DM_CTRL_ACTIVE;
			phydm_cmn_sta_info_hook(podmpriv, psta->cmn.mac_id, &(psta->cmn));
		} else {
			/* _enter_critical_bh(&pHalData->odm_stainfo_lock, &irqL); */
			psta->cmn.dm_ctrl = 0;
			/*
			 * Only the row that still names this entry: a free clears
			 * it in both of its halves, and the row of an id another
			 * entry holds is not this entry's to clear.
			 */
			if (psta->cmn.mac_id < ODM_ASSOCIATE_ENTRY_NUM
			    && podmpriv->phydm_sta_info[psta->cmn.mac_id] == &psta->cmn) {
				RTW_INFO("### Clean STA_(%d) info ###\n", psta->cmn.mac_id);
				phydm_cmn_sta_info_hook(podmpriv, psta->cmn.mac_id, NULL);
			}

			/* _exit_critical_bh(&pHalData->odm_stainfo_lock, &irqL); */
		}
	}
		break;
	case HAL_ODM_P2P_STATE:
		odm_cmn_info_update(podmpriv, ODM_CMNINFO_WIFI_DIRECT, bSet);
		break;
	case HAL_ODM_WIFI_DISPLAY_STATE:
		odm_cmn_info_update(podmpriv, ODM_CMNINFO_WIFI_DISPLAY, bSet);
		break;
	case HAL_ODM_REGULATION:
		/* used to auto enable/disable adaptivity by SD7 */
		phydm_adaptivity_info_update(podmpriv, PHYDM_ADAPINFO_DOMAIN_CODE_2G, 0);
		phydm_adaptivity_info_update(podmpriv, PHYDM_ADAPINFO_DOMAIN_CODE_5G, 0);
		break;
	case HAL_ODM_INITIAL_GAIN: {
		u8 rx_gain = *((u8 *)(pValue1));
		/*printk("rx_gain:%x\n",rx_gain);*/
		if (rx_gain == 0xff) {/*restore rx gain*/
			/*odm_write_dig(podmpriv,pDigTable->backup_ig_value);*/
			odm_pause_dig(podmpriv, PHYDM_RESUME, PHYDM_PAUSE_LEVEL_0, rx_gain);
		} else {
			/*pDigTable->backup_ig_value = pDigTable->cur_ig_value;*/
			/*odm_write_dig(podmpriv,rx_gain);*/
			odm_pause_dig(podmpriv, PHYDM_PAUSE, PHYDM_PAUSE_LEVEL_0, rx_gain);
		}
	}
	break;
	case HAL_ODM_RX_INFO_DUMP: {
		u8 cur_igi = 0;
		s8 rssi_min;
		void *sel;

		sel = pValue1;
		cur_igi = rtw_phydm_get_cur_igi(Adapter);
		rssi_min = rtw_phydm_get_min_rssi(Adapter);

		_RTW_PRINT_SEL(sel, "============ Rx Info dump ===================\n");
		_RTW_PRINT_SEL(sel, "is_linked = %d, rssi_min = %d(%%)(%d(%%)), current_igi = 0x%x\n"
			, podmpriv->is_linked, rssi_min, rtw_dm_get_min_rssi(Adapter), cur_igi);
		_RTW_PRINT_SEL(sel, "cnt_cck_fail = %d, cnt_ofdm_fail = %d, Total False Alarm = %d\n",
			rtw_phydm_get_phy_cnt(Adapter, FA_CCK),
			rtw_phydm_get_phy_cnt(Adapter, FA_OFDM),
			rtw_phydm_get_phy_cnt(Adapter, FA_TOTAL));

		if (podmpriv->is_linked) {
			_RTW_PRINT_SEL(sel, "rx_rate = %s", HDATA_RATE(podmpriv->rx_rate));
			if (IS_HARDWARE_TYPE_8814A(Adapter))
				_RTW_PRINT_SEL(sel, " rssi_a = %d(%%), rssi_b = %d(%%), rssi_c = %d(%%), rssi_d = %d(%%)\n",
					podmpriv->rssi_a, podmpriv->rssi_b, podmpriv->rssi_c, podmpriv->rssi_d);
			else
				_RTW_PRINT_SEL(sel, " rssi_a = %d(%%), rssi_b = %d(%%)\n", podmpriv->rssi_a, podmpriv->rssi_b);
#ifdef DBG_RX_SIGNAL_DISPLAY_RAW_DATA
			rtw_dump_raw_rssi_info(Adapter, sel);
#endif
		}
	}
		break;
	case HAL_ODM_RX_Dframe_INFO: {
		void *sel;

		sel = pValue1;

		/*_RTW_PRINT_SEL(sel , "HAL_ODM_RX_Dframe_INFO\n");*/
#ifdef DBG_RX_DFRAME_RAW_DATA
		rtw_dump_rx_dframe_info(Adapter, sel);
#endif
	}
		break;

#ifdef CONFIG_ANTENNA_DIVERSITY
	case HAL_ODM_ANTDIV_SELECT: {
		u8	antenna = (*(u8 *)pValue1);
		HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(Adapter);
		/*switch antenna*/
		odm_update_rx_idle_ant(&pHalData->odmpriv, antenna);
		/*RTW_INFO("==> HAL_ODM_ANTDIV_SELECT, Ant_(%s)\n", (antenna == MAIN_ANT) ? "MAIN_ANT" : "AUX_ANT");*/

	}
		break;
#endif

	default:
		break;
	}
}

void GetHalODMVar(
	PADAPTER				Adapter,
	HAL_ODM_VARIABLE		eVariable,
	void						*pValue1,
	void						*pValue2)
{
	struct dm_struct *podmpriv = adapter_to_phydm(Adapter);

	switch (eVariable) {
#ifdef CONFIG_ANTENNA_DIVERSITY
	case HAL_ODM_ANTDIV_SELECT: {
		struct phydm_fat_struct	*pDM_FatTable = &podmpriv->dm_fat_table;
		*((u8 *)pValue1) = pDM_FatTable->rx_idle_ant;
	}
		break;
#endif
	case HAL_ODM_INITIAL_GAIN:
		*((u8 *)pValue1) = rtw_phydm_get_cur_igi(Adapter);
		break;
	default:
		break;
	}
}

#ifdef RTW_HALMAC
#include "../hal_halmac.h"
#endif

enum hal_status
rtw_phydm_fw_iqk(
	struct dm_struct	*p_dm_odm,
	u8 clear,
	u8 segment
)
{
	#ifdef RTW_HALMAC
	struct _ADAPTER *adapter = p_dm_odm->adapter;

	if (rtw_halmac_iqk(adapter_to_dvobj(adapter), clear, segment) == 0)
		return HAL_STATUS_SUCCESS;
	#endif
	return HAL_STATUS_FAILURE;
}

enum hal_status
rtw_phydm_cfg_phy_para(
	struct dm_struct	*p_dm_odm,
	enum phydm_halmac_param config_type,
	u32 offset,
	u32 data,
	u32 mask,
	enum rf_path e_rf_path,
	u32 delay_time)
{
	#ifdef RTW_HALMAC
	struct _ADAPTER *adapter = p_dm_odm->adapter;
	struct rtw_phy_parameter para;

	switch (config_type) {
	case PHYDM_HALMAC_CMD_MAC_W8:
		para.cmd = 0; /* MAC register */
		para.data.mac.offset = offset;
		para.data.mac.value = data;
		para.data.mac.msk = mask;
		para.data.mac.msk_en = (mask) ? 1 : 0;
		para.data.mac.size = 1;
	break;
	case PHYDM_HALMAC_CMD_MAC_W16:
		para.cmd = 0; /* MAC register */
		para.data.mac.offset = offset;
		para.data.mac.value = data;
		para.data.mac.msk = mask;
		para.data.mac.msk_en = (mask) ? 1 : 0;
		para.data.mac.size = 2;
	break;
	case PHYDM_HALMAC_CMD_MAC_W32:
		para.cmd = 0; /* MAC register */
		para.data.mac.offset = offset;
		para.data.mac.value = data;
		para.data.mac.msk = mask;
		para.data.mac.msk_en = (mask) ? 1 : 0;
		para.data.mac.size = 4;
	break;
	case PHYDM_HALMAC_CMD_BB_W8:
		para.cmd = 1; /* BB register */
		para.data.bb.offset = offset;
		para.data.bb.value = data;
		para.data.bb.msk = mask;
		para.data.bb.msk_en = (mask) ? 1 : 0;
		para.data.bb.size = 1;
	break;
	case PHYDM_HALMAC_CMD_BB_W16:
		para.cmd = 1; /* BB register */
		para.data.bb.offset = offset;
		para.data.bb.value = data;
		para.data.bb.msk = mask;
		para.data.bb.msk_en = (mask) ? 1 : 0;
		para.data.bb.size = 2;
	break;
	case PHYDM_HALMAC_CMD_BB_W32:
		para.cmd = 1; /* BB register */
		para.data.bb.offset = offset;
		para.data.bb.value = data;
		para.data.bb.msk = mask;
		para.data.bb.msk_en = (mask) ? 1 : 0;
		para.data.bb.size = 4;
	break;
	case PHYDM_HALMAC_CMD_RF_W:
		para.cmd = 2; /* RF register */
		para.data.rf.offset = offset;
		para.data.rf.value = data;
		para.data.rf.msk = mask;
		para.data.rf.msk_en = (mask) ? 1 : 0;
		if (e_rf_path == RF_PATH_A)
			para.data.rf.path = 0;
		else if (e_rf_path == RF_PATH_B)
			para.data.rf.path = 1;
		else if (e_rf_path == RF_PATH_C)
			para.data.rf.path = 2;
		else if (e_rf_path == RF_PATH_D)
			para.data.rf.path = 3;
		else
			para.data.rf.path = 0;
	break;
	case PHYDM_HALMAC_CMD_DELAY_US:
		para.cmd = 3; /* Delay */
		para.data.delay.unit = 0; /* microsecond */
		para.data.delay.value = delay_time;
	break;
	case PHYDM_HALMAC_CMD_DELAY_MS:
		para.cmd = 3; /* Delay */
		para.data.delay.unit = 1; /* millisecond */
		para.data.delay.value = delay_time;
	break;
	case PHYDM_HALMAC_CMD_END:
		para.cmd = 0xFF; /* End command */
	break;
	default:
		return HAL_STATUS_FAILURE;
	}

	if (rtw_halmac_cfg_phy_para(adapter_to_dvobj(adapter), &para))
		return HAL_STATUS_FAILURE;
	#endif /*RTW_HALMAC*/
	return HAL_STATUS_SUCCESS;
}


#ifdef CONFIG_LPS_LCLK_WD_TIMER
void rtw_phydm_wd_lps_lclk_hdl(_adapter *adapter)
{
	struct mlme_priv *pmlmepriv = &adapter->mlmepriv;
	PHAL_DATA_TYPE pHalData = GET_HAL_DATA(adapter);
	struct sta_priv *pstapriv = &adapter->stapriv;
	struct sta_info *psta = NULL;
	bool is_linked = _FALSE;

	if (!rtw_is_hw_init_completed(adapter))
		return;

	if (rtw_mi_check_status(adapter, MI_ASSOC))
		is_linked = _TRUE;

	if (is_linked == _FALSE)
		return;

	psta = rtw_get_stainfo(pstapriv, get_bssid(pmlmepriv));
	if (psta == NULL)
		return;

	odm_cmn_info_update(&pHalData->odmpriv, ODM_CMNINFO_LINK, is_linked);

	phydm_watchdog_lps_32k(&pHalData->odmpriv);
}

void rtw_phydm_watchdog_in_lps_lclk(_adapter *adapter)
{
	struct mlme_priv	*pmlmepriv = &adapter->mlmepriv;
	struct sta_priv *pstapriv = &adapter->stapriv;
	u8 cur_igi = 0;
	s8 min_rssi = 0;

	/*
	 * No EDCCA mode sync here: this tick runs in interrupt context
	 * (rtw_hal_dm_watchdog_in_lps()), and a sync that crosses ETSI
	 * adaptivity writes BB registers over USB, which sleeps. The
	 * dynamic-check work takes a write once the link leaves power save.
	 */
	if (!rtw_is_hw_init_completed(adapter))
		return;

	cur_igi = rtw_phydm_get_cur_igi(adapter);
	min_rssi = rtw_dm_get_min_rssi(adapter);
	/*RTW_INFO("%s "ADPT_FMT" cur_ig_value=%d, min_rssi = %d\n", __func__,  ADPT_ARG(adapter), cur_igi, min_rssi);*/

	if (min_rssi <= 0)
		return;

	if ((cur_igi > min_rssi + 5) ||
		(cur_igi < min_rssi - 5)) {
#ifdef CONFIG_LPS
		rtw_dm_in_lps_wk_cmd(adapter);
#endif
	}
}
#endif /*CONFIG_LPS_LCLK_WD_TIMER*/

void dump_sta_traffic(void *sel, _adapter *adapter, struct sta_info *psta)
{
	struct ra_sta_info *ra_info;
	u8 curr_sgi = _FALSE;
	u32 tx_tp_mbips, rx_tp_mbips, bi_tp_mbips;

	if (!psta)
		return;
	RTW_PRINT_SEL(sel, "\n");
	RTW_PRINT_SEL(sel, "====== mac_id : %d [" MAC_FMT "] ======\n",
		psta->cmn.mac_id, MAC_ARG(psta->cmn.mac_addr));

	if (is_client_associated_to_ap(psta->padapter))
		RTW_PRINT_SEL(sel, "BCN counts : %d (per-%d second), DTIM Period:%d\n",
		rtw_get_bcn_cnt(psta->padapter) / 2, 1, rtw_get_bcn_dtim_period(psta->padapter));

	ra_info = &psta->cmn.ra_info;
	curr_sgi = rtw_get_current_tx_sgi(adapter, psta);
	RTW_PRINT_SEL(sel, "tx_rate : %s(%s)  rx_rate : %s, rx_rate_bmc : %s, rssi : %d %%\n"
		, HDATA_RATE(rtw_get_current_tx_rate(adapter, psta)), (curr_sgi) ? "S" : "L"
		, HDATA_RATE((psta->curr_rx_rate & 0x7F)), HDATA_RATE((psta->curr_rx_rate_bmc & 0x7F)), psta->cmn.rssi_stat.rssi
	);

	if (0) {
		RTW_PRINT_SEL(sel, "tx_bytes:%llu(%llu - %llu)\n"
			, psta->sta_stats.tx_bytes - psta->sta_stats.last_tx_bytes
			, psta->sta_stats.tx_bytes, psta->sta_stats.last_tx_bytes
		);
		RTW_PRINT_SEL(sel, "rx_uc_bytes:%llu(%llu - %llu)\n"
			, sta_rx_uc_bytes(psta) - sta_last_rx_uc_bytes(psta)
			, sta_rx_uc_bytes(psta), sta_last_rx_uc_bytes(psta)
		);
		RTW_PRINT_SEL(sel, "rx_mc_bytes:%llu(%llu - %llu)\n"
			, psta->sta_stats.rx_mc_bytes - psta->sta_stats.last_rx_mc_bytes
			, psta->sta_stats.rx_mc_bytes, psta->sta_stats.last_rx_mc_bytes
		);
		RTW_PRINT_SEL(sel, "rx_bc_bytes:%llu(%llu - %llu)\n"
			, psta->sta_stats.rx_bc_bytes - psta->sta_stats.last_rx_bc_bytes
			, psta->sta_stats.rx_bc_bytes, psta->sta_stats.last_rx_bc_bytes
		);
	}

	_RTW_PRINT_SEL(sel, "RTW: [TP] ");
	tx_tp_mbips = psta->sta_stats.tx_tp_kbits >> 10;
	rx_tp_mbips = psta->sta_stats.rx_tp_kbits >> 10;
	bi_tp_mbips = tx_tp_mbips + rx_tp_mbips;

	if (tx_tp_mbips)
		_RTW_PRINT_SEL(sel, "Tx : %d(Mbps) ", tx_tp_mbips);
	else
		_RTW_PRINT_SEL(sel, "Tx : %d(Kbps) ", psta->sta_stats.tx_tp_kbits);

	if (rx_tp_mbips)
		_RTW_PRINT_SEL(sel, "Rx : %d(Mbps) ", rx_tp_mbips);
	else
		_RTW_PRINT_SEL(sel, "Rx : %d(Kbps) ", psta->sta_stats.rx_tp_kbits);

	if (bi_tp_mbips)
		_RTW_PRINT_SEL(sel, "Total : %d(Mbps)\n", bi_tp_mbips);
	else
		_RTW_PRINT_SEL(sel, "Total : %d(Kbps)\n", psta->sta_stats.tx_tp_kbits + psta->sta_stats.rx_tp_kbits);


	_RTW_PRINT_SEL(sel, "RTW: [Smooth TP] ");
	tx_tp_mbips = psta->sta_stats.smooth_tx_tp_kbits >> 10;
	rx_tp_mbips = psta->sta_stats.smooth_rx_tp_kbits >> 10;
	bi_tp_mbips = tx_tp_mbips + rx_tp_mbips;
	if (tx_tp_mbips)
		_RTW_PRINT_SEL(sel, "Tx : %d(Mbps) ", tx_tp_mbips);
	else
		_RTW_PRINT_SEL(sel, "Tx : %d(Kbps) ", psta->sta_stats.smooth_tx_tp_kbits);

	if (rx_tp_mbips)
		_RTW_PRINT_SEL(sel, "Rx : %d(Mbps) ", rx_tp_mbips);
	else
		_RTW_PRINT_SEL(sel, "Rx : %d(Kbps) ", psta->sta_stats.smooth_rx_tp_kbits);

	if (bi_tp_mbips)
		_RTW_PRINT_SEL(sel, "Total : %d(Mbps)\n", bi_tp_mbips);
	else
		_RTW_PRINT_SEL(sel, "Total : %d(Kbps)\n", psta->sta_stats.smooth_tx_tp_kbits + psta->sta_stats.rx_tp_kbits);

	#if 0
	RTW_PRINT_SEL(sel, "Moving-AVG TP {Tx,Rx,Total} = { %d , %d , %d } Mbps\n\n",
		(psta->cmn.tx_moving_average_tp << 3), (psta->cmn.rx_moving_average_tp << 3),
		(psta->cmn.tx_moving_average_tp + psta->cmn.rx_moving_average_tp) << 3);
	#endif
}

void dump_sta_info(void *sel, struct sta_info *psta)
{
	struct ra_sta_info *ra_info;
	u8 curr_tx_sgi = _FALSE;
	u8 curr_tx_rate = 0;

	if (!psta)
		return;

	ra_info = &psta->cmn.ra_info;

	RTW_PRINT_SEL(sel, "============ STA [" MAC_FMT "]  ===================\n",
		MAC_ARG(psta->cmn.mac_addr));
	RTW_PRINT_SEL(sel, "mac_id : %d\n", psta->cmn.mac_id);
	RTW_PRINT_SEL(sel, "wireless_mode : 0x%02x\n", psta->wireless_mode);
	RTW_PRINT_SEL(sel, "mimo_type : %d\n", psta->cmn.mimo_type);
	RTW_PRINT_SEL(sel, "static smps : %s\n", (psta->cmn.sm_ps == SM_PS_STATIC) ? "Y" : "N");
	RTW_PRINT_SEL(sel, "bw_mode : %s, ra_bw_mode : %s\n",
			ch_width_str(psta->cmn.bw_mode), ch_width_str(ra_info->ra_bw_mode));
	RTW_PRINT_SEL(sel, "rate_id : %d\n", ra_info->rate_id);
	RTW_PRINT_SEL(sel, "rssi : %d (%%), rssi_level : %d\n", psta->cmn.rssi_stat.rssi, ra_info->rssi_level);
	RTW_PRINT_SEL(sel, "is_support_sgi : %s, is_vht_enable : %s\n",
			(ra_info->is_support_sgi) ? "Y" : "N", (ra_info->is_vht_enable) ? "Y" : "N");
	RTW_PRINT_SEL(sel, "disable_ra : %s, disable_pt : %s\n",
				(ra_info->disable_ra) ? "Y" : "N", (ra_info->disable_pt) ? "Y" : "N");
	RTW_PRINT_SEL(sel, "is_noisy : %s\n", (ra_info->is_noisy) ? "Y" : "N");
	RTW_PRINT_SEL(sel, "txrx_state : %d\n", ra_info->txrx_state);/*0: uplink, 1:downlink, 2:bi-direction*/

	curr_tx_sgi = rtw_get_current_tx_sgi(psta->padapter, psta);
	curr_tx_rate = rtw_get_current_tx_rate(psta->padapter, psta);
	RTW_PRINT_SEL(sel, "curr_tx_rate : %s (%s)\n",
			HDATA_RATE(curr_tx_rate), (curr_tx_sgi) ? "S" : "L");
	RTW_PRINT_SEL(sel, "curr_tx_bw : %s\n", ch_width_str(ra_info->curr_tx_bw));
	RTW_PRINT_SEL(sel, "curr_retry_ratio : %d\n", ra_info->curr_retry_ratio);
	RTW_PRINT_SEL(sel, "ra_mask : 0x%016llx\n", ra_info->ramask);
}

void rtw_phydm_ra_registed(_adapter *adapter, struct sta_info *psta)
{
	HAL_DATA_TYPE *hal_data = GET_HAL_DATA(adapter);

	if (psta == NULL) {
		RTW_ERR(FUNC_ADPT_FMT" sta is NULL\n", FUNC_ADPT_ARG(adapter));
		rtw_warn_on(1);
		return;
	}

	/*
	 * phydm reads its row of the station by the id. An entry without an
	 * id of its own carries macid_ctl->num (rtw_alloc_macid()), the row
	 * behind the last one: it has no row and no rate to register.
	 */
	if (psta->cmn.mac_id >= ODM_ASSOCIATE_ENTRY_NUM)
		return;

	/* none of the peer's frames measured yet: phydm starts it at level 1, not by its signal */
	if (!rtw_rssi_known(psta->cmn.rssi_stat.rssi))
		ATOMIC_INC(&hal_data->ra_reg_rssi_unknown);
	phydm_ra_registed(&hal_data->odmpriv, psta->cmn.mac_id, psta->cmn.rssi_stat.rssi);
	dump_sta_info(RTW_DBGDUMP, psta);
}

/*
 * The user's transmit rate mask of an interface (cfg80211_rtw_set_bitrate_mask(),
 * include/rtw_ra_mask.h). phydm asks for it for every rate mask it sends the
 * firmware: at a peer's registration and in its own tick
 * (phydm_get_bb_mod_ra_mask(), phydm_ra_h2c()). The band is the one the
 * interface operates on, the layout the one rtw_hal_update_sta_rate_mask()
 * built the peer's mask in. One lock for every interface: the mask is copied
 * whole, never read half written.
 */
static DEFINE_SPINLOCK(rtw_user_ra_mask_lock);

static void rtw_phydm_get_user_ra_mask(_adapter *adapter, struct rtw_ra_user_mask *m)
{
	spin_lock_bh(&rtw_user_ra_mask_lock);
	*m = adapter->user_ra_mask;
	spin_unlock_bh(&rtw_user_ra_mask_lock);
}

static int rtw_phydm_user_ra_band(_adapter *adapter)
{
	return rtw_get_oper_ch(adapter) > 14 ? 1 : 0;
}

static int rtw_phydm_sta_ra_vht(struct sta_info *psta)
{
#ifdef CONFIG_80211AC_VHT
	return psta->vhtpriv.vht_option ? 1 : 0;
#else
	return 0;
#endif
}

/* STA's mask MASK, cut by the user's mask of its interface */
u64 rtw_phydm_user_ra_mask(struct cmn_sta_info *sta, u64 mask)
{
	struct sta_info *psta = container_of(sta, struct sta_info, cmn);
	_adapter *adapter = READ_ONCE(psta->padapter);
	struct rtw_ra_user_mask m;

	/* phydm's tick takes no lock of the station table: an entry handed out again has no adapter yet */
	if (!adapter)
		return mask;
	rtw_phydm_get_user_ra_mask(adapter, &m);
	return rtw_ra_mask_user_and(&m, rtw_phydm_user_ra_band(adapter), rtw_phydm_sta_ra_vht(psta), mask);
}

/* whether the short guard interval STA supports (SGI) may go to it */
u8 rtw_phydm_user_ra_sgi(struct cmn_sta_info *sta, u8 sgi)
{
	struct sta_info *psta = container_of(sta, struct sta_info, cmn);
	_adapter *adapter = READ_ONCE(psta->padapter);
	struct rtw_ra_user_mask m;

	if (!adapter)
		return sgi;
	rtw_phydm_get_user_ra_mask(adapter, &m);
	return rtw_ra_mask_user_sgi(&m, rtw_phydm_user_ra_band(adapter), sgi) ? 1 : 0;
}

/*
 * Of the type rtw_run_in_thread_cmd() calls through (kCFI). In the command
 * thread, where phydm's tick walks the same table: every peer of the
 * interface that has a rate mask in the firmware gets it again, cut by the
 * user's mask now in force. An entry with no rate mask yet (one hooked
 * active before its association set it up) has none in the firmware: it is
 * registered at its association, as every peer is. A hold of the rate mask (rtw_phydm_hold ra=hold)
 * stops only phydm's tick: what the user asked for is still sent.
 */
static void rtw_phydm_user_ra_mask_hdl(void *ctx)
{
	_adapter *adapter = ctx;
	struct dm_struct *dm = adapter_to_phydm(adapter);
	struct cmn_sta_info *sta;
	struct sta_info *psta;
	int i;

	for (i = 0; i < ODM_ASSOCIATE_ENTRY_NUM; i++) {
		sta = dm->phydm_sta_info[i];
		if (!is_sta_active(sta) || sta->ra_info.disable_ra || !sta->ra_info.ramask)
			continue;
		psta = container_of(sta, struct sta_info, cmn);
		if (psta->padapter != adapter)
			continue;
		rtw_phydm_ra_registed(adapter, psta);
	}
}

/*
 * Put M in force for ADAPTER's peers: kept for every mask phydm sends from
 * now on, and sent again to the peers it has now. _FAIL, with the mask that
 * was in force kept, when that cannot be queued with the hardware up; with
 * the hardware down there is no peer, and the mask is kept for the ones to
 * come.
 */
u8 rtw_phydm_set_user_ra_mask(_adapter *adapter, const struct rtw_ra_user_mask *m)
{
	struct rtw_ra_user_mask was;

	spin_lock_bh(&rtw_user_ra_mask_lock);
	was = adapter->user_ra_mask;
	adapter->user_ra_mask = *m;
	spin_unlock_bh(&rtw_user_ra_mask_lock);

	if (rtw_run_in_thread_cmd(adapter, rtw_phydm_user_ra_mask_hdl, adapter) == _SUCCESS
	    || !rtw_is_hw_init_completed(adapter))
		return _SUCCESS;

	spin_lock_bh(&rtw_user_ra_mask_lock);
	adapter->user_ra_mask = was;
	spin_unlock_bh(&rtw_user_ra_mask_lock);
	return _FAIL;
}

static void init_phydm_info(_adapter *adapter)
{
	PHAL_DATA_TYPE	hal_data = GET_HAL_DATA(adapter);
	struct dm_struct *phydm = &(hal_data->odmpriv);

	odm_cmn_info_init(phydm, ODM_CMNINFO_FW_VER, hal_data->firmware_version);
	odm_cmn_info_init(phydm, ODM_CMNINFO_FW_SUB_VER, hal_data->firmware_sub_version);
}

#ifdef CONFIG_CTRL_TXSS_BY_TP
void rtw_phydm_trx_cfg(_adapter *adapter, bool tx_1ss)
{
	HAL_DATA_TYPE *hal_data = GET_HAL_DATA(adapter);
	enum bb_path txpath = BB_PATH_AB;
	enum bb_path rxpath = BB_PATH_AB;
	/*is_2tx = _FALSE for 8822B, or BB_PATH_AUTO for PATH_DIVERSITY for 8822B*/
	enum bb_path txpath_1ss = BB_PATH_A;

	rtw_hal_get_trx_path(adapter_to_dvobj(adapter), NULL, &txpath, &rxpath);
	txpath = (tx_1ss) ? BB_PATH_A : txpath;

	if (phydm_api_trx_mode(adapter_to_phydm(adapter), txpath, rxpath, txpath_1ss) == FALSE)
		RTW_ERR("%s failed\n", __func__);
}
#endif


/*
* trx_mode init - 8822B / 8822C / 8192F
* 1ssNTx - 8192E / 8812A / 8822B / 8822C / 8192F
* Path-diversity - 8822B / 8822C / 8192F
* PHYDM API - phydm_api_trx_mode
*/
static u8 rtw_phydm_config_trx_path(_adapter *adapter)
{
	HAL_DATA_TYPE *hal_data = GET_HAL_DATA(adapter);
	enum bb_path txpath;
	enum bb_path rxpath;
	int i;
	u8 rst = _FAIL;

	rtw_hal_get_trx_path(adapter_to_dvobj(adapter), NULL, &txpath, &rxpath);
	if (!txpath) {
		RTW_ERR("%s tx_path_bmp is empty\n", __func__);
		rtw_warn_on(1);
		goto exit;
	}
	if (!rxpath) {
		RTW_ERR("%s rx_path_bmp is empty\n", __func__);
		rtw_warn_on(1);
		goto exit;
	}

	tx_path_nss_set_default(hal_data->txpath_nss, hal_data->txpath_num_nss
		, GET_HAL_TX_PATH_BMP(adapter));

#if defined(CONFIG_RTL8192F) || defined(CONFIG_RTL8822B) ||defined(CONFIG_RTL8822C)
{
	enum bb_path txpath_1ss;

	if (txpath == BB_PATH_AB) {
		switch (hal_data->max_tx_cnt) {
		case 2:
			#ifdef CONFIG_RTW_TX_NPATH_EN
			if (adapter->registrypriv.tx_npath == 1)
				txpath_1ss = BB_PATH_AB;
			else
			#endif
			#ifdef CONFIG_RTW_PATH_DIV
			if (adapter->registrypriv.path_div == 1) /* path diversity, support 2sts TX */
				txpath_1ss = BB_PATH_AUTO;
			else
			#endif
				txpath_1ss = BB_PATH_A;
			break;
		case 1:
			#ifdef CONFIG_RTW_PATH_DIV
			if (adapter->registrypriv.path_div == 1) /* path diversity, no support 2sts TX */
				txpath = txpath_1ss = BB_PATH_AUTO;
			else
			#endif
				txpath = txpath_1ss = BB_PATH_A;
			break;
		default:
			RTW_ERR("%s invalid max_tx_cnt:%u\n", __func__
				, hal_data->max_tx_cnt);
			rtw_warn_on(1);
			goto exit;
		}
	} else
		txpath_1ss = txpath;

	if (phydm_api_trx_mode(adapter_to_phydm(adapter), txpath, rxpath, txpath_1ss) == FALSE) {
		RTW_ERR("%s txpath=0x%x, rxpath=0x%x, txpath_1ss=0x%x fail\n", __func__
			, txpath, rxpath, txpath_1ss);
		rtw_warn_on(1);
		goto exit;
	}

	if (hal_data->txpath_nss[0] != txpath_1ss) {
		hal_data->txpath_nss[0] = txpath_1ss;
		if (txpath_1ss == BB_PATH_AUTO)
			hal_data->txpath_num_nss[0] = 1;
		else {
			hal_data->txpath_num_nss[0] = 0;
			for (i = 0; i < RF_PATH_MAX; i++) {
				if (txpath_1ss & BIT(i))
					hal_data->txpath_num_nss[0]++;
			}
		}
	}
}
#elif defined(CONFIG_RTL8814B)
{
	if (config_phydm_trx_mode_8814b(adapter_to_phydm(adapter), txpath, rxpath) == FALSE) {
		RTW_ERR("%s txpath=0x%x, rxpath=0x%x fail\n", __func__
			, txpath, rxpath);
		rtw_warn_on(1);
		goto exit;
	}

	/* 8814B is always full-TX */
	tx_path_nss_set_full_tx(hal_data->txpath_nss, hal_data->txpath_num_nss, txpath);
}
#elif defined(CONFIG_RTL8812A) || defined(CONFIG_RTL8192E)
{
	#ifdef CONFIG_RTW_TX_NPATH_EN
	if (adapter->registrypriv.tx_npath == 1) {
		phydm_tx_2path(adapter_to_phydm(adapter));
		tx_path_nss_set_full_tx(hal_data->txpath_nss, hal_data->txpath_num_nss, txpath);
	}
	#endif
}
#endif

	hal_data->txpath = txpath;
	hal_data->rxpath = rxpath;
	dump_hal_runtime_trx_mode(RTW_DBGDUMP, adapter);
	rst = _SUCCESS;

exit:
	return rst;
}

void rtw_phydm_init(_adapter *adapter)
{
	PHAL_DATA_TYPE	hal_data = GET_HAL_DATA(adapter);
	struct dm_struct	*phydm = &(hal_data->odmpriv);

	rtw_phydm_config_trx_path(adapter);
	init_phydm_info(adapter);
	odm_dm_init(phydm);
	/* the values start at phydm's zeroes; tick, stamp and period carry over, inits counts up (rtw_phydm_tele.h) */
	rtw_phydm_tele_reset(&hal_data->phydm_tele);
	/* the init wrote its own values over the held ones */
	rtw_phydm_hold_init(adapter);
#ifdef CONFIG_CUSTOMER01_SMART_ANTENNA
	phydm_pathb_q_matrix_rotate_en(phydm);
#endif
}

bool rtw_phydm_set_crystal_cap(_adapter *adapter, u8 crystal_cap)
{
	PHAL_DATA_TYPE	hal_data = GET_HAL_DATA(adapter);
	struct dm_struct	*phydm = &(hal_data->odmpriv);

	return phydm_set_crystal_cap_reg(phydm, crystal_cap);
}

#ifdef CONFIG_LPS_PG
/*
static void _lps_pg_state_update(_adapter *adapter)
{
	u8	is_in_lpspg = _FALSE;
	struct pwrctrl_priv *pwrpriv = adapter_to_pwrctl(adapter);
	PHAL_DATA_TYPE	pHalData = GET_HAL_DATA(adapter);
	struct mlme_priv *pmlmepriv = &adapter->mlmepriv;
	struct sta_priv *pstapriv = &adapter->stapriv;
	struct sta_info *psta = NULL;

	if ((pwrpriv->lps_level == LPS_PG) && (pwrpriv->pwr_mode != PS_MODE_ACTIVE) && (pwrpriv->rpwm <= PS_STATE_S2))
		is_in_lpspg = _TRUE;
	psta = rtw_get_stainfo(pstapriv, get_bssid(pmlmepriv));

	if (psta)
		psta->cmn.ra_info.disable_ra = (is_in_lpspg) ? _TRUE : _FALSE;
}
*/
void rtw_phydm_lps_pg_hdl(_adapter *adapter, struct sta_info *sta, bool in_lpspg)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);
	/*u8 rate_id;*/

	if(sta == NULL) {
		RTW_ERR("%s sta is null\n", __func__);
		rtw_warn_on(1);
		return;
	}

	if (in_lpspg) {
		sta->cmn.ra_info.disable_ra = _TRUE;
		sta->cmn.ra_info.disable_pt = _TRUE;
		/*TODO : DRV fix tx rate*/
		/*rate_id = phydm_get_rate_from_rssi_lv(phydm, sta->cmn.mac_id);*/
	} else {
		sta->cmn.ra_info.disable_ra = _FALSE;
		sta->cmn.ra_info.disable_pt = _FALSE;
	}

	rtw_phydm_ra_registed(adapter, sta);
}
#endif

/*#define DBG_PHYDM_STATE_CHK*/


static u8 _rtw_phydm_rfk_condition_check(_adapter *adapter, u8 is_scaning, u8 ifs_linked)
{
	u8 rfk_allowed = _TRUE;

	#ifdef CONFIG_SKIP_RFK_IN_DM
	rfk_allowed = _FALSE;
	if (0)
		RTW_ERR("[RFK-CHK] RF-K not allowed due to CONFIG_SKIP_RFK_IN_DM\n");
	return rfk_allowed;
	#endif

	#ifdef CONFIG_MCC_MODE
	/*not in MCC State*/
	if (MCC_EN(adapter) &&
		rtw_hal_check_mcc_status(adapter, MCC_STATUS_DOING_MCC)) {
		rfk_allowed = _FALSE;
		if (0)
			RTW_INFO("[RFK-CHK] RF-K not allowed due to doing MCC\n");
		return rfk_allowed;
	}
	#endif

	#if defined(CONFIG_TDLS) && defined(CONFIG_TDLS_CH_SW)

	#endif

	if (ifs_linked) {
		if (is_scaning) {
			rfk_allowed = _FALSE;
			RTW_DBG("[RFK-CHK] RF-K not allowed due to ifaces under site-survey\n");
		}
		else {
			rfk_allowed = rtw_mi_stayin_union_ch_chk(adapter) ? _TRUE : _FALSE;
			if (rfk_allowed == _FALSE)
				RTW_ERR("[RFK-CHK] RF-K not allowed due to ld_iface not stayin union ch\n");
		}
	}

	return rfk_allowed;
}

#if ((RTL8822B_SUPPORT == 1) || (RTL8821C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1) || (RTL8822C_SUPPORT == 1))
static u8 _rtw_phydm_iqk_segment_chk(_adapter *adapter, u8 ifs_linked)
{
	u8 iqk_sgt = _FALSE;

#if 0
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	if (ifs_linked && (dvobj->traffic_stat.cur_tx_tp > 2 || dvobj->traffic_stat.cur_rx_tp > 2))
		rst = _TRUE;
#else
	if (ifs_linked)
		iqk_sgt = _TRUE;
#endif
	return iqk_sgt;
}
#endif

/*check the tx low rate while unlinked to any AP;for pwr tracking */
static u8 _rtw_phydm_pwr_tracking_rate_check(_adapter *adapter)
{
	int i;
	_adapter *iface;
	u8		if_tx_rate = 0xFF;
	u8		tx_rate = 0xFF;
	struct mlme_ext_priv	*pmlmeext = NULL;
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);

	for (i = 0; i < dvobj->iface_nums; i++) {
		iface = dvobj->padapters[i];
		pmlmeext = &(iface->mlmeextpriv);
		if ((iface) && rtw_is_adapter_up(iface)) {
#ifdef CONFIG_P2P
			if (!rtw_p2p_chk_role(&(iface)->wdinfo, P2P_ROLE_DISABLE))
				if_tx_rate = IEEE80211_OFDM_RATE_6MB;
			else
#endif
				if_tx_rate = pmlmeext->tx_rate;
			if(if_tx_rate < tx_rate)
				tx_rate = if_tx_rate;

			RTW_DBG("%s i=%d tx_rate =0x%x\n", __func__, i, if_tx_rate);
		}
	}
	RTW_DBG("%s tx_low_rate (unlinked to any AP)=0x%x\n", __func__, tx_rate);
	return tx_rate;
}

#ifdef CONFIG_DYNAMIC_SOML
void rtw_dyn_soml_byte_update(_adapter *adapter, u8 data_rate, u32 size)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);

	phydm_soml_bytes_acq(phydm, data_rate, size);
}

void rtw_dyn_soml_para_set(_adapter *adapter, u8 train_num, u8 intvl,
			u8 period, u8 delay)
{
	struct dm_struct *phydm = adapter_to_phydm(adapter);

	phydm_adaptive_soml_para_set(phydm, train_num, intvl, period, delay);
	RTW_INFO("%s.\n", __func__);
}

void rtw_dyn_soml_config(_adapter *adapter)
{
	RTW_INFO("%s.\n", __func__);

	if (adapter->registrypriv.dyn_soml_en == 1) {
		/* Must after phydm_adaptive_soml_init() */
		rtw_hal_set_hwreg(adapter , HW_VAR_SET_SOML_PARAM , NULL);
		RTW_INFO("dyn_soml_en = 1\n");
	} else {
		if (adapter->registrypriv.dyn_soml_en == 2) {
			rtw_dyn_soml_para_set(adapter,
				adapter->registrypriv.dyn_soml_train_num,
				adapter->registrypriv.dyn_soml_interval,
				adapter->registrypriv.dyn_soml_period,
				adapter->registrypriv.dyn_soml_delay);
			RTW_INFO("dyn_soml_en = 2\n");
			RTW_INFO("dyn_soml_en, param = %d, %d, %d, %d\n",
				adapter->registrypriv.dyn_soml_train_num,
				adapter->registrypriv.dyn_soml_interval,
				adapter->registrypriv.dyn_soml_period,
				adapter->registrypriv.dyn_soml_delay);
		} else if (adapter->registrypriv.dyn_soml_en == 0) {
			RTW_INFO("dyn_soml_en = 0\n");
		} else
			RTW_ERR("%s, wrong setting: dyn_soml_en = %d\n", __func__,
				adapter->registrypriv.dyn_soml_en);
	}
}
#endif

void rtw_phydm_set_rrsr(_adapter *adapter, u32 rrsr_value, bool write_rrsr)
{

	struct dm_struct *phydm = adapter_to_phydm(adapter);

	odm_cmn_info_update(phydm, ODM_CMNINFO_RRSR_VAL, rrsr_value);
	if(write_rrsr)
		phydm_rrsr_set_register(phydm, rrsr_value);
}
void rtw_phydm_read_efuse(_adapter *adapter)
{
	PHAL_DATA_TYPE hal_data = GET_HAL_DATA(adapter);
	struct dm_struct *phydm = &(hal_data->odmpriv);

	/*PHYDM API - thermal trim*/
	phydm_get_thermal_trim_offset(phydm);
	/*PHYDM API - power trim*/
	phydm_get_power_trim_offset(phydm);
}

#ifdef CONFIG_LPS_PWR_TRACKING
void rtw_phydm_pwr_tracking_directly(_adapter *adapter)
{
	PHAL_DATA_TYPE hal_data = GET_HAL_DATA(adapter);
	u8 rfk_forbidden = _TRUE;
	u8 is_linked = _FALSE;

	if (rtw_mi_check_status(adapter, MI_ASSOC))
		is_linked = _TRUE;

	rfk_forbidden = (_rtw_phydm_rfk_condition_check(adapter, hal_data->bScanInProcess, is_linked) == _TRUE) ? _FALSE : _TRUE;
	halrf_cmn_info_set(&hal_data->odmpriv, HALRF_CMNINFO_RFK_FORBIDDEN, rfk_forbidden);

	odm_txpowertracking_direct_ce(&hal_data->odmpriv);
}
#endif

/*
 * The gain control drops to its floor when a watchdog period brought too few
 * beacons of our AP. How many are too few depends on how many are due: tell
 * it the count for the beacon interval of the AP we are a station of.
 * Without such a link the count does not matter (the rule needs one).
 * rtw_dig_bcn_loss_pct is read on every run, so writing the parameter takes
 * effect within one watchdog period.
 */
static void rtw_phydm_dig_bcn_loss_update(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	_adapter *iface;
	u16 bcn_interval = 0;
	int i;

	for (i = 0; i < dvobj->iface_nums; i++) {
		iface = dvobj->padapters[i];
		if (iface && is_client_associated_to_ap(iface) == _TRUE) {
			bcn_interval = iface->mlmeextpriv.mlmext_info.bcn_interval;
			break;
		}
	}

	phydm_dig_set_bcn_loss_th(adapter_to_phydm(adapter),
		rtw_dig_bcn_loss_th(bcn_interval, rtw_dig_bcn_loss_pct));
}

void rtw_phydm_watchdog(_adapter *adapter, bool in_lps)
{
	u8	bLinked = _FALSE;
	u8	bsta_state = _FALSE;
	u8	bBtDisabled = _TRUE;
	u8	rfk_forbidden = _FALSE;
	#if ((RTL8822B_SUPPORT == 1) || (RTL8821C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1) || (RTL8822C_SUPPORT == 1))
	u8	segment_iqk = _FALSE;
	#endif
	u8	tx_unlinked_low_rate = 0xFF;
	PHAL_DATA_TYPE	pHalData = GET_HAL_DATA(adapter);

	rtw_edcca_mode_sync(adapter);

	if (!rtw_is_hw_init_completed(adapter)) {
		RTW_DBG("%s skip due to hw_init_completed == FALSE\n", __func__);
		return;
	}
	if (rtw_mi_check_fwstate(adapter, _FW_UNDER_SURVEY))
		pHalData->bScanInProcess = _TRUE;
	else
		pHalData->bScanInProcess = _FALSE;

	if (rtw_mi_check_status(adapter, MI_ASSOC)) {
		bLinked = _TRUE;
		if (rtw_mi_check_status(adapter, MI_STA_LINKED))
		bsta_state = _TRUE;
	}

	odm_cmn_info_update(&pHalData->odmpriv, ODM_CMNINFO_LINK, bLinked);
	odm_cmn_info_update(&pHalData->odmpriv, ODM_CMNINFO_STATION_STATE, bsta_state);

	#ifdef CONFIG_BT_COEXIST
	bBtDisabled = rtw_btcoex_IsBtDisabled(adapter);
	odm_cmn_info_update(&pHalData->odmpriv, ODM_CMNINFO_BT_ENABLED,
				(bBtDisabled == _TRUE) ? _FALSE : _TRUE);
	#else
	odm_cmn_info_update(&pHalData->odmpriv, ODM_CMNINFO_BT_ENABLED, _FALSE);
	#endif /* CONFIG_BT_COEXIST */

	rfk_forbidden = (_rtw_phydm_rfk_condition_check(adapter, pHalData->bScanInProcess, bLinked) == _TRUE) ? _FALSE : _TRUE;
	halrf_cmn_info_set(&pHalData->odmpriv, HALRF_CMNINFO_RFK_FORBIDDEN, rfk_forbidden);

	#if ((RTL8822B_SUPPORT == 1) || (RTL8821C_SUPPORT == 1) || (RTL8814B_SUPPORT == 1) || (RTL8822C_SUPPORT == 1))
	segment_iqk = _rtw_phydm_iqk_segment_chk(adapter, bLinked);
	halrf_cmn_info_set(&pHalData->odmpriv, HALRF_CMNINFO_IQK_SEGMENT, segment_iqk);
	#endif
	#ifdef DBG_PHYDM_STATE_CHK
	RTW_INFO("%s rfk_forbidden = %s, segment_iqk = %s\n",
			__func__, (rfk_forbidden) ? "Y" : "N", (segment_iqk) ? "Y" : "N");
	#endif

	if (bLinked == _FALSE) {
		tx_unlinked_low_rate = _rtw_phydm_pwr_tracking_rate_check(adapter);
		halrf_cmn_info_set(&pHalData->odmpriv, HALRF_CMNINFO_RATE_INDEX, tx_unlinked_low_rate);
	}

	/*if (!rtw_mi_stayin_union_band_chk(adapter)) {
		#ifdef DBG_PHYDM_STATE_CHK
		RTW_ERR("Not stay in union band, skip phydm\n");
		#endif
		goto _exit;
	}*/

	#ifdef CONFIG_TDMADIG
	rtw_phydm_tdmadig(adapter, TDMADIG_NON_INIT);
	#endif/*CONFIG_TDMADIG*/

	rtw_phydm_dig_bcn_loss_update(adapter);

	rtw_phydm_hold_sync(adapter);

	if (in_lps)
		phydm_watchdog_lps(&pHalData->odmpriv);
	else
		phydm_watchdog(&pHalData->odmpriv);

	/* the tick is over: one copy of what phydm computed, for readers (rtw_phydm_tele.h) */
	rtw_phydm_tele_fill(&pHalData->phydm_tele, &pHalData->odmpriv);

	#ifdef CONFIG_RTW_ACS
	rtw_acs_update_current_info(adapter);
	#endif

	return;
}

