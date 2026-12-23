/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What a CONFIG_CONCURRENT_MODE build adds for key_cam_mi_test (mi_test.c):
 * setkey_hdl() itself (core/rtw_mlme_ext.c), the macid of an interface's
 * broadcast station and the CAM entry it reserves (rtw_alloc_macid(),
 * rtw_macid_ctl_init(), core/rtw_wlan_util.c), and that entry's release
 * (rtw_ap_bcmc_sta_flush(), core/rtw_ap.c). Two interfaces share one CAM.
 * The rest is in cam_shim.h.
 */
#ifndef __MI_SHIM_H__
#define __MI_SHIM_H__

#include "cam_shim.h"

#define ADPT_FMT		"%s"
#define ADPT_ARG(adapter)	"wlan"
#define RTW_ERR(...)		t_print(__VA_ARGS__)
#define RTW_WARN(...)		t_print(__VA_ARGS__)

#define dvobj_to_macidctl(dvobj)	(&(dvobj)->macid_ctl)
#define dvobj_to_sec_camctl(dvobj)	(&(dvobj)->cam_ctl)

/* include/hal_intf.h: the registers setkey_hdl() sets (not modeled) */
enum { HW_VAR_SEC_CFG = 1, HW_VAR_SEC_DK_CFG, HW_VAR_ON_RCR_AM };
static inline void rtw_hal_set_hwreg(_adapter *adapter, int var, u8 *val)
{
	(void)adapter;
	(void)var;
	(void)val;
}

/* include/rtw_mlme_ext.h */
static inline u8 check_mlmeinfo_state(struct mlme_ext_priv *plmeext, sint state)
{
	return (plmeext->mlmext_info.state & 0x03) == (u32)state ? _TRUE : _FALSE;
}

/* include/rtw_mlme.h, told by the state the handlers read */
#define MLME_IS_STA(adapter)	(((adapter)->mlmeextpriv.mlmext_info.state & 0x03) == WIFI_FW_STATION_STATE)
#define MLME_IS_NULL(adapter)	(((adapter)->mlmeextpriv.mlmext_info.state & 0x03) == WIFI_FW_NULL_STATE)
#define MLME_IS_AP(adapter)	(((adapter)->mlmeextpriv.mlmext_info.state & 0x03) == WIFI_FW_AP_STATE)
/* a mesh point is not told by these two bits: none here */
#define MLME_IS_MESH(adapter)	((void)(adapter), 0)

/* core/rtw_wlan_util.c: the macid bitmaps, of 32 macids */
static inline bool rtw_macid_is_used(struct macid_ctl_t *macid_ctl, u8 id)
{
	return id < macid_ctl->num && (macid_ctl->used.m0 & BIT(id));
}
static inline void rtw_macid_map_set(struct macid_bmp *map, u8 id)
{
	if (id < 32)
		map->m0 |= BIT(id);
}
static inline void rtw_macid_map_clr(struct macid_bmp *map, u8 id)
{
	if (id < 32)
		map->m0 &= ~BIT(id);
}
static inline u8 rtw_macid_get_iface_bmp(struct macid_ctl_t *macid_ctl, u8 id)
{
	u8 i, bmp = 0;

	for (i = 0; i < CONFIG_IFACE_NUMBER; i++)
		if (id < 32 && (macid_ctl->if_g[i].m0 & BIT(id)))
			bmp |= BIT(i);
	return bmp;
}
static inline void _rtw_spinlock_init(_lock *l)
{
	*l = 0;
}

/* core/rtw_wlan_util.c: the hardware and the cache take the entry; one past the table is counted, not made */
extern unsigned int t_cam_oob, t_pk_gk_conflicts, t_stakey_writes;
static inline void write_cam(_adapter *adapter, u8 id, u16 ctrl, u8 *mac, u8 *key)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);

	if (id >= dvobj->cam_ctl.num) {
		t_cam_oob++;
		return;
	}
	dvobj->cam_cache[id].ctrl = ctrl;
	memcpy(dvobj->cam_cache[id].mac, mac, ETH_ALEN);
	memcpy(dvobj->cam_cache[id].key, key, 16);
}
static inline void rtw_camctl_set_flags(_adapter *adapter, u32 flags)
{
	(void)adapter;
	if (flags & SEC_STATUS_STA_PK_GK_CONFLICT_DIS_BMC_SEARCH)
		t_pk_gk_conflicts++;
}

/* core/rtw_recv.c: the RX side of a group key replacement (not modeled) */
static inline void rtw_rx_key_switch_begin(_adapter *adapter, struct rtw_rx_key *key, u8 gen)
{
	(void)adapter;
	(void)key;
	(void)gen;
}

/* core/rtw_security.c, core/rtw_sta_mgt.c, core/rtw_xmit.c: a station's second WEP entry (not modeled) */
static inline const char *security_type_str(u8 value)
{
	(void)value;
	return "";
}
static inline struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr)
{
	(void)pstapriv;
	(void)hwaddr;
	return NULL;
}
static inline u8 rtw_tx_key_cmd_gen(struct sta_info *sta)
{
	(void)sta;
	return 0;
}
static inline u8 set_stakey_hdl(_adapter *adapter, u8 *pbuf)
{
	(void)adapter;
	(void)pbuf;
	t_stakey_writes++;
	return H2C_SUCCESS;
}

#endif
