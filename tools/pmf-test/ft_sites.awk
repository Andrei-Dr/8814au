# SPDX-License-Identifier: GPL-2.0
#
# Fast transition (CONFIG_RTW_80211R) places that go by the rules of
# rtw_pmf.h, which no build of this tree compiles. Run by "make ft-sites"
# over core/rtw_mlme_ext.c and core/rtw_mlme.c.
#
# - rtw_ft_update_stainfo() sets the target AP's WLAN_STA_MFP by rtw_ft_mfp()
#   from the RSN element of the target's scanned entry (found under
#   scanned_queue.lock), and clears it otherwise, inside its 802.1X block;
#   it never reads the elements of pnetwork, the join's copy, which are this
#   station's own.
# Each function: these lines in this order (other lines between them are
# free).

function bad(msg)
{
	printf "FAIL ft-sites: %s:%d: %s\n", FILENAME, FNR, msg > "/dev/stderr"
	failed = 1
}

function trim(s)
{
	sub(/^[ \t]+/, "", s)
	sub(/[ \t]+$/, "", s)
	return s
}

BEGIN {
	n["mfp"] = split("if (padapter->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) {" \
		"@rsne_parsed = false;" \
		"@_enter_critical_bh(&pmlmepriv->scanned_queue.lock, &irqL);" \
		"@target = _rtw_find_network(&pmlmepriv->scanned_queue, pnetwork->MacAddress);" \
		"@if (target && target->network.IELength > _BEACON_IE_OFFSET_) {" \
		"@rsne = rtw_get_ie(target->network.IEs + _BEACON_IE_OFFSET_, WLAN_EID_RSN, &rsne_len," \
		"@target->network.IELength - _BEACON_IE_OFFSET_);" \
		"@rsne_parsed = rsne && rsne_len > 0" \
		"@&& rtw_parse_wpa2_ie(rsne, rsne_len + 2, NULL, NULL, NULL, &rsne_mfp) == _SUCCESS;" \
		"@}" \
		"@_exit_critical_bh(&pmlmepriv->scanned_queue.lock, &irqL);" \
		"@if (rtw_ft_mfp(padapter->securitypriv.mfp_opt >= MFP_OPTIONAL, rsne_parsed, rsne_mfp >= MFP_OPTIONAL))" \
		"@psta->flags |= WLAN_STA_MFP;" \
		"@else" \
		"@psta->flags &= ~WLAN_STA_MFP;" \
		"@spin_lock_irqsave(&psta->sta_xmitpriv.tx_key_lock, flags);", want_mfp, "@")
}

/^void rtw_ft_update_stainfo\(/ { fn = "mfp"; s = 0; next }

fn == "mfp" {
	t = trim($0)
	if (t ~ /pnetwork->IEs/)
		bad("rtw_ft_update_stainfo() reads the join's copy (this station's own elements) for the AP's part")
	if (s < n["mfp"] && t == want_mfp[s + 1])
		s++
}

fn != "" && /^}/ {
	if (s != n["mfp"])
		bad("rtw_ft_update_stainfo() lacks, or has out of order: " want_mfp[s + 1])
	else
		mfps++
	fn = ""
}

END {
	if (mfps != 1) {
		printf "FAIL ft-sites: %d of 1 rtw_ft_update_stainfo() setting the MFP flag by rtw_ft_mfp()\n", \
			mfps > "/dev/stderr"
		failed = 1
	}
	exit failed
}
