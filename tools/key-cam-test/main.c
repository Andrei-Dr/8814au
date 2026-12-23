// SPDX-License-Identifier: GPL-2.0
/*
 * The removal of a deleted group key or WEP default key, from the request
 * (rtw_shared_key_delete()) to the CAM (setkey_remove(), run as the command
 * thread runs it, after the table went), over a CAM cache filled as
 * setkey_hdl() and set_stakey_hdl() fill it, through the driver's own
 * allocation (rtw_camid_alloc()). See the Makefile.
 */
#include "cam_shim.h"

unsigned int t_lock_errors, t_warnings;
_adapter *t_adapter;

#include "cam_extract.h"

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

static const u8 null_addr[ETH_ALEN];
static const u8 bssid[ETH_ALEN] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 own_addr[ETH_ALEN] = { 0x02, 0xaa, 0xbb, 0xcc, 0xdd, 0xee };

static struct dvobj_priv t_dvobj;
static _adapter t_ad;
static struct sta_info ap_sta, sta1, sta2;

#define STA_STATE	(WIFI_FW_STATION_STATE | WIFI_FW_ASSOC_SUCCESS)

/* an interface in state (station or AP), its BSS's address set, an empty CAM of 32 entries */
static _adapter *fresh(u32 state)
{
	memset(&t_dvobj, 0, sizeof(t_dvobj));
	memset(&t_ad, 0, sizeof(t_ad));
	t_dvobj.cam_ctl.num = 32;
	t_dvobj.cam_ctl.sec_cap = SEC_CAP_CHK_BMC;
	t_ad.dvobj = &t_dvobj;
	memcpy(t_ad.mac_addr, own_addr, ETH_ALEN);
	t_ad.mlmeextpriv.mlmext_info.state = state;
	memcpy(get_bssid(&t_ad.mlmepriv), (state & 0x03) == WIFI_FW_AP_STATE ? own_addr : bssid, ETH_ALEN);
	memcpy(ap_sta.cmn.mac_addr, bssid, ETH_ALEN);
	memcpy(sta1.cmn.mac_addr, (u8 []){ 0x02, 0x01, 0x01, 0x01, 0x01, 0x01 }, ETH_ALEN);
	memcpy(sta2.cmn.mac_addr, (u8 []){ 0x02, 0x02, 0x02, 0x02, 0x02, 0x02 }, ETH_ALEN);
	t_adapter = &t_ad;
	return &t_ad;
}

static void key_fill(u8 *k, u8 seed)
{
	u8 i;

	for (i = 0; i < 16; i++)
		k[i] = (u8)(seed * 16 + i + 1);
}

static void cam_put(_adapter *a, s16 id, u16 ctrl, const u8 *addr, const u8 *key)
{
	struct sec_cam_ent *e = &adapter_to_dvobj(a)->cam_cache[id];

	e->ctrl = ctrl;
	memcpy(e->mac, addr, ETH_ALEN);
	memcpy(e->key, key, 16);
}

/* as set_stakey_hdl() writes a pairwise key (and a station's second WEP entry) */
static s16 put_pairwise(_adapter *a, struct sta_info *sta, u8 kid, u8 alg, const u8 *key)
{
	bool used;
	s16 id = rtw_camid_alloc(a, sta, kid, 0, &used);

	CHECK(id >= 0, "no CAM entry for a pairwise key");
	if (id >= 0)
		cam_put(a, id, (u16)(BIT(15) | (alg << 2) | kid), sta->cmn.mac_addr, key);
	return id;
}

/* as setkey_hdl() writes a group key or a WEP default key (no CONFIG_CONCURRENT_MODE) */
static s16 put_shared(_adapter *a, u8 kid, u8 alg, const u8 *key)
{
	u32 st = a->mlmeextpriv.mlmext_info.state & 0x03;
	const u8 *addr;
	bool used;
	s16 id = rtw_camid_alloc(a, NULL, kid, 1, &used);

	CHECK(id >= 0, "no CAM entry for a group key");
	if (id < 0)
		return id;
	if (id <= 3)
		addr = null_addr;
	else if (st == WIFI_FW_AP_STATE || st == WIFI_FW_ADHOC_STATE)
		addr = a->mac_addr;
	else
		addr = get_bssid(&a->mlmepriv);
	cam_put(a, id, (u16)(BIT(15) | BIT(6) | (alg << 2) | kid), addr, key);
	/* "8814au should set both broadcast and unicast CAM entry for WEP key in STA mode" */
	if (is_wep_enc(alg) && st == WIFI_FW_STATION_STATE && (adapter_to_dvobj(a)->cam_ctl.sec_cap & SEC_CAP_CHK_BMC))
		put_pairwise(a, &ap_sta, kid, alg, key);
	return id;
}

/* the entry of addr, key ID kid, group bit gk is in the CAM, of cipher alg, holding key */
static bool cam_has(_adapter *a, const u8 *addr, u8 kid, bool gk, u8 alg, const u8 *key)
{
	struct dvobj_priv *d = adapter_to_dvobj(a);
	u8 i;

	for (i = 0; i < d->cam_ctl.num; i++) {
		struct sec_cam_ent *e = &d->cam_cache[i];

		if (!rtw_sec_camid_is_set(&d->cam_ctl.used, i) || memcmp(e->mac, addr, ETH_ALEN))
			continue;
		if ((e->ctrl & 0x03) != kid || !!(e->ctrl & BIT(6)) != gk)
			continue;
		return ((e->ctrl >> 2) & 0x07) == alg && !memcmp(e->key, key, 16);
	}
	return false;
}

