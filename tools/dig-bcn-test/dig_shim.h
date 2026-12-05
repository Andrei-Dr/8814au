/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the functions of dig_extract.h need from the driver: the fields they
 * read and write, nothing else. The Makefile checks the constants against
 * hal/phydm/phydm_dig.h.
 */
#ifndef __DIG_SHIM_H__
#define __DIG_SHIM_H__

typedef int boolean;
#define _TRUE	1

#define ODM_WIN			0x02
#define ODM_CE			0x04
#define DM_ODM_SUPPORT_TYPE	ODM_CE
#define RTL8812A_SUPPORT	0
#define ODM_RTL8723D		1
#define SHIM_IC			2	/* any chip but the one the rule excludes */

#define DM_DIG_FA_TH1		750
#define DM_DIG_BCN_LOSS_TH	5
#define DIG_MAX_DFS		0x28

#define PHYDM_DBG(...)		do { } while (0)

struct phydm_dig_struct {
	u8 rx_gain_range_max;
	u8 rx_gain_range_min;
	u8 dm_dig_min;
	u8 bcn_loss_th;
	u32 bcn_loss_cnt;
};

struct dm_struct {
	boolean is_linked;
	boolean first_connect;
	boolean first_disconnect;
	boolean bsta_state;
	u8 pre_rssi_min;
	u8 rssi_min;
	u32 support_ic_type;
	struct {
		u8 num_qry_beacon_pkt;
	} phy_dbg_info;
	struct phydm_dig_struct dm_dig_table;
};

/* the branch DIG takes when the beacon-loss rule does not fire */
#define SHIM_IGI_BY_FA	0x30
static unsigned int shim_by_fa_calls;

static u8 phydm_new_igi_by_fa(struct dm_struct *dm, u8 igi, u32 fa_cnt, u8 *step_size)
{
	(void)dm;
	(void)igi;
	(void)fa_cnt;
	(void)step_size;
	shim_by_fa_calls++;
	return SHIM_IGI_BY_FA;
}

/* an interface, as rtw_phydm_dig_bcn_loss_update() sees it */
#define SHIM_IFACES	3
typedef struct shim_adapter _adapter;

struct dvobj_priv {
	u8 iface_nums;
	_adapter *padapters[SHIM_IFACES];
};

struct shim_adapter {
	struct dvobj_priv *dvobj;
	struct dm_struct *phydm;
	int linked;	/* a station associated to an access point */
	struct {
		struct {
			u16 bcn_interval;
		} mlmext_info;
	} mlmeextpriv;
};

#define adapter_to_dvobj(a)		((a)->dvobj)
#define adapter_to_phydm(a)		((a)->phydm)
#define is_client_associated_to_ap(a)	((a)->linked)

/* the module parameter (os_dep/linux/os_intfs.c) */
static int rtw_dig_bcn_loss_pct = RTW_DIG_BCN_LOSS_PCT;

#endif /* __DIG_SHIM_H__ */
