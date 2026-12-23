// SPDX-License-Identifier: GPL-2.0
/*
 * WEXT setter tests: usage wext_setter_test [group]
 *
 * The groups (all by default):
 *   poc     the six bytes dd ff 00 50 f2 04 through SIOCSIWGENIE: a vendor
 *           element that claims 255 bytes in a buffer of 6
 *   bounds  every length of a WPS element, whole and cut short, alone and
 *           behind another element
 *   short   requests shorter than an element header
 *   mfp     an RSN element with an invalid management frame protection
 *   multi   WPA, RSN and WPS elements in one run, in either order
 *   auth    wpa_set_auth_algs() with no algorithm it knows
 *   enc     rtw_wx_set_enc() with a key index past the four keys
 *   setenc  rtw_set_encryption() (the legacy hostapd interface): the clear of
 *           a default key takes it out of the table and the CAM; the key a
 *           BSS that is up transmits with, and its ciphers, stay; a WEP key
 *           of one station is refused, a station that is not there too
 *   scan    the WPS elements a scanned network's event hands out
 *
 * A request the handler refuses writes no setting and begins none: the
 * setting epoch (rtw_sec_epoch.h) is as it was, so a reset queued for the
 * last link still clears it, and one queued after is not stamped past.
 */
#include "wext_shim.h"

unsigned long t_getter_warnings;
struct t_point t_points[T_MAX_POINTS];
unsigned int t_npoints;

#include "setters_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s: ", __FILE__, __LINE__, #cond); \
			fprintf(stderr, __VA_ARGS__); \
			fputc('\n', stderr); \
		} \
	} while (0)

static struct net_device t_dev;

/* a fresh interface: no settings, no link, no reset owed */
static _adapter *fresh(void)
{
	memset(&t_dev, 0, sizeof(t_dev));
	t_dev.priv.pwrctl.rf_pwrstate = rf_on;
	return &t_dev.priv;
}

/* SIOCSIWGENIE: the element run is in a buffer of exactly its length */
static int set_ie(_adapter *a, const u8 *ie, unsigned int n)
{
	char *p = malloc(n ? n : 1);
	int ret;

	memcpy(p, ie, n);
	ret = rtw_set_wpa_ie(a, p, (unsigned short)n);
	free(p);
	return ret;
}

struct snap {
	struct security_priv sec;
	struct rtw_sec_epoch epoch;
	u32 fw_state;
	unsigned int resets;
};

static void snap(const _adapter *a, struct snap *s)
{
	s->sec = a->securitypriv;
	s->epoch = a->sec_epoch;
	s->fw_state = a->mlmepriv.fw_state;
	s->resets = a->state_resets;
}

/* nothing written, no setting begun, no state cleared */
static int unchanged(const _adapter *a, const struct snap *s)
{
	return !memcmp(&a->securitypriv, &s->sec, sizeof(s->sec)) &&
	       !memcmp(&a->sec_epoch, &s->epoch, sizeof(s->epoch)) &&
	       a->mlmepriv.fw_state == s->fw_state && a->state_resets == s->resets;
}

/* a link ended before the request: its reset is queued and owed */
static u32 link_ended(_adapter *a)
{
	return rtw_sec_reset_queued(&a->sec_epoch);
}

static const u8 wps_oui[4] = { 0x00, 0x50, 0xf2, 0x04 };

/* WPA2-PSK, CCMP: version 1, group CCMP, one pairwise CCMP, one AKM PSK, capabilities */
static const u8 rsn_ccmp_psk[22] = {
	0x30, 0x14, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04,
	0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x00, 0x00
};

static unsigned int put_wps(u8 *b, unsigned int len)
{
	unsigned int i;

	b[0] = 0xdd;
	b[1] = (u8)len;
	for (i = 0; i < len; i++)
		b[2 + i] = i < 4 ? wps_oui[i] : (u8)(0x40 + i);
	return 2 + len;
}

static void test_poc(void)
{
	static const u8 poc[6] = { 0xdd, 0xff, 0x00, 0x50, 0xf2, 0x04 };
	_adapter *a = fresh();
	struct snap s;

	snap(a, &s);
	CHECK(set_ie(a, poc, sizeof(poc)) == -EINVAL, "the 6-byte PoC is taken");
	CHECK(unchanged(a, &s), "the 6-byte PoC wrote a setting or began one (wps_ie_len %d)",
	      a->securitypriv.wps_ie_len);
	CHECK(a->securitypriv.wps_ie_len == 0 && !(a->mlmepriv.fw_state & WIFI_UNDER_WPS),
	      "the PoC's element is kept for the association request");
}