/* entries of addr, key ID kid, group bit gk in the CAM, whatever they hold */
static unsigned int cam_count(_adapter *a, const u8 *addr, u8 kid, bool gk)
{
	struct dvobj_priv *d = adapter_to_dvobj(a);
	unsigned int n = 0;
	u8 i;

	for (i = 0; i < d->cam_ctl.num; i++) {
		struct sec_cam_ent *e = &d->cam_cache[i];

		if (rtw_sec_camid_is_set(&d->cam_ctl.used, i) && !memcmp(e->mac, addr, ETH_ALEN) &&
		    (e->ctrl & 0x03) == kid && !!(e->ctrl & BIT(6)) == gk && (e->ctrl & BIT(15)))
			n++;
	}
	return n;
}

static unsigned int cam_used(_adapter *a)
{
	struct dvobj_priv *d = adapter_to_dvobj(a);
	unsigned int n = 0;
	u8 i;

	for (i = 0; i < d->cam_ctl.num; i++)
		n += rtw_sec_camid_is_set(&d->cam_ctl.used, i) ? 1 : 0;
	return n;
}

/*
 * The command thread: setkey_hdl() with each set-key command, in the order
 * queued. A removal is setkey_remove(); a key is written as setkey_hdl()
 * writes one (put_shared()).
 */
static unsigned int t_cmd_run(_adapter *a)
{
	unsigned int i, n = a->cmdpriv.n;

	for (i = 0; i < n; i++) {
		struct cmd_obj *c = a->cmdpriv.queued[i];
		struct setkey_parm *p = (struct setkey_parm *)c->parmbuf;

		CHECK(c->cmdcode == _SetKey_CMD_ && c->cmdsz == sizeof(*p), "command %u is not a set-key command", i);
		if (p->keyid <= 3 && p->remove)
			setkey_remove(a, p);
		else if (p->keyid <= 3)
			put_shared(a, p->keyid, p->algorithm, p->key);
		rtw_mfree(p, sizeof(*p));
		rtw_mfree(c, sizeof(*c));
	}
	a->cmdpriv.n = 0;
	return n;
}

/* a WEP default key at key ID idx in the table: len bytes of key */
static void wep_slot(_adapter *a, u32 idx, const u8 *key, u32 len)
{
	memcpy(a->securitypriv.dot11DefKey[idx].skey, key, len);
	a->securitypriv.dot11DefKeylen[idx] = len;
	a->securitypriv.key_mask |= (u8)BIT(idx);
}

static bool wep_slot_empty(_adapter *a, u32 idx)
{
	static const union Keytype zero;

	return a->securitypriv.dot11DefKeylen[idx] == 0 && !(a->securitypriv.key_mask & BIT(idx)) &&
	       !memcmp(&a->securitypriv.dot11DefKey[idx], &zero, sizeof(zero));
}

/* a WEP key of len bytes as the CAM holds it: the bytes, zeroes behind them */
static void wep_cam_key(u8 *out, const u8 *key, u32 len)
{
	memset(out, 0, 16);
	memcpy(out, key, len);
}

/*
 * A station associated under CCMP whose table still holds WEP default keys
 * at key IDs 0 and 2: a slot keeps its key when the cipher changes. Their
 * entries under the AP's address were written while WEP was the cipher; the
 * pairwise key of key ID 0, written after, took over the WEP key's second
 * entry (one address, key ID and group bit name one entry: rtw_get_camid()).
 * The group key is at key ID 1.
 */
static _adapter *sta_ccmp(u8 *w0, u8 *w2, u8 *ptk, u8 *gtk)
{
	_adapter *a = fresh(STA_STATE);
	struct security_priv *sec = &a->securitypriv;
	u8 k[16];

	key_fill(k, 1);
	wep_cam_key(w0, k, 5);
	key_fill(k, 2);
	wep_cam_key(w2, k, 13);
	key_fill(ptk, 3);
	key_fill(gtk, 4);

	put_shared(a, 0, _WEP40_, w0);
	put_shared(a, 2, _WEP104_, w2);
	wep_slot(a, 0, w0, 5);
	wep_slot(a, 2, w2, 13);

	sec->dot11PrivacyAlgrthm = _AES_;
	sec->dot118021XGrpPrivacy = _AES_;
	put_pairwise(a, &ap_sta, 0, _AES_, ptk);
	put_shared(a, 1, _AES_, gtk);
	memcpy(sec->dot118021XGrpKey[1].skey, gtk, 16);
	sec->grp_key_in_place = BIT(1);
	sec->dot118021XGrpKeyid = 1;
	sec->binstallGrpkey = _TRUE;
	sec->group_key_in_hw = _TRUE;
	return a;
}

