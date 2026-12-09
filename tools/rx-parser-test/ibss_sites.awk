# SPDX-License-Identifier: GPL-2.0
#
# An ad-hoc (IBSS) network and its keys. No host test compiles these places.
# Run by "make wiring" over os_dep/linux/ioctl_cfg80211.c,
# os_dep/linux/ioctl_linux.c and core/rtw_ioctl_set.c.
#
# The driver puts no pairwise and no group key in place for an ad-hoc network;
# static WEP keys are the only keys it has there. A network that asks for
# more must not be joined open, with its data in the clear or under keys of
# zeroes:
# - cfg80211_rtw_join_ibss() refuses a join that asks for privacy without
#   static WEP keys in the request (rtw_ibss_privacy_keyed()), and a join
#   that brings an RSN or a WPA element for the network's beacon
#   (rtw_ies_have_wpa(); test_ie.c runs it): wpa_supplicant sends a WPA-None
#   network's join with the element and without the privacy flag. Both
#   before it sets anything;
# - the static WEP keys of a join are in place before the join goes out
#   (rtw_cfg80211_ibss_wep_keys(), after the open settings of the join and
#   before rtw_set_802_11_ssid(); its refusal ends the join): the kernel
#   hands them to add_key only once the network is joined, and until then the
#   network would be chosen or started without privacy and its frames sent
#   in the clear. rtw_cfg80211_ibss_wep_keys() checks every key before it
#   writes one, puts each in place as add_key does, and makes the TX key the
#   default one;
# - rtw_set_802_11_ssid() and rtw_set_802_11_bssid(), the entries every join
#   goes through, refuse an ad-hoc network with WPA selected
#   (rtw_adhoc_wpa()), before they take the lock;
# - rtw_cfg80211_set_encryption() and wpa_set_encryption() refuse a key that
#   is not a WEP key for an ad-hoc network, behind the WEP branch and ahead
#   of the 802.1X one: a key that is not put in place is not reported as set.

function bad(msg)
{
	printf "FAIL ibss-sites: %s:%d: %s\n", FILENAME, FNR, msg > "/dev/stderr"
	failed = 1
}

function trim(s)
{
	sub(/^[ \t]+/, "", s)
	sub(/[ \t]+$/, "", s)
	return s
}

BEGIN {
	want["keyed"] = "{|#if defined(RTW_IBSS_PARAMS_HAS_WEP_KEYS) && RTW_IBSS_PARAMS_HAS_WEP_KEYS|return params->wep_keys != NULL;|#else|return false;|#endif|}"
	want["wpa"] = "{|return check_fwstate(&padapter->mlmepriv, WIFI_ADHOC_STATE | WIFI_ADHOC_MASTER_STATE) == _TRUE|&& padapter->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X;|}"
	# rtw_cfg80211_ibss_wep_keys(): no keys, nothing; every key checked (WEP-40 or WEP-104, the TX key
	# one of them); each key put in place as add_key does; the TX key made the default one
	nwep = split("#if defined(RTW_IBSS_PARAMS_HAS_WEP_KEYS) && RTW_IBSS_PARAMS_HAS_WEP_KEYS" \
		"@if (!params->wep_keys)@return 0;" \
		"@if (k->key && k->key_len && k->key_len != 5 && k->key_len != 13)@return -EINVAL;" \
		"@if (params->wep_tx_key < 0 || params->wep_tx_key >= WEP_KEYS)@return -EINVAL;" \
		"@k = &params->wep_keys[params->wep_tx_key];@if (!k->key || !k->key_len)@return -EINVAL;" \
		"@if (!k->key || !k->key_len)@continue;" \
		"@psecuritypriv->dot11PrivacyAlgrthm = k->key_len == 13 ? _WEP104_ : _WEP40_;" \
		"@psecuritypriv->dot118021XGrpPrivacy = psecuritypriv->dot11PrivacyAlgrthm;" \
		"@_rtw_memcpy(psecuritypriv->dot11DefKey[i].skey, k->key, k->key_len);" \
		"@psecuritypriv->dot11DefKeylen[i] = k->key_len;" \
		"@rtw_set_key(padapter, psecuritypriv, i, 0, _TRUE);" \
		"@i = params->wep_tx_key;" \
		"@psecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;" \
		"@psecuritypriv->dot11PrivacyKeyIndex = i;" \
		"@psecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen[i] == 13 ? _WEP104_ : _WEP40_;" \
		"@psecuritypriv->dot118021XGrpPrivacy = psecuritypriv->dot11PrivacyAlgrthm;" \
		"@#endif@return 0;", wep, "@")
}

FNR == 1 {
	fn = ""
}

