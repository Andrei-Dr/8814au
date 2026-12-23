// SPDX-License-Identifier: GPL-2.0
/*
 * Two interfaces on one CAM, as a CONFIG_CONCURRENT_MODE build has them: an
 * AP and a station, or two APs. An AP or ad hoc interface sends its
 * group-addressed frames with the one CAM entry its broadcast station's
 * macid reserves (rtw_alloc_macid(), forced in the TX descriptor), and
 * setkey_hdl() writes its group key or WEP default key there. That entry is
 * the interface's until the broadcast station goes; a key of the other
 * interface never lands in it, and nothing is written past the table. See
 * the Makefile.
 */
#include "mi_shim.h"

unsigned int t_lock_errors, t_warnings;
unsigned int t_cam_oob, t_pk_gk_conflicts, t_stakey_writes;
_adapter *t_adapter;

/* include/rtw_mlme_ext.h declares it ahead of setkey_remove(); the extract defines it after */
u8 rtw_iface_bcmc_id_get(_adapter *padapter);

#include "mi_extract.h"

static unsigned int checks, failures;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static const u8 bc_addr[ETH_ALEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const u8 bssid[ETH_ALEN] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 ap0_addr[ETH_ALEN] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xe0 };
static const u8 if1_addr[ETH_ALEN] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xe1 };

static struct dvobj_priv t_dvobj;
static _adapter t_if[2];
static struct sta_info bc0, bc1, up_sta;

#define STA_STATE	(WIFI_FW_STATION_STATE | WIFI_FW_ASSOC_SUCCESS)

/* interface 0 an AP; interface 1 in state if1 (an AP, or a station of another BSS); an empty CAM of 32 entries */
static void fresh(u32 if1)
{
	memset(&t_dvobj, 0, sizeof(t_dvobj));
	memset(t_if, 0, sizeof(t_if));
	t_dvobj.cam_ctl.num = 32;
	t_dvobj.cam_ctl.sec_cap = SEC_CAP_CHK_BMC;
	t_dvobj.macid_ctl.num = 32;
	rtw_macid_ctl_init(&t_dvobj.macid_ctl);

	t_if[0].dvobj = &t_dvobj;
	t_if[0].iface_id = 0;
	memcpy(t_if[0].mac_addr, ap0_addr, ETH_ALEN);
	t_if[0].mlmeextpriv.mlmext_info.state = WIFI_FW_AP_STATE;
	memcpy(get_bssid(&t_if[0].mlmepriv), ap0_addr, ETH_ALEN);

	t_if[1].dvobj = &t_dvobj;
	t_if[1].iface_id = 1;
	memcpy(t_if[1].mac_addr, if1_addr, ETH_ALEN);
	t_if[1].mlmeextpriv.mlmext_info.state = if1;
	memcpy(get_bssid(&t_if[1].mlmepriv), (if1 & 0x03) == WIFI_FW_AP_STATE ? if1_addr : bssid, ETH_ALEN);

	memset(&bc0, 0, sizeof(bc0));
	memset(&bc1, 0, sizeof(bc1));
	memcpy(bc0.cmn.mac_addr, bc_addr, ETH_ALEN);
	memcpy(bc1.cmn.mac_addr, bc_addr, ETH_ALEN);
	memcpy(up_sta.cmn.mac_addr, bssid, ETH_ALEN);
	t_cam_oob = t_pk_gk_conflicts = t_stakey_writes = 0;
	t_adapter = &t_if[0];
}

static void key_fill(u8 *k, u8 seed)
{
	u8 i;

	for (i = 0; i < 16; i++)
		k[i] = (u8)(seed * 16 + i + 1);
}

static bool camid_used(s16 id)
{
	return id >= 0 && id < t_dvobj.cam_ctl.num && rtw_sec_camid_is_set(&t_dvobj.cam_ctl.used, (u8)id);
}

/* the entry id holds addr, key ID kid, group bit gk, cipher alg, key */
static bool cam_is(s16 id, const u8 *addr, u8 kid, bool gk, u8 alg, const u8 *key)
{
	struct sec_cam_ent *e;

	if (id < 0 || id >= t_dvobj.cam_ctl.num)
		return false;
	e = &t_dvobj.cam_cache[id];
	return (e->ctrl & BIT(15)) && !memcmp(e->mac, addr, ETH_ALEN) && (e->ctrl & 0x03) == kid &&
	       !!(e->ctrl & BIT(6)) == gk && ((e->ctrl >> 2) & 0x07) == alg && !memcmp(e->key, key, 16);
}