static void test_bounds(void)
{
	u8 b[MAX_WPA_IE_LEN + 8];
	unsigned int len, n, cut;
	struct snap s;

	/* a whole WPS element of every length that fits in a request */
	for (len = 0; 2 + len <= MAX_WPA_IE_LEN; len++) {
		_adapter *a = fresh();
		int ret;

		n = put_wps(b, len);
		ret = set_ie(a, b, n);
		if (n < RSN_HEADER_LEN) {
			CHECK(ret < 0, "a %u-byte request is taken", n);
			continue;
		}
		CHECK(ret == 0, "a whole vendor element of length %u is refused (%d)", len, ret);
		if (len >= 4) {
			CHECK(a->securitypriv.wps_ie_len == (int)n && !memcmp(a->securitypriv.wps_ie, b, n) &&
			      (a->mlmepriv.fw_state & WIFI_UNDER_WPS),
			      "the WPS element of length %u is not kept as handed over (kept %d bytes)",
			      len, a->securitypriv.wps_ie_len);
		} else {
			CHECK(a->securitypriv.wps_ie_len == 0 && !(a->mlmepriv.fw_state & WIFI_UNDER_WPS),
			      "a vendor element of length %u, too short for the WPS OUI, is kept as WPS", len);
		}
	}

	/* every WPS element cut short by every amount: refused, nothing written */
	for (len = 4; 2 + len <= MAX_WPA_IE_LEN; len++) {
		n = put_wps(b, len);
		for (cut = 1; cut <= len; cut++) {
			_adapter *a = fresh();

			if (n - cut < RSN_HEADER_LEN)
				break;
			snap(a, &s);
			CHECK(set_ie(a, b, n - cut) == -EINVAL, "a WPS element of length %u in %u bytes is taken",
			      len, n - cut);
			CHECK(unchanged(a, &s), "a WPS element of length %u in %u bytes wrote or began a setting",
			      len, n - cut);
		}
	}

	/* an RSN element alone: its settings are written, as a setting of the next association */
	{
		_adapter *a = fresh();

		CHECK(set_ie(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)) == 0, "an RSN element is refused");
		CHECK(a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X &&
		      a->securitypriv.ndisauthtype == Ndis802_11AuthModeWPA2PSK &&
		      a->securitypriv.dot11PrivacyAlgrthm == _AES_ && a->securitypriv.dot118021XGrpPrivacy == _AES_ &&
		      !memcmp(a->securitypriv.supplicant_ie, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)),
		      "the RSN element's settings are not written");
		CHECK(a->sec_epoch.writes_open == 1 && a->rcr_am_off == 1 && a->securitypriv.wps_ie_len == 0,
		      "the RSN element began no connect, or left a WPS element");
	}

	/* another element and a whole WPS element behind it: the WPS element is found and kept */
	b[0] = 0x7f;	/* extended capabilities */
	b[1] = 8;
	memset(b + 2, 0, 8);
	n = 10 + put_wps(b + 10, 20);
	{
		_adapter *a = fresh();

		CHECK(set_ie(a, b, n) == 0, "an element + WPS is refused");
		CHECK(a->securitypriv.wps_ie_len == 22 && !memcmp(a->securitypriv.wps_ie, b + 10, 22) &&
		      (a->mlmepriv.fw_state & WIFI_UNDER_WPS) && a->sec_epoch.writes_open == 1,
		      "the WPS element behind another element is not kept");
	}

	/* the same with the WPS element cut short by one byte, or with one byte left over: refused */
	{
		_adapter *a = fresh();

		snap(a, &s);
		CHECK(set_ie(a, b, n - 1) == -EINVAL, "an element + a WPS element cut by one byte is taken");
		CHECK(unchanged(a, &s), "an element + a cut WPS element wrote or began a setting");
		a = fresh();
		snap(a, &s);
		b[n] = 0xdd;
		CHECK(set_ie(a, b, n + 1) == -EINVAL, "an element + WPS + one byte is taken");
		CHECK(unchanged(a, &s), "an element + WPS + one byte wrote or began a setting");
	}
}

static void test_short(void)
{
	static const u8 b[3] = { 0x30, 0x01, 0x01 };
	unsigned int n;

	for (n = 1; n < RSN_HEADER_LEN; n++) {
		_adapter *a = fresh();
		struct snap s;
		u32 stamp = link_ended(a);

		snap(a, &s);
		CHECK(set_ie(a, b, n) == -EINVAL, "a %u-byte request is taken", n);
		CHECK(unchanged(a, &s), "a refused %u-byte request began a setting (writes_open %u, resets %u)",
		      n, a->sec_epoch.writes_open, a->state_resets);
		/* the last link's reset clears its settings when its turn comes */
		CHECK(rtw_sec_reset_due(&a->sec_epoch, stamp), "the last link's reset is void after a refused request");
		/* and the reset of a link that ends later is not stamped past */
		stamp = link_ended(a);
		CHECK(rtw_sec_reset_due(&a->sec_epoch, stamp), "a later link's reset is void after a refused request");
	}
}

static void test_mfp(void)
{
	u8 b[sizeof(rsn_ccmp_psk)];
	_adapter *a = fresh();
	struct snap s;
	u32 stamp = link_ended(a);

	memcpy(b, rsn_ccmp_psk, sizeof(b));
	b[20] = 0x40;	/* MFPR without MFPC */
	snap(a, &s);
	CHECK(set_ie(a, b, sizeof(b)) == -EINVAL, "an invalid MFP setting is taken");
	CHECK(unchanged(a, &s), "an invalid MFP setting wrote or began a setting");
	CHECK(rtw_sec_reset_due(&a->sec_epoch, stamp), "the last link's reset is void after a refused element");

	/* MFPC and MFPR: taken */
	a = fresh();
	b[20] = 0xc0;
	CHECK(set_ie(a, b, sizeof(b)) == 0 && a->securitypriv.mfp_opt == MFP_REQUIRED, "MFP required is not taken");
}

/* WPA-PSK, TKIP: the WPA OUI and type, version 1, group TKIP, one pairwise TKIP, one AKM PSK */
static const u8 wpa_tkip_psk[24] = {
	0xdd, 0x16, 0x00, 0x50, 0xf2, 0x01, 0x01, 0x00, 0x00, 0x50, 0xf2, 0x02,
	0x01, 0x00, 0x00, 0x50, 0xf2, 0x02, 0x01, 0x00, 0x00, 0x50, 0xf2, 0x02
};

/* a run of up to three elements, end to end */
static unsigned int run3(u8 *b, const u8 *e1, unsigned int n1, const u8 *e2, unsigned int n2,
			 const u8 *e3, unsigned int n3)
{
	memcpy(b, e1, n1);
	memcpy(b + n1, e2, n2);
	if (n3)
		memcpy(b + n1 + n2, e3, n3);
	return n1 + n2 + n3;
}

/* the element alone in supplicant_ie, nothing of the run behind it */
static int supplicant_is(const _adapter *a, const u8 *e, unsigned int n)
{
	static const u8 zero[sizeof(a->securitypriv.supplicant_ie)];

	return !memcmp(a->securitypriv.supplicant_ie, e, n) &&
	       !memcmp(a->securitypriv.supplicant_ie + n, zero, sizeof(zero) - n);
}

/*
 * wpa_supplicant hands SIOCSIWGENIE every element of its association
 * request in one run: the WPA or RSN element, a WPS element, others. Each
 * element is found in the run wherever it sits, as the cfg80211 path finds
 * it: RSN behind WPA and WPA behind RSN alike, the RSN element's settings
 * winning when both are there.
 */