/^static bool rtw_ibss_privacy_keyed\(const struct cfg80211_ibss_params \*params\)$/ { fn = "keyed"; body = ""; next }
/^static bool rtw_adhoc_wpa\(_adapter \*padapter\)$/ { fn = "wpa"; body = ""; next }
/^static int cfg80211_rtw_join_ibss\(/ { fn = "join"; r = 0; w = 0; k = 0; next }
/^static int rtw_cfg80211_ibss_wep_keys\(_adapter \*padapter, const struct cfg80211_ibss_params \*params\)$/ { fn = "wep"; s = 0; wrote = 0; next }
/^u8 rtw_set_802_11_(ssid|bssid)\(/ { fn = "set"; r = 0; next }
/^static int (rtw_cfg80211_set_encryption|wpa_set_encryption)\(/ { fn = "key"; r = 0; next }

fn == "keyed" || fn == "wpa" {
	body = body (body == "" ? "" : "|") trim($0)
	if ($0 == "}") {
		if (body != want[fn])
			bad((fn == "keyed" ? "rtw_ibss_privacy_keyed()" : "rtw_adhoc_wpa()") " is not: " want[fn])
		else
			helpers++
		fn = ""
	}
	next
}

fn == "join" {
	t = trim($0)
	if (t == "if (params->privacy && !rtw_ibss_privacy_keyed(params)) {")
		r = 1
	else if (r == 1)
		r = (t == "ret = -EOPNOTSUPP;") ? 2 : 0
	else if (r == 2)
		r = (t == "goto exit;") ? 3 : 0
	if (t == "if (rtw_ies_have_wpa(params->ie, params->ie_len)) {")
		w = 1
	else if (w == 1)
		w = (t == "ret = -EOPNOTSUPP;") ? 2 : 0
	else if (w == 2)
		w = (t == "goto exit;") ? 3 : 0
	if (t ~ /^rtw_ps_deny\(/ || t ~ /^psecuritypriv->[A-Za-z0-9_]+ = / || index(t, "rtw_set_802_11_ssid(")) {
		if (r != 3)
			bad("cfg80211_rtw_join_ibss() goes on with a join that asks for privacy without asking rtw_ibss_privacy_keyed() and leaving first")
		if (w != 3)
			bad("cfg80211_rtw_join_ibss() goes on with a join that brings an RSN or a WPA element without asking rtw_ies_have_wpa() and leaving first")
	}
	# the static WEP keys: after every setting the join writes, their refusal heeded, before the join goes out
	if (t == "ret = rtw_cfg80211_ibss_wep_keys(padapter, params);") {
		if (k != 0)
			bad("cfg80211_rtw_join_ibss() puts the static WEP keys in place twice")
		k = 1
	} else if (k == 1)
		k = (t == "if (ret) {") ? 2 : -1
	else if (k == 2)
		k = (t == "rtw_sec_assoc_abandoned(padapter);") ? 3 : -1
	else if (k == 3)
		k = (t == "goto cancel_ps_deny;") ? 4 : -1
	if (k == -1) {
		bad("cfg80211_rtw_join_ibss() goes on with a join whose static WEP keys rtw_cfg80211_ibss_wep_keys() refused")
		k = -2
	}
	if (k != 0 && (t ~ /^psecuritypriv->[A-Za-z0-9_]+ = / || t ~ /^rtw_sec_next_assoc\(/ || t ~ /^ret = rtw_cfg80211_set_auth_type\(/ || t ~ /^rtw_set_802_11_authentication_mode\(/))
		bad("cfg80211_rtw_join_ibss() writes the open settings of the join over its static WEP keys")
	if (index(t, "rtw_set_802_11_ssid(") && k != 4)
		bad("cfg80211_rtw_join_ibss() lets the join go out before its static WEP keys are in place")
	if ($0 == "}") {
		if (r == 3 && w == 3 && k == 4)
			joins++
		fn = ""
	}
	next
}

# the helper: these lines in this order, and no key or setting written before the last check
fn == "wep" {
	t = trim($0)
	if (t == "return -EINVAL;" && wrote)
		bad("rtw_cfg80211_ibss_wep_keys() checks a key after it wrote one: a refused join leaves keys behind")
	if (t ~ /^psecuritypriv->/ || t ~ /^_rtw_memcpy\(/ || t ~ /^rtw_set_key\(/)
		wrote = 1
	if (s < nwep && t == wep[s + 1])
		s++
	if ($0 == "}") {
		if (s != nwep)
			bad("rtw_cfg80211_ibss_wep_keys() lacks, or has out of order: " wep[s + 1])
		else
			wepfns++
		fn = ""
	}
	next
}

fn == "set" {
	t = trim($0)
	if (t == "if (rtw_adhoc_wpa(padapter)) {")
		r = 1
	else if (r == 1)
		r = (t == "status = _FAIL;") ? 2 : 0
	else if (r == 2)
		r = (t == "goto exit;") ? 3 : 0
	if (t == "_enter_critical_bh(&pmlmepriv->lock, &irqL);" && r != 3)
		bad("a join entry goes on for an ad-hoc network with WPA selected: rtw_adhoc_wpa() is not asked, or its answer not heeded, before the lock")
	if ($0 == "}") {
		if (r == 3)
			sets++
		fn = ""
	}
	next
}

fn == "key" {
	t = trim($0)
	if (t == "if (check_fwstate(pmlmepriv, WIFI_ADHOC_STATE | WIFI_ADHOC_MASTER_STATE) == _TRUE) {")
		r = 1
	else if (r == 1)
		r = (t == "ret = -EOPNOTSUPP;") ? 2 : 0
	else if (r == 2)
		r = (t == "goto exit;") ? 3 : 0
	if (index(t, "dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) { /* 802_1x */")) {
		if (r != 3)
			bad("a set-key handler takes a key that is not a WEP key for an ad-hoc network: it puts none in place there")
		else
			keys++
	}
	if ($0 == "}")
		fn = ""
	next
}

END {
	if (helpers != 2 || wepfns != 1 || joins != 1 || sets != 2 || keys != 2) {
		printf "FAIL ibss-sites: %d of 2 helpers, %d of 1 static WEP key helper, %d of 1 cfg80211 join, %d of 2 join entries, %d of 2 set-key handlers found as they should be\n", \
			helpers, wepfns, joins, sets, keys > "/dev/stderr"
		failed = 1
	}
	exit failed
}
