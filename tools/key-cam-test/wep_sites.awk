# SPDX-License-Identifier: GPL-2.0
#
# The WEP key requests of cfg80211 (os_dep/linux/ioctl_cfg80211.c), which the
# host build does not compile: each refuses a WEP key for a WPA or RSN
# association or BSS in place (rtw_wep_key_add_refused(), -EOPNOTSUPP)
# before it writes anything, the station's while it is joined or being
# joined, the AP's while its BSS is up. A key it takes is written by
# rtw_set_key() from the slot it filled, the station's and the AP's; so is the
# AP's group key, once its key ID and the ciphers hold it. Neither is written
# from the request's own bytes and cipher (cam_writers.awk).
#
# The lines are matched whole, in order, between the start of the WEP branch
# and the first write of a cipher; each AP write once, after the line that
# completes the state it is written from.
#
# The TX key ID of static WEP set alone (cfg80211_rtw_set_default_key(), and
# rtw_wx_set_enc() of os_dep/linux/ioctl_linux.c with a key ID and no key):
# an AP's group-addressed frames follow it, rtw_wep_tx_key_refresh() after the
# TX key ID and the cipher are set (key_cam_mi_test).
#
# 802.1X dynamic WEP is not supported: a WEP key of one station (a pairwise
# key, with that station's address) is refused before anything is done with
# it, by cfg80211 (cfg80211_rtw_add_key(), a station's and an AP's), by the
# WEXT extended set-key request (rtw_wx_set_enc_ext()) and by the AP's
# private set-key ioctl (rtw_set_encryption()). A station took it as a default
# key and sent unicast under the TX key ID's key, the key every station of
# the BSS holds; an AP dropped it and answered 0. Static WEP (default keys,
# no station address) is not refused. The refusal is -EINVAL, never
# -EOPNOTSUPP: a WEXT client (wpa_supplicant -Dwext, through cfg80211's
# wext-compat in the default build) reads -EOPNOTSUPP as "try SIOCSIWENCODE"
# and installs the key as default key 0, then makes it the TX key.
#
# The WEXT supplicant interface's WEP key (wpa_set_encryption(), legacy
# ioctls) is refused on a WPA or RSN link (rtw_wx_wep_refused()) before it
# begins a setting: it would switch the link's ciphers to WEP.

function want(site, n, line) {
	text[site, n] = line
	if (n > len[site])
		len[site] = n
}

function g_want(s, i, line) {
	g_text[s, i] = line
	if (i > g_len[s])
		g_len[s] = i
}