static void test_sta_stale_wep(void)
{
	u8 w0[16], w2[16], ptk[16], gtk[16], g3[16];
	_adapter *a = sta_ccmp(w0, w2, ptk, gtk);

	CHECK(cam_used(a) == 5 && cam_has(a, bssid, 0, false, _AES_, ptk) && cam_has(a, bssid, 0, true, _WEP40_, w0),
	      "the station's CAM is not as set up (%u entries)", cam_used(a));

	/* the WEP key of key ID 0, under CCMP: it goes, and the pairwise entry of key ID 0 stays */
	CHECK(rtw_shared_key_delete(a, 0, false, true) == 0, "the WEP key of key ID 0 under CCMP is refused");
	CHECK(wep_slot_empty(a, 0), "the WEP key of key ID 0 stays in the table under CCMP");
	CHECK(t_cmd_run(a) == 1, "no CAM command for the WEP key of key ID 0");
	CHECK(cam_count(a, bssid, 0, true) == 0, "the WEP key's group entry of key ID 0 stays in the CAM");
	CHECK(cam_has(a, bssid, 0, false, _AES_, ptk), "the pairwise entry went with the WEP key of key ID 0");
	CHECK(cam_has(a, bssid, 1, true, _AES_, gtk) && cam_has(a, bssid, 2, true, _WEP104_, w2) &&
	      cam_has(a, bssid, 2, false, _WEP104_, w2), "another key ID's entry went with key ID 0");
	CHECK(a->securitypriv.dot11DefKeylen[2] == 13 && a->securitypriv.grp_key_in_place == BIT(1),
	      "another key ID's key went from the table with key ID 0");
	CHECK(a->securitypriv.group_key_in_hw == _TRUE && a->group_leaves == 0,
	      "the group key left the hardware with a WEP key");

	/* the WEP key of key ID 2: both its entries go, under the AP's address */
	CHECK(rtw_shared_key_delete(a, 2, false, true) == 0 && wep_slot_empty(a, 2) && t_cmd_run(a) == 1,
	      "the WEP key of key ID 2 under CCMP is not taken away");
	CHECK(cam_count(a, bssid, 2, true) == 0 && cam_count(a, bssid, 2, false) == 0,
	      "an entry of the WEP key of key ID 2 stays in the CAM");
	CHECK(cam_has(a, bssid, 0, false, _AES_, ptk) && cam_has(a, bssid, 1, true, _AES_, gtk) && cam_used(a) == 2,
	      "the pairwise key or the group key went with the WEP key of key ID 2 (%u entries)", cam_used(a));

	/*
	 * The current group key, with the one before it still at key ID 3: its
	 * entry goes, and it leaves the hardware for TX; the pairwise entry and
	 * the other group key stay.
	 */
	key_fill(g3, 5);
	put_shared(a, 3, _AES_, g3);
	a->securitypriv.grp_key_in_place |= BIT(3);
	CHECK(rtw_shared_key_delete(a, 1, false, true) == 0 && t_cmd_run(a) == 1, "the group key is not taken away");
	CHECK(cam_count(a, bssid, 1, true) == 0 && cam_has(a, bssid, 0, false, _AES_, ptk) && cam_used(a) == 2,
	      "the group key stays, or the pairwise key went with it");
	CHECK(cam_has(a, bssid, 3, true, _AES_, g3), "the group key of key ID 3 went with key ID 1's");
	CHECK(a->securitypriv.group_key_in_hw == _FALSE && a->group_leaves == 1,
	      "the current group key's entry went and it is still the MAC's");

	/* key IDs that hold nothing now: no command, nothing changes */
	CHECK(rtw_shared_key_delete(a, 0, false, true) == 0 && rtw_shared_key_delete(a, 2, false, true) == 0 &&
	      t_cmd_run(a) == 0 && cam_used(a) == 2, "a key ID that holds nothing made a CAM command");
}

/*
 * A group entry the table does not mark (written by the set-key handler
 * alone, as on a wake-up's group key rekey) at the key ID of a WEP key the
 * table still holds, under CCMP, and that key ID the current group key's:
 * the WEP key goes with its own entry; the entry of another cipher stays, and
 * so does the MAC's group key for TX.
 */
static void test_sta_other_cipher_entry(void)
{
	_adapter *a = fresh(STA_STATE);
	struct security_priv *sec = &a->securitypriv;
	u8 k[16], w3[16], gtk[16], ptk[16];

	key_fill(k, 5);
	wep_cam_key(w3, k, 5);
	key_fill(gtk, 6);
	key_fill(ptk, 7);
	put_shared(a, 3, _WEP40_, w3);
	wep_slot(a, 3, w3, 5);
	sec->dot11PrivacyAlgrthm = _AES_;
	sec->dot118021XGrpPrivacy = _AES_;
	put_pairwise(a, &ap_sta, 0, _AES_, ptk);
	put_shared(a, 3, _AES_, gtk);
	sec->dot118021XGrpKeyid = 3;
	sec->group_key_in_hw = _TRUE;

	CHECK(cam_has(a, bssid, 3, true, _AES_, gtk) && cam_has(a, bssid, 3, false, _WEP40_, w3) && cam_used(a) == 3,
	      "the CAM is not as set up (%u entries)", cam_used(a));
	CHECK(rtw_shared_key_delete(a, 3, false, true) == 0 && wep_slot_empty(a, 3) && t_cmd_run(a) == 1,
	      "the WEP key of key ID 3 under CCMP is not taken away");
	CHECK(cam_count(a, bssid, 3, false) == 0, "the WEP key's second entry stays in the CAM");
	CHECK(cam_has(a, bssid, 3, true, _AES_, gtk), "the CCMP group entry of key ID 3 went with a WEP key");
	CHECK(cam_has(a, bssid, 0, false, _AES_, ptk), "the pairwise entry went with a WEP key");
	CHECK(sec->group_key_in_hw == _TRUE && a->group_leaves == 0, "the group key left the hardware with a WEP key");
}