static bool cam_empty(s16 id)
{
	static const struct sec_cam_ent zero;

	return !memcmp(&t_dvobj.cam_cache[id], &zero, sizeof(zero));
}

/* the command thread: setkey_hdl() with each queued set-key command, in order */
static unsigned int t_cmd_run(_adapter *a)
{
	unsigned int i, n = a->cmdpriv.n;

	t_adapter = a;
	for (i = 0; i < n; i++) {
		struct cmd_obj *c = a->cmdpriv.queued[i];

		CHECK(c->cmdcode == _SetKey_CMD_, "command %u is not a set-key command", i);
		CHECK(setkey_hdl(a, c->parmbuf) == H2C_SUCCESS, "command %u refused", i);
		rtw_mfree(c->parmbuf, c->cmdsz);
		rtw_mfree(c, sizeof(*c));
	}
	a->cmdpriv.n = 0;
	return n;
}

/* the group key of an RSN BSS at key ID kid, as cfg80211 sets it, through the set-key command */
static void group_key(_adapter *a, u8 kid, const u8 *key)
{
	struct security_priv *sec = &a->securitypriv;

	sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	sec->dot11PrivacyAlgrthm = _AES_;
	sec->dot118021XGrpPrivacy = _AES_;
	memcpy(sec->dot118021XGrpKey[kid].skey, key, 16);
	sec->grp_key_in_place |= (u8)BIT(kid);
	sec->binstallGrpkey = _TRUE;
	sec->dot118021XGrpKeyid = kid;
	t_adapter = a;
	CHECK(rtw_set_key(a, sec, kid, 1, _TRUE) == _SUCCESS, "the group key of key ID %u is not set", kid);
	CHECK(t_cmd_run(a) == 1, "no command for the group key of key ID %u", kid);
}

/* a static WEP key of 5 bytes at key ID kid, the TX key at key ID tx */
static void wep_key(_adapter *a, u8 kid, const u8 *key, u8 tx)
{
	struct security_priv *sec = &a->securitypriv;

	sec->dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
	sec->dot11PrivacyAlgrthm = _WEP40_;
	sec->dot118021XGrpPrivacy = _WEP40_;
	memset(sec->dot11DefKey[kid].skey, 0, 16);
	memcpy(sec->dot11DefKey[kid].skey, key, 5);
	sec->dot11DefKeylen[kid] = 5;
	sec->dot11PrivacyKeyIndex = tx;
	t_adapter = a;
	CHECK(rtw_set_key(a, sec, kid, kid == tx, _TRUE) == _SUCCESS, "the WEP key of key ID %u is not set", kid);
	CHECK(t_cmd_run(a) == 1, "no command for the WEP key of key ID %u", kid);
}

/* the station's pairwise key, as set_stakey_hdl() allocates and writes it */
static s16 pairwise_key(_adapter *a, const u8 *key)
{
	bool used;
	s16 id;

	t_adapter = a;
	id = rtw_camid_alloc(a, &up_sta, 0, 0, &used);
	CHECK(id >= 0 && !used, "no free CAM entry for the station's pairwise key");
	if (id >= 0 && id < t_dvobj.cam_ctl.num)
		write_cam(a, (u8)id, (u16)(BIT(15) | (_AES_ << 2)), up_sta.cmn.mac_addr, (u8 *)key);
	return id;
}

/* no interface has a broadcast station yet: none names a CAM entry as its own */
static void test_init(void)
{
	fresh(STA_STATE);
	CHECK(t_dvobj.macid_ctl.iface_bmc[0] == INVALID_SEC_MAC_CAM_ID &&
	      t_dvobj.macid_ctl.iface_bmc[1] == INVALID_SEC_MAC_CAM_ID,
	      "an interface without a broadcast station names CAM entry %u/%u as its broadcast entry",
	      t_dvobj.macid_ctl.iface_bmc[0], t_dvobj.macid_ctl.iface_bmc[1]);

	/* the free CAM entries are all free: the station's key takes entry 0 */
	{
		u8 k[16];

		key_fill(k, 1);
		CHECK(pairwise_key(&t_if[1], k) == 0, "the first free entry is not handed out");
		rtw_camid_free(&t_if[1], 0);
		CHECK(!camid_used(0), "an entry no interface reserved is not freed");
	}
}

