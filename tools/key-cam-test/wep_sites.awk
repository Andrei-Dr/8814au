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

function want(site, n, line) {
	text[site, n] = line
	if (n > len[site])
		len[site] = n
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
}

$0 == fn["sta"] { site = "sta"; inb = 0; next }
$0 == fn["ap"] { site = "ap"; inb = 0; next }
/^static int cfg80211_rtw_set_default_key\(/ { site = "defkey"; next }
/^static int rtw_wx_set_enc\(struct net_device \*dev,/ { site = "wxenc"; next }
/^}/ { site = ""; inb = 0; next }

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
	exit bad
}