/*
 * Dynamic WEP: the unicast key and the broadcast key are WEP keys the station
 * is handed (rtw_cfg80211_set_encryption() takes every WEP key as a default
 * key, pairwise or not): the unicast key's entries are key ID 0's. The other
 * key ID's removal leaves them; key ID 0, the key the station transmits
 * with, is refused while it may transmit.
 */
static void test_sta_dynamic_wep(void)
{
	_adapter *a = fresh(STA_STATE);
	struct security_priv *sec = &a->securitypriv;
	u8 k[16], u0[16], b1[16], w3[16];

	key_fill(k, 8);
	wep_cam_key(u0, k, 13);
	key_fill(k, 9);
	wep_cam_key(b1, k, 13);
	key_fill(k, 10);
	wep_cam_key(w3, k, 5);
	sec->dot11PrivacyAlgrthm = _WEP104_;
	sec->dot118021XGrpPrivacy = _WEP104_;
	sec->dot11PrivacyKeyIndex = 0;
	put_shared(a, 0, _WEP104_, u0);
	wep_slot(a, 0, u0, 13);
	put_shared(a, 1, _WEP104_, b1);
	wep_slot(a, 1, b1, 13);
	/* a 5-byte key under the WEP104 cipher: its entries are of the cipher, not of the key's length */
	put_shared(a, 3, _WEP104_, w3);
	wep_slot(a, 3, w3, 5);
	CHECK(cam_used(a) == 6, "the CAM is not as set up (%u entries)", cam_used(a));

	CHECK(rtw_shared_key_delete(a, 1, false, true) == 0 && wep_slot_empty(a, 1) && t_cmd_run(a) == 1,
	      "the broadcast key is not taken away");
	CHECK(cam_count(a, bssid, 1, true) == 0 && cam_count(a, bssid, 1, false) == 0,
	      "an entry of the broadcast key stays in the CAM");
	CHECK(cam_has(a, bssid, 0, true, _WEP104_, u0) && cam_has(a, bssid, 0, false, _WEP104_, u0),
	      "the unicast key's entries went with the broadcast key");

	CHECK(rtw_shared_key_delete(a, 3, false, true) == 0 && wep_slot_empty(a, 3) && t_cmd_run(a) == 1,
	      "the 5-byte key is not taken away");
	CHECK(cam_count(a, bssid, 3, true) == 0 && cam_count(a, bssid, 3, false) == 0,
	      "an entry of a 5-byte key under WEP104 stays in the CAM");

	CHECK(rtw_shared_key_delete(a, 0, false, true) == -EOPNOTSUPP && t_cmd_run(a) == 0 &&
	      sec->dot11DefKeylen[0] == 13 && cam_used(a) == 2, "the key the station transmits with is taken away");
}

/* the command cannot be made: nothing is taken away, from the table or the CAM */
static void test_sta_no_command(void)
{
	u8 w0[16], w2[16], ptk[16], gtk[16];
	_adapter *a = sta_ccmp(w0, w2, ptk, gtk);

	a->alloc_fails = true;
	CHECK(rtw_shared_key_delete(a, 0, false, true) == -EAGAIN, "a removal without its command is answered done");
	a->alloc_fails = false;
	CHECK(a->securitypriv.dot11DefKeylen[0] == 5 && a->rx_key_removes == 0 && t_cmd_run(a) == 0 && cam_used(a) == 5,
	      "a removal without its command took something away");
}

/*
 * An AP that runs CCMP, with two stations, its group key at key ID 1 and WEP
 * keys left at key IDs 1 and 2 from when WEP was its cipher. Default keys and
 * group keys are at the CAM entry of their key ID (rtw_camid_alloc()).
 */
static void test_ap(void)
{
	_adapter *a = fresh(WIFI_FW_AP_STATE);
	struct security_priv *sec = &a->securitypriv;
	u8 k[16], w1[16], w2[16], g1[16], p1[16], p2[16];

	key_fill(k, 11);
	wep_cam_key(w1, k, 5);
	key_fill(k, 12);
	wep_cam_key(w2, k, 5);
	key_fill(g1, 13);
	key_fill(p1, 14);
	key_fill(p2, 15);
	put_shared(a, 1, _WEP40_, w1);
	put_shared(a, 2, _WEP40_, w2);
	wep_slot(a, 1, w1, 5);
	wep_slot(a, 2, w2, 5);
	sec->dot11PrivacyAlgrthm = _AES_;
	sec->dot118021XGrpPrivacy = _AES_;
	put_pairwise(a, &sta1, 0, _AES_, p1);
	put_pairwise(a, &sta2, 0, _AES_, p2);
	put_shared(a, 1, _AES_, g1);
	memcpy(sec->dot118021XGrpKey[1].skey, g1, 16);
	sec->grp_key_in_place = BIT(1);
	sec->dot118021XGrpKeyid = 1;
	sec->binstallGrpkey = _TRUE;
	sec->group_key_in_hw = _TRUE;
	CHECK(cam_used(a) == 4 && cam_has(a, null_addr, 1, true, _AES_, g1) && cam_has(a, null_addr, 2, true, _WEP40_, w2),
	      "the AP's CAM is not as set up (%u entries)", cam_used(a));

	/* key ID 1 holds the group key the AP transmits with: refused, nothing changes */
	CHECK(rtw_shared_key_delete(a, 1, true, true) == -EOPNOTSUPP && t_cmd_run(a) == 0 &&
	      sec->dot11DefKeylen[1] == 5 && cam_used(a) == 4, "the AP's current group key is taken away");

	/* the WEP key of key ID 2: its entry goes, the stations' pairwise entries and the group key stay */
	CHECK(rtw_shared_key_delete(a, 2, true, true) == 0 && wep_slot_empty(a, 2) && t_cmd_run(a) == 1,
	      "the AP's WEP key of key ID 2 under CCMP is not taken away");
	CHECK(cam_count(a, null_addr, 2, true) == 0, "the WEP key of key ID 2 stays in the AP's CAM");
	CHECK(cam_has(a, sta1.cmn.mac_addr, 0, false, _AES_, p1) && cam_has(a, sta2.cmn.mac_addr, 0, false, _AES_, p2),
	      "a station's pairwise entry went with the AP's WEP key");
	CHECK(cam_has(a, null_addr, 1, true, _AES_, g1) && cam_used(a) == 3 && sec->group_key_in_hw == _TRUE,
	      "the AP's group key went with a WEP key");
}