BEGIN {
	fn["sta"] = "static int rtw_cfg80211_set_encryption(struct net_device *dev, struct ieee_param *param)"
	br["sta"] = "\tif (strcmp(param->u.crypt.alg, \"WEP\") == 0) {"
	want("sta", 1, "\t\tif (check_fwstate(pmlmepriv, _FW_LINKED | _FW_UNDER_LINKING) == _TRUE &&")
	want("sta", 2, "\t\t    rtw_wep_key_add_refused(psecuritypriv)) {")
	want("sta", 3, "\t\t\tret = -EOPNOTSUPP;")
	want("sta", 4, "\t\t\tgoto exit;")

	fn["ap"] = "static int rtw_cfg80211_ap_set_encryption(struct net_device *dev, struct ieee_param *param)"
	br["ap"] = "\tif (strcmp(param->u.crypt.alg, \"WEP\") == 0 && (psta == NULL)) {"
	want("ap", 1, "\t\tif (padapter->mlmeextpriv.bstart_bss && rtw_wep_key_add_refused(psecuritypriv)) {")
	want("ap", 2, "\t\t\tret = -EOPNOTSUPP;")
	want("ap", 3, "\t\t\tgoto exit;")

	first_write = "\t\tif (psecuritypriv->bWepDefaultKeyIdxSet == 0) {"

	# the AP's writes: the WEP key once its slot holds it (the transmit key), the group key once the ciphers name it
	after["wep"] = "\t\tpsecuritypriv->dot11DefKeylen[wep_key_idx] = wep_key_len;"
	wr["wep"] = "\t\trtw_set_key(padapter, psecuritypriv, wep_key_idx, 1, _TRUE);"
	after["grp"] = "\t\t\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot118021XGrpPrivacy;/* !!! */"
	wr["grp"] = "\t\t\trtw_set_key(padapter, psecuritypriv, param->u.crypt.idx, 1, _TRUE);"

	# the TX key ID set alone, then the AP's broadcast entry written from it
	set_line["defkey"] = "\t\tpsecuritypriv->bWepDefaultKeyIdxSet = 1;"
	refresh_line["defkey"] = "\t\trtw_wep_tx_key_refresh(padapter);"
	set_line["wxenc"] = "\t\t\t\tpadapter->securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;"
	refresh_line["wxenc"] = "\t\t\trtw_wep_tx_key_refresh(padapter);"

	# a WEP key of one station: refused, these lines in a row, before the line that hands the request on
	g_fn["addkey"] = "static int cfg80211_rtw_add_key(struct wiphy *wiphy, struct net_device *ndev"
	g_want("addkey", 1, "\tif (strcmp(alg_name, \"WEP\") == 0 && param->u.crypt.set_tx == 1) {")
	g_want("addkey", 2, "\t\tret = -EINVAL;")
	g_want("addkey", 3, "\t\tgoto addkey_end;")
	g_after["addkey"] = "\t\tparam->u.crypt.set_tx = 1; /* for wpa/wpa2 pairwise key */"
	g_before["addkey"] = "\t\tret = rtw_cfg80211_set_encryption(ndev, param);"
	g_fn["wxext"] = "static int rtw_wx_set_enc_ext(struct net_device *dev,"
	g_want("wxext", 1, "\tif (pext->alg == IW_ENCODE_ALG_WEP && !(pext->ext_flags & IW_ENCODE_EXT_GROUP_KEY) &&")
	g_want("wxext", 2, "\t    !is_broadcast_mac_addr((u8 *)pext->addr.sa_data) && !is_zero_mac_addr((u8 *)pext->addr.sa_data))")
	g_want("wxext", 3, "\t\treturn -EINVAL;")
	g_after["wxext"] = "\t\treturn -EINVAL;"
	g_before["wxext"] = "\tparam = (struct ieee_param *)rtw_malloc(param_len);"
	g_fn["apenc"] = "static int rtw_set_encryption(struct net_device *dev, struct ieee_param *param, u32 param_len)"
	# by the station's address, before the station is looked up: an unknown one would end the request with 0
	g_want("apenc", 1, "\tif (strcmp(param->u.crypt.alg, \"WEP\") == 0 && !is_broadcast_mac_addr(param->sta_addr)) {")
	g_want("apenc", 2, "\t\tret = -EINVAL;")
	g_want("apenc", 3, "\t\tgoto exit;")
	g_after["apenc"] = "\tif (!rtw_key_len_covers(param->u.crypt.alg, param->u.crypt.key_len)) {"
	g_before["apenc"] = "\t\tpsta = rtw_get_stainfo_session(pstapriv, param->sta_addr, &sta_session);"

	# a WEP key through the WEXT supplicant interface on a WPA or RSN link: refused before a setting is begun
	# (rtw_wx_set_enc(), which the host test compiles, is held by ../wext-setter-test)
	g_fn["wpaset"] = "static int wpa_set_encryption(struct net_device *dev, struct ieee_param *param, u32 param_len)"
	g_want("wpaset", 1, "\t\tif (rtw_wx_wep_refused(padapter)) {")
	g_want("wpaset", 2, "\t\t\tret = -EOPNOTSUPP;")
	g_want("wpaset", 3, "\t\t\tgoto exit;")
	g_after["wpaset"] = "\t\twep_key_len = rtw_wep_key_len(wep_key_len);"
	g_before["wpaset"] = "\t\trtw_sec_next_setting(padapter);"
}