/*
 * Two APs: each broadcast station reserves an entry of its own, and each AP's
 * group key goes to its own; a station's group key is under its AP's address.
 */
static void test_two_aps(void)
{
	u8 g0[16], g1[16];
	s16 s0, s1;

	fresh(WIFI_FW_AP_STATE);
	t_adapter = &t_if[0];
	rtw_alloc_macid(&t_if[0], &bc0);
	t_adapter = &t_if[1];
	rtw_alloc_macid(&t_if[1], &bc1);
	s0 = t_dvobj.macid_ctl.iface_bmc[0];
	s1 = t_dvobj.macid_ctl.iface_bmc[1];
	CHECK(s0 != s1 && camid_used(s0) && camid_used(s1) && bc0.cmn.mac_id == s0 && bc1.cmn.mac_id == s1,
	      "the broadcast stations share CAM entry %d/%d", s0, s1);

	key_fill(g0, 2);
	key_fill(g1, 3);
	group_key(&t_if[0], 1, g0);
	group_key(&t_if[1], 1, g1);
	CHECK(cam_is(s0, ap0_addr, 1, true, _AES_, g0) && cam_is(s1, if1_addr, 1, true, _AES_, g1),
	      "an AP's group key is not in its own entry");
	CHECK(t_if[0].securitypriv.dot118021x_bmc_cam_id == s0 && t_if[1].securitypriv.dot118021x_bmc_cam_id == s1 &&
	      t_if[0].securitypriv.group_key_in_hw && t_if[1].securitypriv.group_key_in_hw,
	      "an AP does not send its group-addressed frames with its own entry");
	CHECK(t_cam_oob == 0, "a CAM entry was written past the table");
}

/*
 * An AP's stop starts its broadcast station over while the interface is
 * still an AP (stop_ap_mode()): from the stop on, the entry takes the id of
 * an interface that never was an AP, shared and with no CAM entry or group
 * bit of its own; the next start takes an AP's again.
 */
static void test_stopping_ap(void)
{
	struct macid_ctl_t *mc = &t_dvobj.macid_ctl;
	s16 s;

	fresh(STA_STATE);
	t_adapter = &t_if[0];
	rtw_alloc_macid(&t_if[0], &bc0);
	s = mc->iface_bmc[0];
	CHECK(camid_used(s) && bc0.cmn.mac_id == s && (mc->bmc.m0 & BIT(s)), "an AP's broadcast station has no id of its own");
	rtw_release_macid(&t_if[0], &bc0);
	t_if[0].mlmeextpriv.ap_stopping = 1;
	rtw_alloc_macid(&t_if[0], &bc0);
	CHECK(bc0.cmn.mac_id == RTW_DEFAULT_MGMT_MACID && mc->iface_bmc[0] == INVALID_SEC_MAC_CAM_ID && !camid_used(s) &&
	      !(mc->bmc.m0 & BIT(s)) && !rtw_macid_is_used(mc, s),
	      "a stopping AP's broadcast station took id %u, CAM entry %d", bc0.cmn.mac_id, mc->iface_bmc[0]);
	rtw_release_macid(&t_if[0], &bc0);
	t_if[0].mlmeextpriv.ap_stopping = 0;
	rtw_alloc_macid(&t_if[0], &bc0);
	CHECK(bc0.cmn.mac_id != RTW_DEFAULT_MGMT_MACID && mc->iface_bmc[0] == bc0.cmn.mac_id && camid_used(mc->iface_bmc[0]),
	      "an AP started again: its broadcast station has no id of its own");
}

/*
 * An AP's group key that was taken away leaves its entry, and the entry stays
 * the AP's: a key of the other interface does not land in it, and the AP's
 * next group key does not replace that key.
 */