/* An AP that runs WEP: its stations' WEP pairwise entries stay when a default key goes */
static void test_ap_wep(void)
{
	_adapter *a = fresh(WIFI_FW_AP_STATE);
	struct security_priv *sec = &a->securitypriv;
	u8 k[16], w[4][16];
	u32 i;

	sec->dot11PrivacyAlgrthm = _WEP40_;
	sec->dot118021XGrpPrivacy = _WEP40_;
	sec->dot11PrivacyKeyIndex = 0;
	for (i = 0; i < 4; i++) {
		key_fill(k, (u8)(16 + i));
		wep_cam_key(w[i], k, 5);
		put_shared(a, (u8)i, _WEP40_, w[i]);
		wep_slot(a, i, w[i], 5);
	}
	/* rtw_ap_wep_pk_setting(): the transmit key, under each station's address */
	put_pairwise(a, &sta1, 0, _WEP40_, w[0]);
	put_pairwise(a, &sta2, 0, _WEP40_, w[0]);

	CHECK(rtw_shared_key_delete(a, 2, true, true) == 0 && wep_slot_empty(a, 2) && t_cmd_run(a) == 1,
	      "the WEP AP's key ID 2 is not taken away");
	CHECK(cam_count(a, null_addr, 2, true) == 0, "the WEP AP's key ID 2 stays in the CAM");
	CHECK(cam_has(a, sta1.cmn.mac_addr, 0, false, _WEP40_, w[0]) && cam_has(a, sta2.cmn.mac_addr, 0, false, _WEP40_, w[0]),
	      "a station's WEP pairwise entry went with a default key");
	CHECK(rtw_shared_key_delete(a, 0, true, true) == -EOPNOTSUPP && t_cmd_run(a) == 0 && cam_used(a) == 5,
	      "the WEP AP's transmit key is taken away");
}

/* the set-key command queued n-th, before the command thread runs it */
static struct setkey_parm *queued_key(_adapter *a, unsigned int n)
{
	return n < a->cmdpriv.n ? (struct setkey_parm *)a->cmdpriv.queued[n]->parmbuf : NULL;
}

/* rtw_set_key() for key ID kid wrote nothing: no command, none run in place, the replacement's RX switch ended */
static bool set_key_refused(_adapter *a, sint kid, bool enqueue)
{
	unsigned int ends = a->rx_switch_ends, direct = a->setkey_direct;
	u8 mask = a->securitypriv.key_mask;

	return rtw_set_key(a, &a->securitypriv, kid, 0, enqueue) == _FAIL && a->cmdpriv.n == 0 &&
	       a->setkey_direct == direct && a->rx_switch_ends == ends + 1 && a->securitypriv.key_mask == mask;
}

/*
 * A station under CCMP, its group key at key ID 1, WEP keys left in the
 * table at key IDs 0 and 2. Key IDs 0, 2 and 3 hold no group key: no entry
 * is written for them, under CCMP, from bytes that are not a key of it (the
 * zeroes of an empty key ID would decrypt group frames anyone made). Key ID
 * 3 is the case of a WEP key added to that association with the default key
 * flag left set: it holds a WEP key, not a CCMP key.
 */