static void test_multi(void)
{
	u8 wps[22], b[3 * MAX_WPA_IE_LEN];
	unsigned int nw = put_wps(wps, 20), n, order;

	for (order = 0; order < 2; order++) {
		_adapter *a = fresh();

		/* RSN + WPS, and WPS + RSN */
		n = order ? run3(b, wps, nw, rsn_ccmp_psk, sizeof(rsn_ccmp_psk), NULL, 0)
			  : run3(b, rsn_ccmp_psk, sizeof(rsn_ccmp_psk), wps, nw, NULL, 0);
		CHECK(set_ie(a, b, n) == 0, "RSN and WPS (order %u) are refused", order);
		CHECK(a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X &&
		      a->securitypriv.ndisauthtype == Ndis802_11AuthModeWPA2PSK &&
		      a->securitypriv.dot11PrivacyAlgrthm == _AES_ && a->securitypriv.dot118021XGrpPrivacy == _AES_,
		      "the RSN element next to a WPS element (order %u) is not parsed (auth %u, privacy %u)",
		      order, a->securitypriv.dot11AuthAlgrthm, a->securitypriv.dot11PrivacyAlgrthm);
		CHECK(supplicant_is(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)),
		      "the RSN element next to a WPS element (order %u) is not kept alone", order);
		CHECK(a->securitypriv.wps_ie_len == (int)nw && !memcmp(a->securitypriv.wps_ie, wps, nw) &&
		      (a->mlmepriv.fw_state & WIFI_UNDER_WPS) && a->sec_epoch.writes_open == 1 && a->rcr_am_off == 1,
		      "RSN and WPS (order %u): the WPS element is not kept, or no setting is begun", order);

		/* WPA + RSN, and RSN + WPA: both parsed, the RSN element's settings in force */
		a = fresh();
		n = order ? run3(b, rsn_ccmp_psk, sizeof(rsn_ccmp_psk), wpa_tkip_psk, sizeof(wpa_tkip_psk), NULL, 0)
			  : run3(b, wpa_tkip_psk, sizeof(wpa_tkip_psk), rsn_ccmp_psk, sizeof(rsn_ccmp_psk), NULL, 0);
		CHECK(set_ie(a, b, n) == 0, "WPA and RSN (order %u) are refused", order);
		CHECK(a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X &&
		      a->securitypriv.ndisauthtype == Ndis802_11AuthModeWPA2PSK &&
		      a->securitypriv.dot11PrivacyAlgrthm == _AES_ && a->securitypriv.dot118021XGrpPrivacy == _AES_ &&
		      supplicant_is(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)),
		      "WPA and RSN (order %u): the RSN element's settings are not the ones in force (auth type %u)",
		      order, a->securitypriv.ndisauthtype);

		/* WPA + WPS, and WPS + WPA */
		a = fresh();
		n = order ? run3(b, wps, nw, wpa_tkip_psk, sizeof(wpa_tkip_psk), NULL, 0)
			  : run3(b, wpa_tkip_psk, sizeof(wpa_tkip_psk), wps, nw, NULL, 0);
		CHECK(set_ie(a, b, n) == 0, "WPA and WPS (order %u) are refused", order);
		CHECK(a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X &&
		      a->securitypriv.ndisauthtype == Ndis802_11AuthModeWPAPSK &&
		      a->securitypriv.dot11PrivacyAlgrthm == _TKIP_ && a->securitypriv.dot118021XGrpPrivacy == _TKIP_ &&
		      supplicant_is(a, wpa_tkip_psk, sizeof(wpa_tkip_psk)) && a->securitypriv.wps_ie_len == (int)nw,
		      "the WPA element next to a WPS element (order %u) is not parsed or not kept alone", order);
	}

	/* RSN alone: as before */
	{
		_adapter *a = fresh();

		CHECK(set_ie(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)) == 0 &&
		      a->securitypriv.ndisauthtype == Ndis802_11AuthModeWPA2PSK &&
		      supplicant_is(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)) && a->securitypriv.wps_ie_len == 0,
		      "an RSN element alone is not parsed as before");
	}

	/* a shorter element after a longer one: nothing of the longer one is left behind it */
	{
		/* RSN with two pairwise suites (CCMP, TKIP) and replay counters in its capabilities: 26 bytes */
		static const u8 rsn_long[26] = {
			0x30, 0x18, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x02, 0x00, 0x00, 0x0f, 0xac, 0x04,
			0x00, 0x0f, 0xac, 0x02, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x0c, 0x00
		};
		_adapter *a = fresh();

		CHECK(set_ie(a, wpa_tkip_psk, sizeof(wpa_tkip_psk)) == 0 &&
		      set_ie(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)) == 0 &&
		      supplicant_is(a, rsn_ccmp_psk, sizeof(rsn_ccmp_psk)),
		      "an RSN element after a WPA element leaves the WPA element's tail behind it");
		a = fresh();
		CHECK(set_ie(a, rsn_long, sizeof(rsn_long)) == 0 &&
		      set_ie(a, wpa_tkip_psk, sizeof(wpa_tkip_psk)) == 0 &&
		      supplicant_is(a, wpa_tkip_psk, sizeof(wpa_tkip_psk)),
		      "a WPA element after a longer RSN element leaves the RSN element's tail behind it");
	}

	/* WPS, then an RSN element with an invalid MFP setting: refused, nothing written or begun */
	{
		u8 r[sizeof(rsn_ccmp_psk)];
		_adapter *a = fresh();
		struct snap s;

		memcpy(r, rsn_ccmp_psk, sizeof(r));
		r[20] = 0x40;	/* MFPR without MFPC */
		n = run3(b, wps, nw, r, sizeof(r), NULL, 0);
		snap(a, &s);
		CHECK(set_ie(a, b, n) == -EINVAL, "an invalid MFP setting behind a WPS element is taken");
		CHECK(unchanged(a, &s), "an invalid MFP setting behind a WPS element wrote or began a setting");
	}
}