static void test_slot_stays_reserved(void)
{
	u8 g1[16], g2[16], ptk[16];
	s16 s, p;

	fresh(STA_STATE);
	rtw_alloc_macid(&t_if[0], &bc0);
	s = t_dvobj.macid_ctl.iface_bmc[0];
	CHECK(camid_used(s), "the broadcast station reserved no CAM entry");

	key_fill(g1, 4);
	key_fill(g2, 5);
	key_fill(ptk, 6);
	group_key(&t_if[0], 1, g1);
	CHECK(cam_is(s, ap0_addr, 1, true, _AES_, g1), "the AP's group key is not in its broadcast entry");

	/* taken away while the BSS is not up (cfg80211 del_key), or a flush of the AP's entries */
	t_adapter = &t_if[0];
	CHECK(rtw_shared_key_delete(&t_if[0], 1, true, false) == 0 && t_cmd_run(&t_if[0]) == 1,
	      "the group key is not taken away");
	CHECK(cam_empty(s), "the group key that went stays in the CAM");
	CHECK(camid_used(s), "the AP's broadcast entry is free for any key to take");
	rtw_camid_free(&t_if[0], (u8)s);
	CHECK(camid_used(s), "a free of the AP's broadcast entry let it go while its broadcast station stays");

	/* the station's key goes elsewhere, and stays when the AP sets its next group key */
	p = pairwise_key(&t_if[1], ptk);
	CHECK(p != s, "the station's pairwise key took the AP's broadcast entry %d", s);
	group_key(&t_if[0], 2, g2);
	CHECK(cam_is(p, bssid, 0, false, _AES_, ptk), "the AP's group key replaced the station's pairwise key");
	CHECK(cam_is(s, ap0_addr, 2, true, _AES_, g2) && t_if[0].securitypriv.dot118021x_bmc_cam_id == s,
	      "the AP's group key is not in its broadcast entry");
	CHECK(t_cam_oob == 0, "a CAM entry was written past the table");
}

/* the broadcast station goes: its entry leaves the CAM and is free again */
static void test_bcmc_flush(void)
{
	u8 g1[16];
	s16 s;

	fresh(STA_STATE);
	rtw_alloc_macid(&t_if[0], &bc0);
	s = t_dvobj.macid_ctl.iface_bmc[0];
	key_fill(g1, 7);
	group_key(&t_if[0], 1, g1);
	t_adapter = &t_if[0];
	rtw_ap_bcmc_sta_flush(&t_if[0]);
	CHECK(t_dvobj.macid_ctl.iface_bmc[0] == INVALID_SEC_MAC_CAM_ID && cam_empty(s) && !camid_used(s) &&
	      !t_if[0].securitypriv.group_key_in_hw, "the broadcast entry %d is not released with its station", s);
}

/*
 * An AP that has no broadcast entry (its broadcast station got no macid, or
 * it went): its group key is not in the hardware, and nothing is written,
 * past the table least of all.
 */
static void test_no_slot(void)
{
	u8 g1[16];
	unsigned int i;

	fresh(STA_STATE);
	key_fill(g1, 8);
	t_dvobj.macid_ctl.iface_bmc[0] = INVALID_SEC_MAC_CAM_ID;
	t_if[0].securitypriv.group_key_in_hw = _TRUE;
	group_key(&t_if[0], 1, g1);
	CHECK(t_cam_oob == 0, "the group key was written past the table (%u)", t_cam_oob);
	CHECK(!t_if[0].securitypriv.group_key_in_hw, "a group key that is not in the CAM is taken as in the hardware");
	for (i = 0; i < t_dvobj.cam_ctl.num; i++)
		CHECK(cam_empty((s16)i) && !camid_used((s16)i), "entry %u was written", i);

	/* an entry the macid names that the table does not have */
	fresh(STA_STATE);
	t_dvobj.macid_ctl.iface_bmc[0] = 40;
	group_key(&t_if[0], 1, g1);
	CHECK(t_cam_oob == 0 && !t_if[0].securitypriv.group_key_in_hw, "the group key was written past the table");
}

/*
 * Static WEP on the AP: the broadcast entry holds the key frames are sent
 * with, of the TX key ID, whatever other key ID was set last; it follows the
 * TX key ID, and a WEP key of another key ID taken away leaves it.
 */