static void test_set_key_empty(void)
{
	u8 w0[16], w2[16], ptk[16], gtk[16], k[16];
	_adapter *a = sta_ccmp(w0, w2, ptk, gtk);
	struct security_priv *sec = &a->securitypriv;
	unsigned int used = cam_used(a);
	struct setkey_parm *p;

	sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	key_fill(k, 5);
	memcpy(sec->dot11DefKey[3].skey, k, 13);
	sec->dot11DefKeylen[3] = 13;

	CHECK(set_key_refused(a, 0, true), "an entry is written for key ID 0, which holds no CCMP key");
	CHECK(set_key_refused(a, 2, true), "an entry is written for key ID 2, which holds no CCMP key");
	CHECK(set_key_refused(a, 3, true), "an entry is written for key ID 3, which holds a WEP key and no CCMP key");
	CHECK(set_key_refused(a, 3, false), "an entry is written in place for key ID 3, which holds no CCMP key");
	CHECK(cam_count(a, bssid, 3, true) == 0 && cam_used(a) == used, "the CAM took an entry for an empty key ID");

	/* the group key in place: its entry, of its cipher, with its bytes */
	CHECK(rtw_set_key(a, sec, 1, 0, _TRUE) == _SUCCESS && a->cmdpriv.n == 1, "no command for the group key");
	p = queued_key(a, 0);
	CHECK(p && p->keyid == 1 && p->algorithm == _AES_ && !p->remove && !memcmp(p->key, gtk, 16),
	      "the group key's command is not its key");
	CHECK(t_cmd_run(a) == 1 && cam_has(a, bssid, 1, true, _AES_, gtk) && cam_used(a) == used,
	      "the group key's entry is not as written");

	/* a management group key ID is no key ID of the CAM */
	sec->grp_key_in_place |= (u8)BIT(4);
	CHECK(rtw_shared_key_cam_cipher(sec, 4) == _NO_PRIVACY_, "key ID 4 has a CAM cipher");
	sec->dot118021XGrpPrivacy = _TKIP_;
	CHECK(rtw_shared_key_cam_cipher(sec, 1) == _TKIP_ && rtw_shared_key_cam_cipher(sec, 2) == _NO_PRIVACY_,
	      "a TKIP group key's key ID is not typed TKIP, or an empty one is");
	sec->dot118021XGrpPrivacy = _NO_PRIVACY_;
	CHECK(rtw_shared_key_cam_cipher(sec, 1) == _NO_PRIVACY_, "an entry has a cipher with no group cipher");
}

/*
 * WEP: each key's entry is of the key's own length, whatever the default
 * key's is, and a key ID without a key gets none. Static WEP goes by the
 * interface's cipher, dynamic WEP (802.1X) by the group cipher.
 */
static void test_set_key_wep(void)
{
	u8 k[16], w0[16], w1[16], w2[16];
	_adapter *a;
	struct security_priv *sec;
	struct setkey_parm *p;
	unsigned int dyn;

	for (dyn = 0; dyn < 2; dyn++) {
		a = fresh(STA_STATE);
		sec = &a->securitypriv;
		if (dyn) {
			sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
			sec->dot118021XGrpPrivacy = _WEP104_;
			sec->dot11PrivacyAlgrthm = _NO_PRIVACY_;
		} else {
			sec->dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
			sec->dot11PrivacyAlgrthm = _WEP40_;
			sec->dot118021XGrpPrivacy = _NO_PRIVACY_;
		}
		key_fill(k, 6);
		wep_cam_key(w0, k, 5);
		key_fill(k, 7);
		wep_cam_key(w1, k, 13);
		key_fill(k, 8);
		wep_cam_key(w2, k, 5);
		memcpy(sec->dot11DefKey[0].skey, w0, 5);
		sec->dot11DefKeylen[0] = 5;
		memcpy(sec->dot11DefKey[1].skey, w1, 13);
		sec->dot11DefKeylen[1] = 13;
		memcpy(sec->dot11DefKey[2].skey, w2, 5);
		sec->dot11DefKeylen[2] = 5;

		CHECK(rtw_set_key(a, sec, 0, 1, _TRUE) == _SUCCESS && rtw_set_key(a, sec, 1, 0, _TRUE) == _SUCCESS &&
		      rtw_set_key(a, sec, 2, 0, _TRUE) == _SUCCESS && a->cmdpriv.n == 3, "no command for a WEP key (%u)", dyn);
		p = queued_key(a, 0);
		CHECK(p && p->algorithm == _WEP40_ && p->set_tx && !memcmp(p->key, w0, 16), "WEP key 0 is not WEP-40 (%u)", dyn);
		p = queued_key(a, 1);
		CHECK(p && p->algorithm == _WEP104_ && !memcmp(p->key, w1, 16), "WEP key 1 is not WEP-104 (%u)", dyn);
		p = queued_key(a, 2);
		CHECK(p && p->algorithm == _WEP40_ && !memcmp(p->key, w2, 16), "WEP key 2 is not WEP-40 (%u)", dyn);
		CHECK(sec->key_mask == (BIT(0) | BIT(1) | BIT(2)), "the keys to restore are 0x%x (%u)", sec->key_mask, dyn);
		CHECK(t_cmd_run(a) == 3 && cam_has(a, bssid, 1, true, _WEP104_, w1) &&
		      cam_has(a, bssid, 1, false, _WEP104_, w1) && cam_has(a, bssid, 2, true, _WEP40_, w2),
		      "the WEP entries are not as written (%u)", dyn);

		CHECK(set_key_refused(a, 3, true), "an entry is written for key ID 3, which holds no WEP key (%u)", dyn);
		CHECK(cam_count(a, bssid, 3, true) == 0 && cam_count(a, bssid, 3, false) == 0,
		      "the CAM took an entry for an empty WEP key ID (%u)", dyn);
	}
}

/*
 * An AP's keys, as its set-key requests (cfg80211 and the legacy ioctl) leave
 * the state when they hand the key ID to rtw_set_key(); the AP builds no
 * command of its own. A WPA or RSN BSS: the group key in the group cipher,
 * its key ID marked as holding it (rtw_group_key_reinstall()), the transmit
 * key. A WEP BSS: each default key of its own length. A key ID that holds
 * none gets no command, nor does a WEP key while the BSS is not WEP yet.
 */
