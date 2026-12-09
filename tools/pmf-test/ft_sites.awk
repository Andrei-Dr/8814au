# SPDX-License-Identifier: GPL-2.0
#
# Fast transition (CONFIG_RTW_80211R) places that go by the rules of
# rtw_pmf.h, which no build of this tree compiles. Run by "make ft-sites"
# over core/rtw_mlme_ext.c and core/rtw_mlme.c.
#
# - OnAction_ft() asks rtw_ft_rsp_check() about an FT Action response, with
#   these inputs, and leaves unless the verdict is RTW_FT_RSP_TAKE, before it
#   changes the FT state or ends the association; the frame counts as protected
#   only when it was received protected and decrypted (privacy, bdecrypted,
#   and a cipher: the RX descriptor's "decrypted" alone is not), and the
#   target the station asked for is read under scanned_queue.lock, where
#   roam_network is written; every RTW_ERR() of it, for a frame from the
#   air, goes through rtw_ft_rx_log_ok();
# - rtw_ft_update_stainfo() sets the target AP's WLAN_STA_MFP from this
#   station's own part (fail closed), inside its 802.1X block, and reads
#   nothing of a scanned entry, which anyone can send, nor of pnetwork, the
#   join's copy;
# - OnAssocRsp() parses the RSN element of the response (one element only),
#   and for a fast transition settles the flag by rtw_ft_mfp_rsp() before it
#   marks the association done: a refusal, or no entry, ends the join.
# Each function: these lines in this order (other lines between them are
# free), and for OnAction_ft() none of the acting lines before the verdict.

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
	n["rsp"] = split("_enter_critical_bh(&pmlmepriv->scanned_queue.lock, &irqL);" \
		"@target_asked = pmlmepriv->roam_network" \
		"@&& _rtw_memcmp(&pframe_body[8], pmlmepriv->roam_network->network.MacAddress, ETH_ALEN);" \
		"@_exit_critical_bh(&pmlmepriv->scanned_queue.lock, &irqL);" \
		"@verdict = rtw_ft_rsp_check(rtw_ft_chk_status(padapter, RTW_FT_REQUESTING_STA)," \
		"@ap_sta && _rtw_memcmp(get_addr2_ptr(pframe), cur_bssid, ETH_ALEN)" \
		"@&& _rtw_memcmp(GetAddr3Ptr(pframe), cur_bssid, ETH_ALEN)," \
		"@ap_sta && (ap_sta->flags & WLAN_STA_MFP)," \
		"@precv_frame->u.hdr.attrib.privacy && precv_frame->u.hdr.attrib.bdecrypted" \
		"@&& precv_frame->u.hdr.attrib.encrypt != _NO_PRIVACY_," \
		"@target_asked," \
		"@frame_len, sizeof(pft_roam->ft_action));" \
		"@if (verdict != RTW_FT_RSP_TAKE) {" \
		"@goto exit;" \
		"@rtw_ft_set_status(padapter, RTW_FT_REQUESTED_STA);", want_rsp, "@")
	for (i = 1; i <= n["rsp"]; i++)
		if (want_rsp[i] == "if (verdict != RTW_FT_RSP_TAKE) {")
			gate = i
	n["mfp"] = split("if (padapter->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) {" \
		"@if (padapter->securitypriv.mfp_opt >= MFP_OPTIONAL)" \
		"@psta->flags |= WLAN_STA_MFP;" \
		"@else" \
		"@psta->flags &= ~WLAN_STA_MFP;" \
		"@spin_lock_irqsave(&psta->sta_xmitpriv.tx_key_lock, flags);", want_mfp, "@")
	n["arsp"] = split("while (rtw_ie_next(&ie_iter, &ie)) {" \
		"@case WLAN_EID_RSN:" \
		"@rsne_parsed = ++rsnes == 1" \
		"@&& rtw_parse_wpa2_ie((u8 *)pIE, pIE->Length + 2, NULL, NULL, NULL, &rsne_mfp) == _SUCCESS;" \
		"@break;" \
		"@if (rtw_ft_roam(padapter)" \
		"@&& padapter->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) {" \
		"@struct sta_info *ap_sta = rtw_get_stainfo(&padapter->stapriv, pmlmeinfo->network.MacAddress);" \
		"@enum rtw_ft_mfp_verdict mfp = RTW_FT_MFP_REFUSE;" \
		"@if (ap_sta)" \
		"@mfp = rtw_ft_mfp_rsp(padapter->securitypriv.mfp_opt >= MFP_OPTIONAL," \
		"@padapter->securitypriv.mfp_opt >= MFP_REQUIRED, rsne_parsed, rsne_mfp >= MFP_OPTIONAL);" \
		"@if (mfp == RTW_FT_MFP_REFUSE) {" \
		"@pmlmeinfo->state = WIFI_FW_NULL_STATE;" \
		"@res = -4;" \
		"@goto report_assoc_result;" \
		"@}" \
		"@if (mfp == RTW_FT_MFP_ON)" \
		"@ap_sta->flags |= WLAN_STA_MFP;" \
		"@else" \
		"@ap_sta->flags &= ~WLAN_STA_MFP;" \
		"@pmlmeinfo->state |= WIFI_FW_ASSOC_SUCCESS;" \
		"@report_join_res(padapter, res, status);", want_arsp, "@")
}