static void test_auth(void)
{
	static const u32 bad[] = { 0, 0x8, 0x10, 0x80000000u };
	unsigned int i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		_adapter *a = fresh();
		struct snap s;
		u32 stamp = link_ended(a);

		snap(a, &s);
		CHECK(wpa_set_auth_algs(&t_dev, bad[i]) == -EINVAL, "algorithms 0x%x are taken", bad[i]);
		CHECK(unchanged(a, &s), "refused algorithms 0x%x began a setting (writes_open %u)",
		      bad[i], a->sec_epoch.writes_open);
		CHECK(rtw_sec_reset_due(&a->sec_epoch, stamp), "the last link's reset is void after algorithms 0x%x",
		      bad[i]);
	}

	{
		_adapter *a = fresh();

		CHECK(wpa_set_auth_algs(&t_dev, AUTH_ALG_OPEN_SYSTEM) == 0 &&
		      a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_Open && a->sec_epoch.writes_open,
		      "open system is not taken as a setting of the next association");
		a = fresh();
		CHECK(wpa_set_auth_algs(&t_dev, AUTH_ALG_LEAP) == 0, "LEAP is refused");
		a = fresh();
		CHECK(wpa_set_auth_algs(&t_dev, AUTH_ALG_SHARED_KEY) == 0 &&
		      a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_Shared, "shared key is not taken");
	}
}

static int set_enc(u16 flags, u16 len, const char *key)
{
	struct iw_request_info info = { 0 };
	union iwreq_data w = { .encoding = { .flags = flags, .length = len } };
	char buf[16] = { 0 };

	memcpy(buf, key, len);
	return rtw_wx_set_enc(&t_dev, &info, &w, buf);
}

static void test_enc(void)
{
	unsigned int idx;

	for (idx = WEP_KEYS + 1; idx <= IW_ENCODE_INDEX; idx++) {
		_adapter *a = fresh();
		struct snap s;
		u32 stamp = link_ended(a);

		snap(a, &s);
		CHECK(set_enc((u16)idx, 5, "abcde") == -EINVAL, "key index %u is taken", idx);
		CHECK(unchanged(a, &s), "refused key index %u began a setting (writes_open %u)",
		      idx, a->sec_epoch.writes_open);
		CHECK(rtw_sec_reset_due(&a->sec_epoch, stamp), "the last link's reset is void after key index %u", idx);
		CHECK(a->add_wep_calls == 0, "a key of index %u is installed", idx);
	}

	/*
	 * A WPA or RSN association joined or being joined, or a WPA or RSN BSS
	 * that is up: no request is taken (a key, a key ID alone, encryption
	 * off). Each would switch the link's ciphers to WEP or to none and write
	 * key ID 0 under the BSSID over the pairwise key's CAM entry. Nothing
	 * written, no setting begun.
	 */
	{
		static const u32 states[] = { WIFI_STATION_STATE | _FW_LINKED, WIFI_STATION_STATE | _FW_UNDER_LINKING,
					      WIFI_AP_STATE };
		static const struct { u16 flags, len; const char *what; } reqs[] = {
			{ 1 | IW_ENCODE_OPEN, 5, "a key" },
			{ 1 | IW_ENCODE_RESTRICTED, 13, "a shared-key key" },
			{ 0, 5, "a key of the TX key ID" },
			{ 2 | IW_ENCODE_OPEN, 0, "a key ID alone" },
			{ IW_ENCODE_DISABLED, 0, "encryption off" },
		};
		unsigned int st, r;

		for (st = 0; st < sizeof(states) / sizeof(states[0]); st++)
			for (r = 0; r < sizeof(reqs) / sizeof(reqs[0]); r++) {
				_adapter *a = fresh();
				struct snap s;
				int ret;

				a->mlmepriv.fw_state = states[st];
				a->mlmeextpriv.bstart_bss = (states[st] & WIFI_AP_STATE) != 0;
				a->securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
				a->securitypriv.dot11PrivacyAlgrthm = _AES_;
				a->securitypriv.dot118021XGrpPrivacy = _AES_;
				a->securitypriv.dot11DefKeylen[1] = 5;
				snap(a, &s);
				ret = set_enc(reqs[r].flags, reqs[r].len, "abcdefghijklm");
				CHECK(ret == -EOPNOTSUPP, "%s on a WPA or RSN link (state 0x%x) is answered %d",
				      reqs[r].what, states[st], ret);
				CHECK(unchanged(a, &s) && a->add_wep_calls == 0 && a->tx_key_refreshes == 0,
				      "%s on a WPA or RSN link (state 0x%x) changed something", reqs[r].what, states[st]);
			}
	}

	/* a WEP link takes a key as before: static WEP is set on a link of its own */
	{
		_adapter *a = fresh();
		int ret;

		a->mlmepriv.fw_state = WIFI_STATION_STATE | _FW_LINKED;
		a->securitypriv.dot11PrivacyAlgrthm = _WEP40_;
		a->securitypriv.dot118021XGrpPrivacy = _WEP40_;
		ret = set_enc(1 | IW_ENCODE_OPEN, 5, "abcde");
		CHECK(ret == 0 && a->add_wep_calls == 1, "a key on a WEP link is answered %d (%u keys added)",
		      ret, a->add_wep_calls);
	}

	for (idx = 0; idx <= WEP_KEYS; idx++) {
		_adapter *a = fresh();

		CHECK(set_enc((u16)idx | IW_ENCODE_OPEN, 5, "abcde") == 0 && a->add_wep_calls == 1 &&
		      a->sec_epoch.writes_open && a->tx_key_refreshes == 0,
		      "key index %u is not taken as a setting of the next association", idx);
	}

	/*
	 * a key ID given alone (no key bytes) names the TX key: an AP's broadcast CAM entry follows it
	 * (rtw_wep_tx_key_refresh(), once, after the key ID and the cipher it holds are in place)
	 */
	for (idx = 1; idx <= WEP_KEYS; idx++) {
		static const u8 lens[] = { 5, 13 };
		unsigned int l;

		for (l = 0; l < sizeof(lens); l++) {
			_adapter *a = fresh();

			a->securitypriv.dot11DefKeylen[idx - 1] = lens[l];
			CHECK(set_enc((u16)idx | IW_ENCODE_OPEN, 0, "") == 0 && a->tx_key_refreshes == 1 &&
			      a->tx_key_refresh_idx == idx - 1 && a->tx_key_refresh_alg == (lens[l] == 5 ? _WEP40_ : _WEP104_),
			      "key ID %u given alone (a %u-byte key) does not refresh the TX key (%u calls, ID %u, cipher %u)",
			      idx, lens[l], a->tx_key_refreshes, a->tx_key_refresh_idx, a->tx_key_refresh_alg);
		}
	}

	/* a key index with the encryption turned off is not looked at */
	{
		_adapter *a = fresh();

		CHECK(set_enc(IW_ENCODE_DISABLED | 9, 0, "") == 0 &&
		      a->securitypriv.ndisencryptstatus == Ndis802_11EncryptionDisabled,
		      "turning the encryption off with any index is refused");
	}
}