static void test_ap_set_key(void)
{
	static const u8 ciphers[] = { _AES_, _TKIP_ };
	u8 g[16], k[16], w0[16], w3[16];
	_adapter *a;
	struct security_priv *sec;
	struct setkey_parm *p;
	unsigned int c;

	for (c = 0; c < 2; c++) {
		a = fresh(WIFI_FW_AP_STATE);
		sec = &a->securitypriv;
		key_fill(g, (u8)(21 + c));
		sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		sec->grp_key_in_place = BIT(1);
		memcpy(sec->dot118021XGrpKey[1].skey, g, 16);
		sec->dot118021XGrpPrivacy = ciphers[c];
		sec->dot118021XGrpKeyid = 1;
		sec->dot11PrivacyAlgrthm = ciphers[c];

		CHECK(rtw_set_key(a, sec, 1, 1, _TRUE) == _SUCCESS && a->cmdpriv.n == 1,
		      "no command for the AP's group key (cipher %u)", ciphers[c]);
		p = queued_key(a, 0);
		CHECK(p && p->keyid == 1 && p->set_tx && p->algorithm == ciphers[c] && !memcmp(p->key, g, 16),
		      "the AP's group key's command is not its key (cipher %u)", ciphers[c]);
		CHECK(t_cmd_run(a) == 1 && cam_has(a, null_addr, 1, true, ciphers[c], g) && cam_used(a) == 1,
		      "the AP's group key's entry is not as written (cipher %u)", ciphers[c]);
		CHECK(set_key_refused(a, 2, true) && cam_used(a) == 1,
		      "an entry is written for the AP's key ID 2, which holds no group key (cipher %u)", ciphers[c]);
	}

	/* a WEP BSS: the transmit key at key ID 0 is WEP-104, key ID 3 holds a WEP-40 key, 1 and 2 none */
	a = fresh(WIFI_FW_AP_STATE);
	sec = &a->securitypriv;
	key_fill(k, 23);
	wep_cam_key(w0, k, 13);
	key_fill(k, 24);
	wep_cam_key(w3, k, 5);
	memcpy(sec->dot11DefKey[3].skey, w3, 5);
	sec->dot11DefKeylen[3] = 5;
	/* the legacy ioctl's key of set_tx 0 before the transmit key: the BSS is not WEP yet */
	CHECK(set_key_refused(a, 3, true), "an entry is written for a WEP key while the AP's BSS is not WEP");

	sec->dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
	sec->dot11PrivacyAlgrthm = _WEP104_;
	sec->dot118021XGrpPrivacy = _WEP104_;
	sec->dot11PrivacyKeyIndex = 0;
	memcpy(sec->dot11DefKey[0].skey, w0, 13);
	sec->dot11DefKeylen[0] = 13;
	CHECK(rtw_set_key(a, sec, 3, 0, _TRUE) == _SUCCESS && rtw_set_key(a, sec, 0, 1, _TRUE) == _SUCCESS &&
	      a->cmdpriv.n == 2, "no command for a WEP key of the AP");
	p = queued_key(a, 0);
	CHECK(p && p->keyid == 3 && !p->set_tx && p->algorithm == _WEP40_ && !memcmp(p->key, w3, 16),
	      "the AP's WEP key 3 is not WEP-40 with its bytes");
	p = queued_key(a, 1);
	CHECK(p && p->keyid == 0 && p->set_tx && p->algorithm == _WEP104_ && !memcmp(p->key, w0, 16),
	      "the AP's transmit key is not WEP-104 with its bytes");
	CHECK(sec->key_mask == (BIT(0) | BIT(3)), "the AP's keys to restore are 0x%x", sec->key_mask);
	CHECK(t_cmd_run(a) == 2 && cam_has(a, null_addr, 3, true, _WEP40_, w3) && cam_has(a, null_addr, 0, true, _WEP104_, w0) &&
	      cam_used(a) == 2, "the WEP AP's entries are not as written");
	CHECK(set_key_refused(a, 1, true) && cam_used(a) == 2, "an entry is written for the WEP AP's empty key ID 1");
}

/* the removal command of set_stakey_hdl() for addr, its CAM side */
static void stakey_clear(_adapter *a, const u8 *addr, bool pairwise_only)
{
	struct set_stakey_parm p;

	memset(&p, 0, sizeof(p));
	memcpy(p.addr, addr, ETH_ALEN);
	p.algorithm = _NO_PRIVACY_;
	p.pairwise_only = pairwise_only ? 1 : 0;
	stakey_remove(a, &p);
}

/*
 * A station's pairwise key taken away ("none") while it stays associated:
 * its entry goes, and nothing else under the AP's address, the second
 * entries of the WEP default keys (not group entries either) included. A
 * station that left: every entry under the address.
 */