static void test_wep_tx_key(void)
{
	u8 w0[16], w1[16], w2[16], c0[16], c2[16];
	unsigned int clears;
	s16 s;

	fresh(STA_STATE);
	rtw_alloc_macid(&t_if[0], &bc0);
	s = t_dvobj.macid_ctl.iface_bmc[0];
	key_fill(w0, 9);
	key_fill(w1, 10);
	key_fill(w2, 11);
	memset(c0, 0, 16);
	memcpy(c0, w0, 5);
	memset(c2, 0, 16);
	memcpy(c2, w2, 5);

	wep_key(&t_if[0], 0, w0, 0);
	wep_key(&t_if[0], 1, w1, 0);
	wep_key(&t_if[0], 2, w2, 0);
	CHECK(cam_is(s, ap0_addr, 0, true, _WEP40_, c0), "the broadcast entry does not hold the WEP key of the TX key ID");
	CHECK(t_if[0].securitypriv.dot118021x_bmc_cam_id == s && t_if[0].securitypriv.group_key_in_hw,
	      "the AP does not send with its broadcast entry");

	/* another key ID's key goes: the entry keeps the TX key */
	t_adapter = &t_if[0];
	CHECK(rtw_shared_key_delete(&t_if[0], 1, true, true) == 0 && t_cmd_run(&t_if[0]) == 1,
	      "the WEP key of key ID 1 is not taken away");
	CHECK(cam_is(s, ap0_addr, 0, true, _WEP40_, c0) && camid_used(s),
	      "taking another key ID's WEP key away took the TX key out of the broadcast entry");

	/* the TX key ID changes (cfg80211 set_default_key): the entry follows */
	t_if[0].securitypriv.dot11PrivacyKeyIndex = 2;
	t_adapter = &t_if[0];
	rtw_wep_tx_key_refresh(&t_if[0]);
	CHECK(t_cmd_run(&t_if[0]) == 1, "no command for the new TX key");
	CHECK(cam_is(s, ap0_addr, 2, true, _WEP40_, c2), "the broadcast entry does not follow the TX key ID");
	CHECK(t_cam_oob == 0, "a CAM entry was written past the table");

	/*
	 * The TX key ID moves to a key ID that holds no key: the entry does not
	 * keep the key of the TX key ID before, and is not taken as the key the
	 * hardware sends with; the slot stays the interface's.
	 */
	t_if[0].securitypriv.dot11PrivacyKeyIndex = 3;
	t_adapter = &t_if[0];
	t_if[0].group_leaves = 0;
	clears = t_if[0].cam_clears;
	rtw_wep_tx_key_refresh(&t_if[0]);
	CHECK(t_cmd_run(&t_if[0]) == WEP_KEYS, "the key of the TX key ID before is not taken out of the broadcast entry");
	CHECK(cam_empty(s), "the broadcast entry keeps the key of the TX key ID before");
	CHECK(camid_used(s), "the broadcast entry's slot was given up with its key");
	CHECK(!t_if[0].securitypriv.group_key_in_hw, "an empty broadcast entry is taken as the key the hardware sends with");
	/*
	 * Group-addressed frames bound before, marked for the MAC, are dropped
	 * where they would be serialized (the broadcast station's count moves),
	 * and that happens while the entry still holds the key: none goes out
	 * against the empty entry.
	 */
	CHECK(t_if[0].group_leaves == 1,
	      "the broadcast entry's key went without the frames queued for the MAC (%u leaves)", t_if[0].group_leaves);
	CHECK(t_if[0].cam_clears == clears + 1 && t_if[0].group_leave_clears == clears,
	      "the frames queued for the MAC are let go after the broadcast entry emptied");
	CHECK(t_cam_oob == 0, "a CAM entry was written past the table");

	/* a key written to that key ID: the entry holds it, in the same slot */
	wep_key(&t_if[0], 3, w1, 3);
	memset(c0, 0, 16);
	memcpy(c0, w1, 5);
	CHECK(cam_is(s, ap0_addr, 3, true, _WEP40_, c0) && t_if[0].securitypriv.group_key_in_hw,
	      "a key written to the TX key ID does not get the broadcast entry back");

	/* another key ID's key taken away is not the entry's: the entry and what the hardware sends with stay */
	t_adapter = &t_if[0];
	CHECK(rtw_shared_key_delete(&t_if[0], 2, true, true) == 0 && t_cmd_run(&t_if[0]) == 1,
	      "the WEP key of key ID 2 is not taken away");
	CHECK(cam_is(s, ap0_addr, 3, true, _WEP40_, c0) && t_if[0].securitypriv.group_key_in_hw,
	      "taking another key ID's WEP key away ended the hardware's key for the group's frames");
	CHECK(t_if[0].group_leaves == 1, "taking another key ID's WEP key away dropped the group's queued frames");

	/* a station's TX key ID is no AP's: nothing to write */
	fresh(STA_STATE);
	t_if[1].securitypriv.dot11PrivacyAlgrthm = _WEP40_;
	t_if[1].securitypriv.dot11DefKeylen[0] = 5;
	t_adapter = &t_if[1];
	rtw_wep_tx_key_refresh(&t_if[1]);
	CHECK(t_if[1].cmdpriv.n == 0, "a station's TX key ID change made a CAM command");
}