/* the legacy hostapd interface's set-key request for station sta (NULL: a default key, broadcast address) */
static int set_key_sta_seq(const u8 *sta, const char *alg, u8 idx, u8 set_tx, const char *key, u16 key_len,
			   const u8 *seq)
{
	struct ieee_param *p = calloc(1, sizeof(*p) + key_len);
	int ret;

	if (sta)
		memcpy(p->sta_addr, sta, ETH_ALEN);
	else
		memset(p->sta_addr, 0xff, ETH_ALEN);
	snprintf((char *)p->u.crypt.alg, sizeof(p->u.crypt.alg), "%s", alg);
	p->u.crypt.idx = idx;
	p->u.crypt.set_tx = set_tx;
	p->u.crypt.key_len = key_len;
	memcpy(p->u.crypt.key, key, key_len);
	if (seq)
		memcpy(p->u.crypt.seq, seq, sizeof(p->u.crypt.seq));
	ret = rtw_set_encryption(&t_dev, p, sizeof(*p) + key_len);
	free(p);
	return ret;
}

static int set_key_sta(const u8 *sta, const char *alg, u8 idx, u8 set_tx, const char *key, u16 key_len)
{
	return set_key_sta_seq(sta, alg, idx, set_tx, key, key_len, NULL);
}

static int set_key(const char *alg, u8 idx, u8 set_tx, const char *key, u16 key_len)
{
	return set_key_sta(NULL, alg, idx, set_tx, key, key_len);
}

/* key ID idx holds no WEP key: no length, no bytes, out of the mask of keys to restore */
static int wep_slot_empty(const _adapter *a, u32 idx)
{
	static const union Keytype zero;

	return a->securitypriv.dot11DefKeylen[idx] == 0 && !(a->securitypriv.key_mask & BIT(idx)) &&
	       !memcmp(&a->securitypriv.dot11DefKey[idx], &zero, sizeof(zero));
}

/* the CAM command for key ID idx, the n-th made, takes a WEP key and no group key */
static int cam_removed(const _adapter *a, unsigned int n, sint idx)
{
	return n < a->cam_removes && n < T_MAX_CAM && a->cam[n].keyid == idx && a->cam[n].wep &&
	       a->cam[n].algorithm == _NO_PRIVACY_;
}

/* an AP whose BSS is up (up) or about to start, with WEP keys at key IDs 0-3, 0 the transmit key */
static _adapter *wep_ap(bool up)
{
	static const char *const keys[WEP_KEYS] = { "abcde", "fghij", "klmno", "pqrst" };
	_adapter *a = fresh();
	u8 i;

	set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
	for (i = 0; i < WEP_KEYS; i++)
		CHECK(set_key("WEP", i, i == 0, keys[i], 5) == 0, "WEP key %u is refused", i);
	a->mlmeextpriv.bstart_bss = up;
	return a;
}