static void test_stakey_remove(void)
{
	u8 w0[16], w2[16], ptk[16], gtk[16], u[4][16], k[16];
	_adapter *a;
	u8 i;

	/* WEP, static or dynamic: no pairwise key, four default keys with two entries each */
	a = fresh(STA_STATE);
	a->securitypriv.dot11PrivacyAlgrthm = _WEP104_;
	for (i = 0; i < 4; i++) {
		key_fill(k, (u8)(20 + i));
		wep_cam_key(u[i], k, 13);
		put_shared(a, i, _WEP104_, u[i]);
		wep_slot(a, i, u[i], 13);
	}
	stakey_clear(a, bssid, true);
	CHECK(cam_used(a) == 8, "a WEP station's pairwise none took %u of its 8 entries", 8 - cam_used(a));
	for (i = 0; i < 4; i++)
		CHECK(cam_has(a, bssid, i, false, _WEP104_, u[i]) && cam_has(a, bssid, i, true, _WEP104_, u[i]),
		      "WEP key %u lost an entry to a pairwise none", i);

	/* CCMP, a WEP key left at key ID 2: the pairwise entry alone */
	a = sta_ccmp(w0, w2, ptk, gtk);
	stakey_clear(a, bssid, true);
	CHECK(cam_count(a, bssid, 0, false) == 0, "the pairwise entry stays after its none");
	CHECK(cam_used(a) == 4 && cam_has(a, bssid, 2, false, _WEP104_, w2) && cam_has(a, bssid, 2, true, _WEP104_, w2) &&
	      cam_has(a, bssid, 1, true, _AES_, gtk) && cam_has(a, bssid, 0, true, _WEP40_, w0),
	      "a pairwise none took another entry under the AP's address");

	/* the station left: every entry under the address */
	a = sta_ccmp(w0, w2, ptk, gtk);
	stakey_clear(a, bssid, false);
	CHECK(cam_used(a) == 0, "%u entries stay under the address of a station that left", cam_used(a));

	/* an AP: one station's pairwise key, the other's and the group key stay */
	a = fresh(WIFI_FW_AP_STATE);
	a->securitypriv.dot11PrivacyAlgrthm = _AES_;
	key_fill(k, 30);
	put_pairwise(a, &sta1, 0, _AES_, k);
	put_pairwise(a, &sta2, 0, _AES_, ptk);
	put_shared(a, 1, _AES_, gtk);
	stakey_clear(a, sta1.cmn.mac_addr, true);
	CHECK(cam_count(a, sta1.cmn.mac_addr, 0, false) == 0 && cam_has(a, sta2.cmn.mac_addr, 0, false, _AES_, ptk) &&
	      cam_used(a) == 2, "an AP's pairwise none took the wrong entries");
}

/*
 * An AP keys more stations than its CAM has entries for (the four default
 * key entries are kept apart). Past the last free entry each station's key is
 * refused (no entry: the caller keeps the key off the hardware) with no
 * kernel warning, and the line saying so comes at most once per 5 s, however
 * many stations ask. An entry given back takes the next station's key.
 */
static void test_cam_full(void)
{
	_adapter *a = fresh(WIFI_FW_AP_STATE | WIFI_FW_ASSOC_SUCCESS);
	static struct sta_info st[40];
	unsigned int i, given = 0, refused = 0, w0 = t_warnings, l0;
	s16 ids[40];
	bool used;

	memset(st, 0, sizeof(st));
	/* past any window an earlier line opened */
	t_jiffies += 6 * HZ;
	l0 = t_no_room;
	for (i = 0; i < 40; i++) {
		memcpy(st[i].cmn.mac_addr, (u8 []){ 0x02, 0x10, 0x20, 0x30, 0x40, (u8)i }, ETH_ALEN);
		ids[i] = rtw_camid_alloc(a, &st[i], 0, 0, &used);
		if (ids[i] >= 0)
			given++;
		else
			refused++;
		t_jiffies++;
	}
	CHECK(given == 28 && refused == 12, "a CAM of 32 entries gave %u station keys an entry and refused %u, not 28 and 12",
	      given, refused);
	for (i = 0; i < 28; i++)
		CHECK(ids[i] == (s16)(i + 4), "station key %u got entry %d, not %u", i, ids[i], i + 4);
	CHECK(t_warnings == w0, "a full CAM gave %u kernel warnings", t_warnings - w0);
	CHECK(t_no_room - l0 == 1, "12 refusals within 5 s gave %u lines, not 1", t_no_room - l0);

	/* a refusal in a later window says so again, once */
	t_jiffies += 6 * HZ;
	CHECK(rtw_camid_alloc(a, &st[39], 0, 0, &used) < 0, "a full CAM gave an entry");
	CHECK(rtw_camid_alloc(a, &st[38], 0, 0, &used) < 0, "a full CAM gave an entry");
	CHECK(t_no_room - l0 == 2, "a refusal 6 s later gave %u lines in all, not 2", t_no_room - l0);
	CHECK(t_warnings == w0, "a full CAM gave %u kernel warnings", t_warnings - w0);

	/* an entry given back takes the next key */
	rtw_camid_free(a, (u8)ids[5]);
	CHECK(rtw_camid_alloc(a, &st[39], 0, 0, &used) == ids[5], "the entry given back was not taken");
	CHECK(t_no_room - l0 == 2, "a key that found room gave a line");
}

int main(void)
{
	test_cam_full();
	test_set_key_empty();
	test_stakey_remove();
	test_set_key_wep();
	test_ap_set_key();
	test_sta_stale_wep();
	test_sta_other_cipher_entry();
	test_sta_dynamic_wep();
	test_sta_no_command();
	test_ap();
	test_ap_wep();
	CHECK(t_lock_errors == 0, "%u CAM lock errors", t_lock_errors);
	CHECK(t_warnings == 0, "%u warnings", t_warnings);
	printf("key-cam-test: %u checks, %u failures\n", checks, failures);
	return failures ? 1 : 0;
}