/*
 * The id table's pointer to a station entry and the entry's id, as the two
 * halves of a free take them: rtw_macid_unlink() takes the pointer where it
 * names the entry, as often as it runs, and leaves the id; rtw_release_macid()
 * releases the id only. The entry of the device's own address has no id and
 * no pointer, and neither call touches the table for it.
 */
static void test_macid_unlink_release(void)
{
	static const u8 sta_a[ETH_ALEN] = { 0x02, 0x01, 0x02, 0x03, 0x04, 0x05 };
	static const u8 sta_b[ETH_ALEN] = { 0x02, 0x01, 0x02, 0x03, 0x04, 0x06 };
	struct macid_ctl_t *mc = &t_dvobj.macid_ctl;
	struct sta_info a, b, self;
	unsigned int warnings;
	u8 id;

	fresh(STA_STATE);
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	memset(&self, 0, sizeof(self));
	memcpy(a.cmn.mac_addr, sta_a, ETH_ALEN);
	memcpy(b.cmn.mac_addr, sta_b, ETH_ALEN);
	memcpy(self.cmn.mac_addr, ap0_addr, ETH_ALEN);
	warnings = t_warnings;

	rtw_alloc_macid(&t_if[0], &a);
	id = a.cmn.mac_id;
	CHECK(id < mc->num && mc->sta[id] == &a && rtw_macid_is_used(mc, id),
	      "a station entry got no id, or the table does not name it (id %u)", id);

	rtw_macid_unlink(&t_if[0], &a);
	CHECK(mc->sta[id] == NULL, "the id table still names the entry after rtw_macid_unlink()");
	CHECK(a.cmn.mac_id == id && rtw_macid_is_used(mc, id) && (mc->if_g[0].m0 & BIT(id)),
	      "rtw_macid_unlink() let the id go, or changed the entry's id");
	rtw_macid_unlink(&t_if[0], &a);
	CHECK(mc->sta[id] == NULL && rtw_macid_is_used(mc, id), "a second rtw_macid_unlink() changed the table");

	/* another entry the table names at the same id is not this entry's to take */
	mc->sta[id] = &b;
	rtw_macid_unlink(&t_if[0], &a);
	CHECK(mc->sta[id] == &b, "rtw_macid_unlink() took the pointer to another entry at its id");
	mc->sta[id] = NULL;

	rtw_release_macid(&t_if[0], &a);
	CHECK(!rtw_macid_is_used(mc, id) && !(mc->if_g[0].m0 & BIT(id)) && a.cmn.mac_id == mc->num,
	      "rtw_release_macid() did not release the id");
	CHECK(mc->sta[id] == NULL, "rtw_release_macid() left a pointer at the released id");
	/* the id comes back to the next entry, with the pointer to it; a late run for the old entry leaves both */
	rtw_alloc_macid(&t_if[0], &b);
	CHECK(b.cmn.mac_id == id && mc->sta[id] == &b, "the released id did not come back with a pointer to its new entry");
	rtw_macid_unlink(&t_if[0], &a);
	CHECK(mc->sta[id] == &b && rtw_macid_is_used(mc, id), "a late rtw_macid_unlink() of the old entry touched the new one");

	/* the device's own address: no id, and neither call touches the table */
	rtw_alloc_macid(&t_if[0], &self);
	CHECK(self.cmn.mac_id == mc->num, "the entry of the device's own address got an id (%u)", self.cmn.mac_id);
	rtw_macid_unlink(&t_if[0], &self);
	rtw_release_macid(&t_if[0], &self);
	CHECK(mc->sta[id] == &b && rtw_macid_is_used(mc, id) && self.cmn.mac_id == mc->num,
	      "the calls for the device's own entry changed the table");
	CHECK(t_warnings == warnings, "the id calls warned (%u)", t_warnings - warnings);
}

int main(void)
{
	test_init();
	test_two_aps();
	test_slot_stays_reserved();
	test_bcmc_flush();
	test_no_slot();
	test_wep_tx_key();
	test_macid_unlink_release();
	test_stopping_ap();
	CHECK(t_lock_errors == 0, "a lock was taken twice or let go untaken (%u)", t_lock_errors);
	printf("key-cam-mi-test: %u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