static void test_setenc(void)
{
	u8 i;
	u16 len;

	/*
	 * A WEP key shorter than the length it is stored with (1-4 bytes are
	 * stored with 5, 6-12 with 13): only the bytes handed over are read,
	 * out of a block of exactly the size the call names (set_key_sta()),
	 * and the slot is zero behind them.
	 */
	for (len = 1; len <= 16; len++) {
		static const char key[16] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f' };
		_adapter *a = fresh();
		u32 stored = len <= 5 ? 5 : 13, j;

		set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
		CHECK(set_key("WEP", 1, 1, key, len) == 0, "a WEP key of %u bytes is refused", len);
		CHECK(a->securitypriv.dot11DefKeylen[1] == stored, "a WEP key of %u bytes is stored with %u",
		      len, a->securitypriv.dot11DefKeylen[1]);
		CHECK(!memcmp(a->securitypriv.dot11DefKey[1].skey, key, len < stored ? len : stored),
		      "a WEP key of %u bytes is not its bytes", len);
		/* zero behind the bytes handed over, and nothing written past the stored length */
		for (j = len < stored ? len : stored; j < sizeof(a->securitypriv.dot11DefKey[1].skey); j++)
			CHECK(a->securitypriv.dot11DefKey[1].skey[j] == 0,
			      "a WEP key of %u bytes has byte %u from behind what was handed over", len, j);
	}

	/*
	 * 802.1X dynamic WEP is not supported: a WEP key of one station is
	 * refused with -EINVAL before the station is looked up, so a station
	 * that is not there (the shim finds none) is refused too, not answered
	 * 0; nothing is written and no setting begun. Up or not.
	 */
	for (i = 0; i < 2; i++) {
		static const u8 sta[ETH_ALEN] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55 };
		_adapter *a = fresh();
		struct snap s;
		int ret;

		set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
		a->mlmeextpriv.bstart_bss = i;
		snap(a, &s);
		ret = set_key_sta(sta, "WEP", 0, 1, "abcde", 5);
		CHECK(ret == -EINVAL, "a WEP key of one station (BSS %s) is answered %d", i ? "up" : "not up", ret);
		CHECK(unchanged(a, &s) && a->set_key_calls == 0 && a->cam_removes == 0,
		      "the refused WEP key of one station changed something");
	}

	/*
	 * A BSS about to start: hostapd clears key IDs 0-3 one request at a
	 * time (hostapd_broadcast_wep_clear()). Every one is gone from the
	 * table and from the CAM, the transmit key too; the ciphers are open
	 * once no WEP key is left.
	 */
	{
		_adapter *a = wep_ap(false);

		for (i = 0; i < WEP_KEYS; i++) {
			CHECK(set_key("none", i, 0, "", 0) == 0, "the clear of key ID %u is refused", i);
			CHECK(wep_slot_empty(a, i), "key ID %u keeps its WEP key after its clear", i);
			CHECK(cam_removed(a, i, i), "no CAM command takes key ID %u away", i);
			if (i < WEP_KEYS - 1)
				CHECK(a->securitypriv.dot11PrivacyAlgrthm == _WEP40_,
				      "the cipher is not WEP with key IDs %u-3 still holding WEP keys", i + 1);
		}
		CHECK(a->cam_removes == WEP_KEYS && a->rx_key_removes == WEP_KEYS,
		      "%u CAM commands and %u removals for four keys", a->cam_removes, a->rx_key_removes);
		CHECK(a->securitypriv.dot11PrivacyAlgrthm == _NO_PRIVACY_ &&
		      a->securitypriv.dot118021XGrpPrivacy == _NO_PRIVACY_ &&
		      a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_Open &&
		      a->securitypriv.ndisencryptstatus == Ndis802_11EncryptionDisabled,
		      "the ciphers are not open once every WEP key is cleared");
	}

	/* one key ID cleared, the transmit key: the others stay, and so does WEP */
	{
		_adapter *a = wep_ap(false);

		CHECK(set_key("none", 0, 0, "", 0) == 0 && wep_slot_empty(a, 0) && cam_removed(a, 0, 0),
		      "the transmit key of a BSS that is not up is not cleared");
		for (i = 1; i < WEP_KEYS; i++)
			CHECK(a->securitypriv.dot11DefKeylen[i] == 5, "key ID %u lost its key to the clear of key ID 0", i);
		CHECK(a->cam_removes == 1 && a->securitypriv.dot11PrivacyAlgrthm == _WEP40_,
		      "the clear of one key ID took more (%u CAM commands, cipher %u)",
		      a->cam_removes, a->securitypriv.dot11PrivacyAlgrthm);
	}

	/*
	 * A BSS that is up: the key it transmits with stays, the clear is
	 * refused; another key ID's key goes. No clear switches it to
	 * plaintext: its ciphers stay as they are.
	 */
	{
		_adapter *a = wep_ap(true);
		struct snap s;

		snap(a, &s);
		CHECK(set_key("none", 0, 0, "", 0) == -EOPNOTSUPP, "the transmit key of a BSS that is up is cleared");
		CHECK(unchanged(a, &s) && a->cam_removes == 0 && a->rx_key_removes == 0,
		      "the refused clear of the transmit key changed something");
		CHECK(set_key("none", 2, 0, "", 0) == 0 && wep_slot_empty(a, 2) && cam_removed(a, 0, 2),
		      "key ID 2 of a BSS that is up is not cleared");
		CHECK(a->securitypriv.dot11DefKeylen[0] == 5 && a->securitypriv.dot11PrivacyAlgrthm == _WEP40_ &&
		      a->securitypriv.dot118021XGrpPrivacy == _WEP40_ &&
		      a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_Auto &&
		      a->securitypriv.ndisencryptstatus == Ndis802_11Encryption1Enabled,
		      "a key clear switched a BSS that is up to plaintext");
	}

	/* a BSS that is up with a WPA cipher: a clear of a key ID that holds nothing changes nothing */
	{
		_adapter *a = fresh();
		struct snap s;

		set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
		a->mlmeextpriv.bstart_bss = 1;
		a->securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		a->securitypriv.dot11PrivacyAlgrthm = _AES_;
		a->securitypriv.dot118021XGrpPrivacy = _AES_;
		a->securitypriv.ndisencryptstatus = Ndis802_11Encryption3Enabled;
		snap(a, &s);
		for (i = 0; i < WEP_KEYS; i++)
			CHECK(set_key("none", i, 0, "", 0) == 0, "the clear of empty key ID %u is refused", i);
		CHECK(unchanged(a, &s) && a->cam_removes == 0, "a clear switched a WPA BSS that is up to plaintext");

		/* its current group key is what it transmits with: refused; an older group key goes */
		a->securitypriv.binstallGrpkey = _TRUE;
		a->securitypriv.dot118021XGrpKeyid = 1;
		a->securitypriv.grp_key_in_place = BIT(1) | BIT(2);
		memset(a->securitypriv.dot118021XGrpKey[1].skey, 0x11, 16);
		memset(a->securitypriv.dot118021XGrpKey[2].skey, 0x22, 16);
		snap(a, &s);
		CHECK(set_key("none", 1, 0, "", 0) == -EOPNOTSUPP && unchanged(a, &s) && a->cam_removes == 0,
		      "the current group key of a BSS that is up is cleared");
		CHECK(set_key("none", 2, 0, "", 0) == 0 && !(a->securitypriv.grp_key_in_place & BIT(2)) &&
		      a->securitypriv.dot118021XGrpKey[2].skey[0] == 0 && a->cam_removes == 1 &&
		      a->cam[0].keyid == 2 && a->cam[0].algorithm == _AES_ && !a->cam[0].wep,
		      "an older group key of a BSS that is up is not taken away");
		CHECK(a->securitypriv.binstallGrpkey == _TRUE && a->securitypriv.dot118021XGrpKey[1].skey[0] == 0x11 &&
		      a->securitypriv.dot11PrivacyAlgrthm == _AES_ && a->securitypriv.dot118021XGrpPrivacy == _AES_,
		      "the clear of an older group key took the current one or the ciphers");
	}

	/*
	 * A WEP key for a WPA or RSN BSS that is up: refused before a setting
	 * is begun, its ciphers, authentication and keys as they were, whether
	 * its group key names the cipher or its beacon's elements alone do
	 * (before the group key is there). A WEP BSS that is up takes one, and
	 * so does a BSS about to start: the key is a setting of the start.
	 */
	{
		static const unsigned int ciphers[] = { _AES_, _TKIP_ };
		_adapter *a;
		struct snap s;
		u8 c, el;

		for (c = 0; c < 2; c++) {
			/* each one names the cipher alone: the pairwise and group key's, the elements' four */
			for (el = 0; el < 6; el++) {
				a = fresh();
				set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
				a->mlmeextpriv.bstart_bss = 1;
				a->securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
				switch (el) {
				case 0:
					a->securitypriv.dot11PrivacyAlgrthm = ciphers[c];
					break;
				case 1:
					a->securitypriv.dot118021XGrpPrivacy = ciphers[c];
					break;
				case 2:
					a->securitypriv.wpa_group_cipher = ciphers[c];
					break;
				case 3:
					a->securitypriv.wpa2_group_cipher = ciphers[c];
					break;
				case 4:
					a->securitypriv.wpa_pairwise_cipher = ciphers[c];
					break;
				default:
					a->securitypriv.wpa2_pairwise_cipher = ciphers[c];
					break;
				}
				snap(a, &s);
				CHECK(set_key("WEP", 1, 1, "abcde", 5) == -EOPNOTSUPP && set_key("WEP", 2, 0, "fghij", 5) == -EOPNOTSUPP &&
				      unchanged(a, &s) && a->set_key_calls == 0,
				      "a WEP key switched a WPA or RSN BSS that is up to WEP (cipher %u, named by %u)", ciphers[c], el);
				a->mlmeextpriv.bstart_bss = 0;
				CHECK(set_key("WEP", 1, 1, "abcde", 5) == 0 && a->set_key_calls == 1 &&
				      a->securitypriv.dot11DefKeylen[1] == 5,
				      "a WEP key of a BSS about to start is refused (cipher %u, named by %u)", ciphers[c], el);
			}
		}

		a = wep_ap(true);
		CHECK(set_key("WEP", 1, 0, "zzzzz", 5) == 0 && a->set_key_calls == WEP_KEYS + 1 &&
		      a->securitypriv.dot11DefKey[1].skey[0] == 'z',
		      "a WEP key of a WEP BSS that is up is refused");
	}

	/* no CAM command can be made: nothing is taken away, no setting is begun, the same clear can be asked again */
	{
		_adapter *a = wep_ap(false);
		struct snap s;
		u32 stamp;

		a->sec_epoch = (struct rtw_sec_epoch){ 0 };
		stamp = link_ended(a);
		snap(a, &s);
		a->cam_cmd_fails = true;
		CHECK(set_key("none", 1, 0, "", 0) == -EAGAIN, "a clear whose CAM command was not made is answered");
		CHECK(unchanged(a, &s) && a->rx_key_removes == 0, "a clear that failed changed something");
		CHECK(rtw_sec_reset_due(&a->sec_epoch, stamp), "the last link's reset is void after a clear that failed");
		a->cam_cmd_fails = false;
		CHECK(set_key("none", 1, 0, "", 0) == 0 && wep_slot_empty(a, 1) && cam_removed(a, 0, 1),
		      "the clear asked again does not take the key away");
	}

	/* nothing to clear: the ciphers of a BSS about to start are open, as before */
	{
		_adapter *a = fresh();

		set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
		a->securitypriv.dot11PrivacyAlgrthm = _WEP104_;
		a->securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
		CHECK(set_key("none", 3, 0, "", 0) == 0 && a->cam_removes == 0 && a->rx_key_removes == 0 &&
		      a->securitypriv.dot11PrivacyAlgrthm == _NO_PRIVACY_ &&
		      a->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_Open && a->sec_epoch.writes_open,
		      "the clear of an empty key ID does not open the ciphers of the next start");
	}
}