$0 == fn["sta"] { site = "sta"; inb = 0; next }
$0 == fn["ap"] { site = "ap"; inb = 0; next }
/^static int cfg80211_rtw_set_default_key\(/ { site = "defkey"; next }
/^static int rtw_wx_set_enc\(struct net_device \*dev,/ { site = "wxenc"; next }
$0 == g_fn["addkey"] { site = "addkey"; next }
$0 == g_fn["wxext"] { site = "wxext"; next }
$0 == g_fn["apenc"] { site = "apenc"; next }
$0 == g_fn["wpaset"] { site = "wpaset"; next }
/^}/ { site = ""; inb = 0; next }

# a refusal, whole, after the request is known for one it refuses and before it is handed on or a setting begun
site == "addkey" || site == "wxext" || site == "apenc" || site == "wpaset" {
	if ($0 == g_after[site])
		g_ready[site] = 1
	if (g_ready[site] && !g_done[site]) {
		if ($0 == g_text[site, g_at[site] + 1]) {
			if (++g_at[site] == g_len[site])
				g_done[site] = 1
		} else
			g_at[site] = $0 == g_text[site, 1] ? 1 : 0
	}
	if ($0 == g_before[site] && !g_seen[site]++)
		g_ok[site] = g_done[site]
	next
}

# the TX key ID set alone: the AP's broadcast entry follows (rtw_wep_tx_key_refresh())
site == "defkey" || site == "wxenc" {
	if (index($0, set_line[site]) == 1)
		tx_set[site] = 1
	else if ($0 == refresh_line[site] && tx_set[site])
		refreshed[site]++
	next
}

site == "ap" {
	for (w in wr) {
		if ($0 == after[w])
			ready[w] = 1
		else if ($0 == wr[w]) {
			if (ready[w])
				wrote[w]++
			else
				early[w] = 1
		}
	}
}

site != "" && !inb && $0 == br[site] { inb = 1; at = 1; next }

site != "" && inb {
	if (at <= len[site] && $0 == text[site, at]) {
		at++
		if (at > len[site])
			ok[site] = 1
		next
	}
	if (at > 1 && at <= len[site])
		at = 1
	if ($0 == first_write || index($0, "psecuritypriv->dot11") || index($0, "psecuritypriv->ndis"))
		inb = 0
}

END {
	bad = 0
	if (!ok["sta"]) {
		print "wiring: rtw_cfg80211_set_encryption() takes a WEP key for a WPA or RSN association that is joined or being joined"
		bad = 1
	}
	if (!ok["ap"]) {
		print "wiring: rtw_cfg80211_ap_set_encryption() takes a WEP key for a WPA or RSN BSS that is up"
		bad = 1
	}
	if (wrote["wep"] != 1 || early["wep"]) {
		print "wiring: rtw_cfg80211_ap_set_encryption() does not write its WEP key once, as the transmit key, through rtw_set_key() from the slot it filled"
		bad = 1
	}
	if (wrote["grp"] != 1 || early["grp"]) {
		print "wiring: rtw_cfg80211_ap_set_encryption() does not write its group key once through rtw_set_key(), after the key ID and the ciphers hold it"
		bad = 1
	}
	if (refreshed["defkey"] != 1) {
		print "wiring: cfg80211_rtw_set_default_key() sets the TX key ID of an AP's static WEP without rtw_wep_tx_key_refresh()"
		bad = 1
	}
	if (refreshed["wxenc"] != 1) {
		print "wiring: rtw_wx_set_enc() sets the TX key ID of an AP's static WEP without rtw_wep_tx_key_refresh()"
		bad = 1
	}
	if (!g_ok["addkey"]) {
		print "wiring: cfg80211_rtw_add_key() does not refuse a WEP key of one station with -EINVAL before it hands the request on (802.1X dynamic WEP)"
		bad = 1
	}
	if (!g_ok["wxext"]) {
		print "wiring: rtw_wx_set_enc_ext() does not refuse a WEP key of one station with -EINVAL before it hands the request on (802.1X dynamic WEP)"
		bad = 1
	}
	if (!g_ok["apenc"]) {
		print "wiring: rtw_set_encryption() does not refuse a WEP key of one station with -EINVAL before it hands the request on (802.1X dynamic WEP)"
		bad = 1
	}
	if (!g_ok["wpaset"]) {
		print "wiring: wpa_set_encryption() takes a WEP key on a WPA or RSN link, or refuses it after it began a setting"
		bad = 1
	}
	exit bad
}