/^unsigned int OnAction_ft\(/ { fn = "rsp"; s = 0; locked = 0; prev = ""; next }
/^bool rtw_ft_update_stainfo\(/ { fn = "mfp"; s = 0; next }
/^unsigned int OnAssocRsp\(/ { fn = "arsp"; s = 0; next }

fn == "rsp" {
	t = trim($0)
	if (s < n["rsp"] && t == want_rsp[s + 1])
		s++
	else if (s < gate && (t ~ /^rtw_ft_set_status\(/ || t ~ /^receive_disconnect\(/ || t ~ /^_rtw_memcpy\(pft_roam->ft_action/))
		bad("OnAction_ft() acts on an FT Action response before rtw_ft_rsp_check() took it")
	if (t ~ /^_enter_critical_bh\(&pmlmepriv->scanned_queue\.lock, /)
		locked = 1
	if (t ~ /^_exit_critical_bh\(&pmlmepriv->scanned_queue\.lock, /)
		locked = 0
	if (t ~ /roam_network/ && !locked)
		bad("OnAction_ft() reads roam_network without scanned_queue.lock, the lock it is written under")
	if (t ~ /^RTW_ERR\(/ && prev != "if (rtw_ft_rx_log_ok())")
		bad("OnAction_ft() prints for a frame from the air without rtw_ft_rx_log_ok()")
	if (t != "")
		prev = t
}

fn == "mfp" {
	t = trim($0)
	if (t ~ /pnetwork->IEs/)
		bad("rtw_ft_update_stainfo() reads the join's copy (this station's own elements) for the AP's part")
	if (t ~ /scanned_queue|_rtw_find_network|rtw_get_ie\(/)
		bad("rtw_ft_update_stainfo() reads a scanned entry, which anyone can send, for the MFP flag")
	if (s < n["mfp"] && t == want_mfp[s + 1])
		s++
}

fn == "arsp" {
	t = trim($0)
	if (s < n["arsp"] && t == want_arsp[s + 1])
		s++
}

fn != "" && /^}/ {
	if (fn == "rsp") {
		if (s != n["rsp"])
			bad("OnAction_ft() lacks, or has out of order: " want_rsp[s + 1])
		else
			rsps++
	} else if (fn == "arsp") {
		if (s != n["arsp"])
			bad("OnAssocRsp() lacks, or has out of order: " want_arsp[s + 1])
		else
			arsps++
	} else {
		if (s != n["mfp"])
			bad("rtw_ft_update_stainfo() lacks, or has out of order: " want_mfp[s + 1])
		else
			mfps++
	}
	fn = ""
}

END {
	if (rsps != 1 || mfps != 1 || arsps != 1) {
		printf "FAIL ft-sites: %d of 1 OnAction_ft() asking rtw_ft_rsp_check(), %d of 1 rtw_ft_update_stainfo() setting the MFP flag from this station's part, %d of 1 OnAssocRsp() settling it by rtw_ft_mfp_rsp()\n", \
			rsps, mfps, arsps > "/dev/stderr"
		failed = 1
	}
	exit failed
}