/*
 * An AP's keys reach the CAM through rtw_set_key(), from what their key IDs
 * hold. A WEP key given before the transmit key (set_tx 0, the BSS not WEP
 * yet) gets its entry when the transmit key makes the BSS WEP, before the
 * transmit key's, which is written last; one given after gets it at once.
 * The group key of a WPA or RSN BSS goes in the group cipher.
 */
static void test_ap_keys(void)
{
	_adapter *a = fresh();
	struct security_priv *sec = &a->securitypriv;

	set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
	CHECK(set_key("WEP", 0, 0, "abcde", 5) == 0 && set_key("WEP", 2, 0, "0123456789abc", 13) == 0 &&
	      a->set_key_calls == 2 && a->keys_set == 0 && sec->key_mask == 0 &&
	      sec->dot11DefKeylen[0] == 5 && sec->dot11DefKeylen[2] == 13,
	      "a WEP key is written before the BSS is WEP (%u commands)", a->keys_set);
	CHECK(set_key("WEP", 1, 1, "fghij", 5) == 0 && a->keys_set == 3,
	      "the transmit key made %u commands, not 3", a->keys_set);
	CHECK(a->keys_set == 3 &&
	      a->key_set[0].keyid == 0 && !a->key_set[0].set_tx && a->key_set[0].algorithm == _WEP40_ &&
	      a->key_set[1].keyid == 2 && !a->key_set[1].set_tx && a->key_set[1].algorithm == _WEP104_ &&
	      a->key_set[2].keyid == 1 && a->key_set[2].set_tx && a->key_set[2].algorithm == _WEP40_,
	      "the WEP keys given before the transmit key are not written before it, each of its own length");
	CHECK(sec->key_mask == (BIT(0) | BIT(1) | BIT(2)), "the AP's keys to restore are 0x%x", sec->key_mask);
	CHECK(set_key("WEP", 3, 0, "klmno", 5) == 0 && a->keys_set == 4 && a->key_set[3].keyid == 3 &&
	      !a->key_set[3].set_tx && a->key_set[3].algorithm == _WEP40_,
	      "a WEP key given after the transmit key is not written at once");

	a = fresh();
	sec = &a->securitypriv;
	set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
	a->mlmeextpriv.bstart_bss = 1;
	sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
	CHECK(set_key("CCMP", 1, 1, "0123456789abcdef", 16) == 0 && a->keys_set == 1 && a->key_set[0].keyid == 1 &&
	      a->key_set[0].set_tx && a->key_set[0].algorithm == _AES_,
	      "the AP's CCMP group key is not written from its key ID, as the transmit key");

	/*
	 * The group transmit number: the sequence value of the request is the
	 * number the broadcast station's entry holds afterwards, written once,
	 * under the lock a group frame draws it under (rtw_tx_key_group_pn_set()).
	 * A BSS with no such entry takes the key and writes no number.
	 */
	{
		static const u8 seq[8] = { 0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01 };
		struct sta_info bcmc;
		unsigned int takes;

		a = fresh();
		sec = &a->securitypriv;
		memset(&bcmc, 0, sizeof(bcmc));
		bcmc.dot11txpn.val = 0x1111;
		a->bcmc_sta = &bcmc;
		set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
		a->mlmeextpriv.bstart_bss = 1;
		sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		takes = t_tx_key_lock_takes;
		CHECK(set_key_sta_seq(NULL, "CCMP", 1, 1, "0123456789abcdef", 16, seq) == 0 &&
		      bcmc.dot11txpn.val == 0x0102030405060708ULL,
		      "the group transmit number is 0x%llx, not the request's sequence value",
		      (unsigned long long)bcmc.dot11txpn.val);
		CHECK(t_tx_key_lock_takes == takes + 1 && bcmc.sta_xmitpriv.tx_key_lock == 0,
		      "the group transmit number was written outside the key lock or the lock was left taken");

		a = fresh();
		sec = &a->securitypriv;
		set_fwstate(&a->mlmepriv, WIFI_AP_STATE);
		a->mlmeextpriv.bstart_bss = 1;
		sec->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		takes = t_tx_key_lock_takes;
		CHECK(set_key_sta_seq(NULL, "CCMP", 1, 1, "0123456789abcdef", 16, seq) == 0 &&
		      sec->binstallGrpkey == _TRUE && t_tx_key_lock_takes == takes,
		      "a BSS with no broadcast station entry did not take its group key, or took a lock for no number");
	}
}

/* a scanned network's elements behind the fixed fields of a beacon, in an object that ends with them */
static struct wlan_network *scanned(const u8 *ies, u32 n, u32 ielength)
{
	struct wlan_network *w = calloc(1, sizeof(*w));

	w->network.Reserved[0] = BSS_TYPE_BCN;
	memcpy(w->network.IEs, ies, n);
	w->network.IELength = ielength;
	return w;
}

static unsigned int scan_points(struct wlan_network *w)
{
	struct iw_request_info info = { 0 };
	struct iw_event iwe = { 0 };
	char stream[8];
	unsigned int i;

	t_npoints = 0;
	iwe_stream_wps_process(&t_dev.priv, &info, w, stream, stream + sizeof(stream), &iwe);
	for (i = 0; i < t_npoints && i < T_MAX_POINTS; i++)
		CHECK(t_points[i].at >= w->network.IEs &&
		      t_points[i].at + t_points[i].len <= w->network.IEs + w->network.IELength,
		      "an element handed out runs from %td to %td, past the %u bytes the network has",
		      t_points[i].at - w->network.IEs, t_points[i].at + t_points[i].len - w->network.IEs,
		      w->network.IELength);
	return t_npoints;
}

static void test_scan(void)
{
	u8 b[MAX_IE_SZ];
	struct wlan_network *w;
	unsigned int n, len, cut;

	fresh();
	memset(b, 0, sizeof(b));
	n = _FIXED_IE_LENGTH_;
	b[n++] = 0;	/* SSID "x" */
	b[n++] = 1;
	b[n++] = 'x';

	/* a whole WPS element of every length: handed out once, whole */
	for (len = 4; len <= 255; len++) {
		unsigned int m = n + put_wps(b + n, len);

		w = scanned(b, m, m);
		CHECK(scan_points(w) == 1 && t_points[0].at == w->network.IEs + n && t_points[0].len == 2 + len,
		      "a WPS element of length %u is not handed out whole", len);
		free(w);

		/* the same element cut short by every amount: not handed out */
		for (cut = 1; cut <= len + 1; cut++) {
			w = scanned(b, m, m - cut);
			CHECK(scan_points(w) == 0, "a WPS element of length %u cut by %u is handed out", len, cut);
			free(w);
		}
	}

	/* a WPS element that ends the element buffer, claiming more than is left of it */
	{
		unsigned int at = n, left = MAX_IE_SZ - 6 - n;

		while (left) {
			unsigned int e = left > 257 ? (left - 257 >= 2 ? 255 : 200) : left - 2;

			b[at] = 0x7f;	/* extended capabilities: not a vendor element */
			b[at + 1] = (u8)e;
			memset(b + at + 2, 0, e);
			at += 2 + e;
			left -= 2 + e;
		}
		put_wps(b + at, 4);
		b[at + 1] = 0xff;
	}
	w = scanned(b, MAX_IE_SZ, MAX_IE_SZ);
	CHECK(scan_points(w) == 0, "a WPS element past the end of the element buffer is handed out");
	free(w);

	/* a vendor element too short for the OUI, followed by bytes that complete it */
	{
		static const u8 tail[] = { 0xdd, 0x02, 0x00, 0x50, 0xf2, 0x04, 0x01, 0x02, 0x03, 0x04 };

		memcpy(b + n, tail, sizeof(tail));
		w = scanned(b, n + sizeof(tail), n + sizeof(tail));
		CHECK(scan_points(w) == 0, "a 2-byte vendor element is handed out as a WPS element");
		free(w);
	}

	/* two whole WPS elements: both handed out */
	{
		unsigned int m = n + put_wps(b + n, 10);

		m += put_wps(b + m, 30);
		w = scanned(b, m, m);
		CHECK(scan_points(w) == 2 && t_points[1].len == 32, "two WPS elements are not both handed out");
		free(w);
	}

	/* fewer bytes than the fixed fields of a beacon: nothing is read */
	for (len = 0; len < _FIXED_IE_LENGTH_; len++) {
		w = scanned(b, 0, len);
		CHECK(scan_points(w) == 0, "a %u-byte beacon hands out an element", len);
		free(w);
	}
}

static const struct {
	const char *name;
	void (*run)(void);
} groups[] = {
	{ "poc", test_poc }, { "bounds", test_bounds }, { "short", test_short }, { "mfp", test_mfp },
	{ "multi", test_multi }, { "auth", test_auth }, { "enc", test_enc }, { "setenc", test_setenc },
	{ "scan", test_scan }, { "apkeys", test_ap_keys },
};

int main(int argc, char **argv)
{
	unsigned int i, ran = 0;

	for (i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
		if (argc > 1 && strcmp(argv[1], groups[i].name))
			continue;
		groups[i].run();
		ran++;
	}
	if (!ran) {
		fprintf(stderr, "no group %s\n", argv[1]);
		return 2;
	}
	printf("wext_setter_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
