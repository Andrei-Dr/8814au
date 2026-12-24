# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the management frame protection rules that are plain
# logic (../../include/rtw_pmf.h). It compiles the header the module itself is
# built from, not a copy.
#
#   make check          the rules over every combination of their inputs;
#                       ASan and UBSan; and in the source, the places that
#                       must go by them do (make wiring)
#   make mutants        remove each rule from a scratch copy of the header
#                       or of the source in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
HAL ?= ../../hal

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -DCONFIG_RTW_80211R
OUT := pmf_test

.PHONY: check wiring ft-sites mutants clean

check: wiring ft-sites $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_pmf.h
	$(CC) $(CFLAGS) -o $@ main.c

# The fast transition code (CONFIG_RTW_80211R), which no build of this tree
# compiles and no host test reaches: the lengths of an FT Action response and
# the block an FT event allocates. A merge that drops one of these lines
# changes nothing any other check sees.
#
# OnAction_ft() takes a mobility domain element only with the two bytes of its
# MDID, and keeps as the response's length the length of what it kept.
# rtw_ft_start_clnt_join() reports the elements behind the header and the 16
# fixed bytes, none when the kept length does not reach there.
# rtw_ft_report_evt() and rtw_ft_reassoc_event_callback() free the address
# block they allocated for the event, not a pointer nothing sets.
# ft_sites.awk: OnAction_ft() acts on an FT Action response only when
# rtw_ft_rsp_check() takes it; rtw_ft_update_stainfo() sets the target AP's
# MFP flag from this station's part and OnAssocRsp() settles it by
# rtw_ft_mfp_rsp() from the response. The test binary is built with
# CONFIG_RTW_80211R, so that it runs those two rules of rtw_pmf.h.
ft-sites: ft_sites.awk $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c
	@awk '/^unsigned int OnAction_ft\(/ { p = 1 } \
	     p && /^\t\t\tif \(ft_ie_len < 2 \|\| !_rtw_memcmp\(&pft_roam->mdid, pie\+2, 2\)\) \{$$/ { mdid = 1 } \
	     p && /_rtw_memcmp\(&pft_roam->mdid,/ { m++ } \
	     p && /^\t\tpft_roam->ft_action_len = rtw_min\(frame_len, RTW_FT_MAX_IE_SZ\);$$/ { c = 1; next } \
	     p && c == 1 { if (/^\t\t_rtw_memcpy\(pft_roam->ft_action, pframe, pft_roam->ft_action_len\);$$/) kept = 1; c = 0 } \
	     p && /ft_action_len = / { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(mdid && m == 1 && kept && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "ft-sites: OnAction_ft() reads the MDID of a mobility domain element without its length, or keeps another length for the response than the one it copied"; exit 1; }
	@awk '/^void rtw_ft_start_clnt_join\(/ { p = 1 } \
	     p && /^\t\tpft_roam->ft_event\.ies_len = 0;$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\tif \(pft_roam->ft_action_len > sizeof\(struct rtw_ieee80211_hdr_3addr\) \+ 16\)$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\tpft_roam->ft_event\.ies_len =$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\t\t\t\(pft_roam->ft_action_len - sizeof\(struct rtw_ieee80211_hdr_3addr\) - 16\);$$/) ok = 1; c = 0 } \
	     p && /ft_event\.ies_len =/ { n++ } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 0) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "ft-sites: rtw_ft_start_clnt_join() reports elements of the FT response that the kept bytes do not hold"; exit 1; }
	@awk '/^void rtw_ft_report_evt\(/ { p = 1 } \
	     p && /rtw_mfree\(\(u8 \*\)ft_evt_parms\.target_ap, ETH_ALEN\);/ { ok = 1 } \
	     p && /rtw_mfree\(\(u8 \*\)pft_roam->ft_event\.target_ap/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme_ext.c && \
	 awk '/^void rtw_ft_reassoc_event_callback\(/ { p = 1 } \
	     p && /rtw_mfree\(\(u8 \*\)ft_evt_parms\.target_ap, ETH_ALEN\);/ { ok = 1 } \
	     p && /rtw_mfree\(\(u8 \*\)pft_roam->ft_event\.target_ap/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "ft-sites: an FT event does not free the address block it allocated"; exit 1; }
	@awk -f ft_sites.awk $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c

# validate_mgmt_protect() decides by rtw_pmf_rx_checked() whether a received
# management frame is held to the protection rules, from the BIP key, the
# peer's protection flag and its pairwise key, and refuses a group-addressed
# robust frame it has no BIP key to verify with.
#
# issue_action_SA_Query() keeps the identifier it puts into a request with the
# station, before it arms the timeout; a request owed to a station that dozes
# goes out later from rtw_sa_query_release() by issue_sa_query_req(), with the
# identifier kept for it (rtw_sa_query_take()). OnAction_sa_query() stops that timeout
# only for a response that rtw_sa_query_answer() takes. A cause starts the
# procedure through rtw_sa_query_start(), once; sa_query_timer_hdl() sends the
# further requests and ends the association by rtw_sa_query_expired().
#
# rtw_joinbss_update_stainfo() forgets the keys of the last association when
# a new one begins, but not the pairwise key a fast transition has installed
# for the new one already (CONFIG_RTW_80211R): bpairwise_key_installed is
# what both directions of the protection go by.
#
# rtw_sta_mfp_event() sets or clears WLAN_STA_MFP of a station's AP entry by
# rtw_pmf_sta_mark(), under sta_hash_lock and for the session its caller
# holds. The join calls it for the association that begins, behind the lines
# that mark the last pairwise key gone and forget the management group keys
# of the association before; the set-key paths (cfg80211 and
# wext) call it when a management group key is handed over, behind the key
# lock, whether the key was stored or the slot had it. What a connect
# request said of the association is kept beside the mark by the same
# function (rtw_pmf_sta_required()): the join takes it, behind the start of
# the mark, only where rtw_joinbss_mfp_by_connect() says the join is the
# request's, and cfg80211's set-key path marks the AP by the pairwise key of
# such an association, for a key that is in place, behind the hand-over.
# Whether user space's own side shows that protection was negotiated is kept
# the same way (rtw_pmf_sta_negotiated()): the join takes what the request's
# own RSN element named, which the connect operation read from the request,
# and the pairwise key marks only with it or behind a management group key.
# Nothing the AP's beacon or probe response advertises is asked. A fast
# transition's join is left out: the reassociation response settled the flag
# (OnAssocRsp()).
# Nothing else on the station side writes the flag.
# rtw_hal_mgnt_xmit() hands every management frame it sends to
# rtw_mgmt_xmitframe_coalesce() (injected ones and a mesh vif without
# authentication aside), whatever keys are in: there each frame is protected
# by the inputs the receive side goes by, the peer's protection flag and its
# pairwise key for a unicast frame, the BIP key for a group-addressed one.
# Sent only with the BIP key in, the link of a peer marked as protecting that
# has its pairwise key and no BIP key sent its robust frames in the clear
# while it refused the peer's. (For a station that is a link marked by its
# pairwise key at a connect request's word and its element's cipher, ahead
# of the BIP key or with none to come, or one whose BIP key was taken away;
# an AP marks its station
# by the association request.) A group-addressed frame that goes as given
# (rtw_pmf_tx_group_protected()) is told so before
# the function allocates or takes the key lock: a frame without an IGTK that
# went out before could otherwise be dropped on a failed allocation.
wiring: $(CORE)/rtw_recv.c $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_xmit.c $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c $(HAL)/hal_intf.c
	@awk '/^void issue_action_SA_Query\(/ { p = 1 } \
	     p && /^\t\treq_tid = pmlmeext->sa_query_seq\+\+;$$/ { c = 1; next } \
	     p && c == 1 { c = /rtw_set_fixed_ie\(pframe, 2, \(unsigned char \*\)&req_tid, &pattrib->pktlen\);/ ? 2 : 0; next } \
	     p && c == 2 && /^\t\t\t\trtw_sa_query_sent\(&psta->sa_query$$/ { c = 3; next } \
	     p && c == 3 { c = /^\t\t\t\t\t, rtw_sta_timer_due\(psta, psta->sa_query_session\), req_tid\);$$/ ? 4 : 0; next } \
	     p && /rtw_sta_set_timer\(padapter, psta, pwlanhdr->addr1,/ { if (c == 4) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c && \
	 awk '/^unsigned int OnAction_sa_query\(/ { p = 1 } \
	     p && /^\t\t\tanswered = rtw_sa_query_answer\(&psta->sa_query$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t\t, rtw_sta_timer_due\(psta, psta->sa_query_session\), tid\);$$/ ? 2 : 0; next } \
	     p && /^\t\t\tif \(answered\) \{$$/ { if (c == 2) c = 3; next } \
	     p && /_cancel_timer_ex\(&psta->dot11w_expire_timer\);/ { n++; if (c != 3) bad = 1; c = 4; next } \
	     p && c == 4 && /^\t\t\t\t_enter_critical_bh\(&psta->lock, &irqL\);$$/ { c = 5; next } \
	     p && c == 5 { if (/^\t\t\t\trtw_sa_query_settled\(&psta->sa_query\);$$/) settled = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad && settled) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: an SA Query response stops the timeout without being matched to a request of that station, or leaves a request on record behind the stopped timer"; exit 1; }
	@awk '/^static int issue_sa_query_req\(_adapter \*padapter, const u8 \*raddr, u16 req_tid\)$$/ { q = 1; next } \
	     q && /req_tid/ { if (/^\tpframe = rtw_set_fixed_ie\(pframe, 2, \(unsigned char \*\)&req_tid, &pattrib->pktlen\);$$/) put++; else bad = 1 } \
	     q && /^}/ { q = 0 } \
	     /^int rtw_sa_query_release\(_adapter \*padapter, struct sta_info \*psta\)$$/ { r = 1; next } \
	     r && /[^a-z_]tid[^a-z_]/ && !/^\tu16 tid;$$/ { \
		if (/^\towed = rtw_sa_query_take\(&psta->sa_query, rtw_sta_timer_due\(psta, session\), &tid\);$$/) took++; \
		else if (took == 1 && /^\tif \(issue_sa_query_req\(padapter, psta->cmn\.mac_addr, tid\) != _SUCCESS\) \{$$/) sent++; \
		else bad = 1 } \
	     r && /^}/ { exit } \
	     END { exit !(put == 1 && took == 1 && sent == 1 && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: an SA Query request owed to a station that dozes goes out with another identifier than the one kept for it (issue_sa_query_req(), rtw_sa_query_take())"; exit 1; }
	@awk '/^void issue_action_SA_Query\(/ { p = 1 } \
	     p && /rtw_sta_set_timer\(padapter, psta, pwlanhdr->addr1,/ { c = 1; next } \
	     p && c == 1 { c = /&psta->dot11w_expire_timer, &psta->sa_query_session,$$/ ? 2 : 0; next } \
	     p && c == 2 { ok = /^\t+rtw_sa_query_arm_ms\(padapter, psta, RTW_SA_QUERY_RETRY_MS\)\);$$/; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c && \
	 awk '/^void rtw_sa_query_start\(/ { p = 1 } \
	     p && /^\tstart = rtw_sa_query_begin\(&psta->sa_query, rtw_sta_timer_due\(psta, psta->sa_query_session\)\);$$/ { c = 1 } \
	     p && /^\tif \(start\)$$/ { if (c == 1) c = 2; next } \
	     p && /issue_action_SA_Query\(/ { n++; if (c != 2) bad = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad) }' $(CORE)/rtw_mlme_ext.c && \
	 awk '/^void sa_query_timer_hdl\(/ { p = 1 } \
	     p && /^\tlive = rtw_sta_timer_due\(psta, psta->sa_query_session\);$$/ { e = 1 } \
	     p && e == 1 && /^\tdue = live \? rtw_sa_query_expired\(&psta->sa_query, 1\) : RTW_SA_QUERY_IDLE;$$/ { e = 2 } \
	     p && /^\tif \(due == RTW_SA_QUERY_IDLE\)$$/ { c = 1; next } \
	     p && c == 1 { idle = /^\t\treturn;$$/; c = 0 } \
	     p && /^\tif \(due == RTW_SA_QUERY_RESEND\) \{$$/ { r = 1 } \
	     p && r == 1 && /^\t\tissue_action_SA_Query\(padapter, addr, 0, 0, IEEE80211W_RIGHT_KEY\);$$/ { r = 2 } \
	     p && r == 2 && /^\t\tmissed = rtw_sta_timer_due\(psta, session\) && psta->sa_query.sent == sent;$$/ { r = 3 } \
	     p && r == 3 && /^\t\t\trtw_sa_query_missed\(&psta->sa_query\);$$/ { r = 4 } \
	     p && r == 4 && /^\t\t\t\trtw_sa_query_arm_ms\(padapter, psta, RTW_SA_QUERY_RETRY_MS\)\);$$/ { r = 5 } \
	     p && r == 5 && /^\t\treturn;$$/ { r = 6 } \
	     p && /clnt_sa_query_timeout\(padapter\);/ { if (e == 2 && idle && r == 6) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c && \
	 [ "$$(grep -c 'issue_action_SA_Query(.*, 0, 0, IEEE80211W_RIGHT_KEY);' $(CORE)/rtw_mlme_ext.c)" = 2 ] && \
	 ! grep -q 'issue_action_SA_Query(' $(CORE)/rtw_recv.c && grep -q 'rtw_sa_query_start(adapter, psta);' $(CORE)/rtw_recv.c && \
	 grep -q 'rtw_sa_query_start(padapter, pstat);' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: the SA Query procedure is not started once per cause and carried on by its retry timer (rtw_sa_query_begin(), rtw_sa_query_expired())"; exit 1; }
	@awk '/^static sint validate_mgmt_protect\(/ { p = 1 } p && /rtw_sa_query_start\(/ { n++ } p && /^}/ { exit } END { exit !(n == 1) }' $(CORE)/rtw_recv.c && \
	 awk '/^unsigned int OnAssocReq\(/ { p = 1 } p && /rtw_sa_query_start\(/ { n++ } p && /^}/ { exit } END { exit !(n == 1) }' $(CORE)/rtw_mlme_ext.c && \
	 awk '/^unsigned int OnAuth\(/ { p = 1 } p && /rtw_sa_query_start\(/ { n++ } p && /^}/ { exit } END { exit !(n == 1) }' $(CORE)/rtw_mlme_ext.c && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -c 'rtw_sa_query_start(')" = 4 ] && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -v '(OnAction_sa_query())' | grep -c 'OnAction_sa_query(')" = 1 ] && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -v 'RTW_INFO(' | grep -c 'OnAction_sa_query[^(]')" = 1 ] && \
	 grep -q '^	{RTW_WLAN_CATEGORY_SA_QUERY, "ACTION_SA_QUERY", &OnAction_sa_query},$$' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: a cause of an SA Query procedure, or the answer to one, is handled outside the frames the receive path hands over one at a time: the settle step behind an answer counts on no cause being handled while it runs (rtw_sa_query_settled())"; exit 1; }
	@awk '/^static struct sta_info \*rtw_joinbss_update_stainfo\(/ || /^rtw_joinbss_update_stainfo\(/ || /rtw_joinbss_update_stainfo\(_adapter \*padapter, struct wlan_network \*pnetwork\)$$/ { p = 1 } \
	     p && /^#ifdef CONFIG_RTW_80211R$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\tif \(!ft_key\)$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^#endif$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\t\{$$/ ? 4 : 0; next } \
	     p && c == 4 { c = /^\t\t\tpsta->bpairwise_key_installed = _FALSE;$$/ ? 5 : 0; next } \
	     p && c == 5 { if (/^\t\t\tpadapter->securitypriv.grp_key_in_place = 0;$$/) ok = 1; c = 0 } \
	     p && /psta->bpairwise_key_installed = _FALSE;/ { n++ } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 0) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: the join forgets the pairwise key of a station whose fast transition key is already in (CONFIG_RTW_80211R)"; exit 1; }
	@awk '/rtw_joinbss_update_stainfo\(_adapter \*padapter, struct wlan_network \*pnetwork\)$$/ { p = 1 } \
	     p && /^\t\tft_key = psta->ft_pairwise_key_installed == _TRUE && rtw_ft_roam\(padapter\);$$/ { c = 1; t++; next } \
	     p && c == 1 { c = /^\t\tpsta->ft_pairwise_key_installed = _FALSE;$$/ ? 2 : 0; next } \
	     p && c == 2 { if (/^\t\tif \(!ft_key\)$$/) ok = 1; c = 0 } \
	     p && /ft_key = / && !/^\tu8 ft_key = _FALSE;$$/ { t++ } \
	     p && /!ft_key/ { u++ } \
	     p && /^}/ { exit } \
	     END { exit !(ok && t == 1 && u == 3) }' $(CORE)/rtw_mlme.c && \
	 [ "$$(grep -c 'ft_pairwise_key_installed' $(CORE)/rtw_mlme.c)" = 2 ] || \
		{ echo "wiring: the join does not take the fast transition key flag for the roam's own join only and use it up (CONFIG_RTW_80211R)"; exit 1; }
	@[ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -c 'ft_pairwise_key_installed = ')" = 4 ] && \
	 [ "$$(grep -c '^					psta->ft_pairwise_key_installed = rtw_ft_roam(padapter) ? _TRUE : _FALSE;$$' $(OSDEP)/ioctl_cfg80211.c)" = 1 ] && \
	 ! cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -q 'ft_pairwise_key_installed = _TRUE' && \
	 awk '/^void rtw_sta_session_restart\(/ { p = 1 } p && /^\tpsta->ft_pairwise_key_installed = _FALSE;$$/ { ok = 1 } p && /^}/ { exit } END { exit !ok }' $(CORE)/rtw_sta_mgt.c || \
		{ echo "wiring: the fast transition key flag is set by a key that did not arrive during a fast transition, or outlives the association (CONFIG_RTW_80211R)"; exit 1; }
	@awk '/^unsigned int OnAction_sa_query\(/ { p = 1 } \
	     p && /^\tif \(precv_frame->u\.hdr\.len < WLAN_HDR_A3_LEN \+ 4\)$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\treturn _SUCCESS;$$/ ? 2 : 0; next } \
	     p && /pframe\[/ { if (c != 2) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(c == 2 && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: OnAction_sa_query() reads the action or the identifier of a frame it has not measured"; exit 1; }
	@awk '/^static struct sta_info \*rtw_joinbss_update_stainfo\(/ { p = 1 } \
	     p && /^\t\t\tpsta->bpairwise_key_installed = _FALSE;$$/ { k = 1 } \
	     p && /rtw_bip_keys_forget\(/ { if (k && !f && /^\t\t\t\trtw_bip_keys_forget\(&padapter->securitypriv\);$$/) f = 1; else bad = 1 } \
	     p && /^#ifdef CONFIG_RTW_80211R$$/ { g = 1; next } \
	     p && g == 1 { if (/^\t\tif \(!rtw_ft_roam\(padapter\)\)$$/) { g = 2; next } g = 0 } \
	     p && g == 2 { if (/^#endif$$/) { g = 3; next } g = 0 } \
	     p && g == 3 { g = 0; if (/^\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_ASSOC, false\);$$/) { if (k && f) n++; else bad = 1; next } } \
	     p && r == 1 { r = /^\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_REQUIRED, false\);$$/ ? 2 : 3; next } \
	     p && /rtw_joinbss_mfp_by_connect\(/ { if (n == 1 && !r && /^\t\tif \(rtw_joinbss_mfp_by_connect\(padapter, pnetwork->network\.MacAddress\)\)$$/) r = 1; else bad = 1; next } \
	     p && c == 1 { c = /^\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_CIPHER, false\);$$/ ? 2 : 3; next } \
	     p && /rtw_joinbss_mfp_cipher_by_connect\(/ { if (r == 2 && !c && /^\t\tif \(rtw_joinbss_mfp_cipher_by_connect\(padapter, pnetwork->network\.MacAddress\)\)$$/) c = 1; else bad = 1; next } \
	     p && /rtw_sta_mfp_event\(|rtw_parse_wpa2_ie\(|rtw_rsn_names_mgmt_group_cipher\(|flags.*WLAN_STA_MFP|mfp_by_connect|mfp_negotiated/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && r == 2 && c == 2 && !bad) }' $(CORE)/rtw_mlme.c && \
	 awk '/^[a-z].*\(/ && !/;$$/ { fn = $$0 } \
	     /flags.*WLAN_STA_MFP/ { if (fn ~ /^bool rtw_ft_update_stainfo\(/) b++; else x++ } \
	     END { exit !(b == 2 && !x) }' $(CORE)/rtw_mlme.c && \
	 awk '/^bool rtw_sta_mfp_event\(/ { p = 1 } \
	     p && /^\t_enter_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);$$/ { l = 1; next } \
	     p && l == 1 { l = /^\tthere = rtw_get_stainfo_locked\(pstapriv, addr\) == psta$$/ ? 2 : 0; next } \
	     p && l == 2 { l = /^\t\t&& rtw_sta_session_same\(psta->session, session\);$$/ ? 3 : 0; next } \
	     p && l == 3 { l = /^\tif \(there\) \{$$/ ? 4 : 0; next } \
	     p && l == 4 { l = /^\t\tif \(rtw_pmf_sta_mark\(psta->flags & WLAN_STA_MFP, event, own_mfp,$$/ ? 5 : 0; next } \
	     p && l == 5 { l = /^\t\t\t\t     psta->bpairwise_key_installed == _TRUE, psta->mfp_by_connect,$$/ ? 6 : 0; next } \
	     p && l == 6 { l = /^\t\t\t\t     psta->mfp_negotiated\)\)$$/ ? 7 : 0; next } \
	     p && l == 7 { l = /^\t\t\tpsta->flags \|= WLAN_STA_MFP;$$/ ? 8 : 0; next } \
	     p && l == 8 { l = /^\t\telse$$/ ? 9 : 0; next } \
	     p && l == 9 { l = /^\t\t\tpsta->flags &= ~WLAN_STA_MFP;$$/ ? 10 : 0; next } \
	     p && l == 10 { l = /^\t\tpsta->mfp_by_connect = rtw_pmf_sta_required\(psta->mfp_by_connect, event\);$$/ ? 11 : 0; next } \
	     p && l == 11 { l = /^\t\tpsta->mfp_negotiated = rtw_pmf_sta_negotiated\(psta->mfp_negotiated, event\);$$/ ? 12 : 0; next } \
	     p && l == 12 { l = /^\t}$$/ ? 13 : 0; next } \
	     p && l == 13 { if (/^\t_exit_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);$$/) ok = 1; l = 0 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_sta_mgt.c && \
	 [ "$$(grep -c 'flags.*WLAN_STA_MFP' $(CORE)/rtw_sta_mgt.c)" = 3 ] && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -c 'mfp_by_connect *=[^=]')" = 1 ] && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -c 'mfp_negotiated *=[^=]')" = 1 ] && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -c 'connect_mfp_cipher *=[^=]')" = 1 ] && \
	 [ "$$(cat $(CORE)/rtw_mlme.c $(CORE)/rtw_sta_mgt.c $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c | grep -c 'rtw_rsn_names_mgmt_group_cipher(')" = 1 ] && \
	 awk '/^static int rtw_cfg80211_set_encryption\(/ { p = 1 } \
	     p && /^\t\t\t\t\trtw_tx_key_handover_end\(padapter, psta\);$$/ { h = 1 } \
	     p && /^\t\t\t\t\tif \(sta_open\)$$/ { so = NR } \
	     p && /^\t\t\t\t\t\trtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_PTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL\);$$/ { if (h && so == NR - 1 && !b && !k) k = 1; else bad = 1; next } \
	     p && /^\t\t\t\t\t\} else if \(strcmp\(param->u\.crypt\.alg, \"BIP\"\) == 0\) \{$$/ { b = 1 } \
	     p && b && /^\t\t\t\t\t\t_exit_critical_bh\(&padapter->security_key_mutex, &bip_irql\);$$/ { u = 1 } \
	     p && /^\t\t\t\t\t\trtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL\);$$/ { if (u == 1 && !e) n++; else bad = 1; next } \
	     p && b && /^\t\t\t\t\t#endif \/\* CONFIG_IEEE80211W \*\/$$/ { e = 1 } \
	     p && /rtw_sta_mfp_event\(|WLAN_STA_MFP/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && k == 1 && !bad) }' $(OSDEP)/ioctl_cfg80211.c && \
	 awk '/^static int wpa_set_encryption\(/ { p = 1 } \
	     p && /^\t\t\t\t\t\} else if \(strcmp\(param->u\.crypt\.alg, \"BIP\"\) == 0\) \{$$/ { b = 1 } \
	     p && b && /^\t\t\t\t\t\t_exit_critical_bh\(&padapter->security_key_mutex, &bip_irql\);$$/ { u = 1 } \
	     p && /^\t\t\t\t\t\trtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL\);$$/ { if (u == 1 && !e) n++; else bad = 1; next } \
	     p && b && /^\t\t\t\t\t#endif \/\* CONFIG_IEEE80211W \*\/$$/ { e = 1 } \
	     p && /rtw_sta_mfp_event\(|WLAN_STA_MFP/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad) }' $(OSDEP)/ioctl_linux.c && \
	 ! grep -q 'flags *[|&]= *~*WLAN_STA_MFP' $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c && \
	 [ "$$(cat $(sort $(wildcard $(CORE)/*.c) $(wildcard $(OSDEP)/*.c)) | grep -c 'rtw_sta_mfp_event(')" = 7 ] || \
		{ echo "wiring: a station takes its AP for a protecting peer by anything but a key of the association (rtw_pmf_sta_mark(): cleared at the join; set in the set-key paths by the management group key, or by the pairwise key where the connect request required protection of the BSS it names and user space's own side shows it was negotiated (the request's own RSN element names a management group cipher, read in the connect operation and by no join, or a management group key was handed over); under sta_hash_lock and for the caller's session), keeps the mark of an earlier association, or overrides the verdict of a fast transition's reassociation response"; exit 1; }
	@awk '/^s32\trtw_hal_mgnt_xmit\(/ { p = 1 } \
	     p && /SEC_IS_BIP_KEY_INSTALLED/ { bad = 1 } \
	     p && /^\tif \(!pmgntframe->attrib\.inject\.injected &&$$/ { g = 1; next } \
	     p && g == 1 { g = /^\t    \(!MLME_IS_MESH\(padapter\)$$/ ? 2 : 0; next } \
	     p && /^\t\tif \(rtw_mgmt_xmitframe_coalesce\(padapter, pmgntframe->pkt, pmgntframe\)$$/ { if (g == 2) c = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(c && !bad) }' $(HAL)/hal_intf.c && \
	 awk '/^enum rtw_mgmt_protect rtw_mgmt_xmitframe_coalesce\(/ { p = 1 } \
	     p && /^\t\tif \(!\(psta->flags & WLAN_STA_MFP\)\) \{$$/ { m = 1; next } \
	     p && m == 1 { m = /^\t\t\t\/\* peer is not MFP capable, no need to encrypt \*\/$$/ ? 2 : 0; next } \
	     p && m == 2 { m = /^\t\t\treturn RTW_MGMT_UNPROTECTED;$$/ ? 3 : 0; next } \
	     p && /^\t\tif \(psta->bpairwise_key_installed != _TRUE\) \{$$/ { k = 1 } \
	     p && /^\t+if \(SEC_IS_BIP_KEY_INSTALLED\(&padapter->securitypriv\) != _TRUE\) \{$$/ { b = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(m == 3 && k && b) }' $(CORE)/rtw_xmit.c || \
		{ echo "wiring: management frames that go out are protected by another rule than the one received frames are checked by (the BIP key alone gates rtw_mgmt_xmitframe_coalesce())"; exit 1; }
	@awk '/^enum rtw_mgmt_protect rtw_mgmt_xmitframe_coalesce\(/ { p = 1 } \
	     p && /^\tif \(bmcst && !rtw_pmf_tx_group_protected\($$/ { if (!a) g = 1; next } \
	     p && g == 1 { g = /^\t\t\tsubtype == WIFI_ACTION && CATEGORY_IS_GROUP_PRIVACY\(category\),$$/ ? 2 : 0; next } \
	     p && g == 2 { g = /^\t\t\tMLME_IS_MESH\(padapter\),$$/ ? 3 : 0; next } \
	     p && g == 3 { g = /^\t\t\tSEC_IS_BIP_KEY_INSTALLED\(&padapter->securitypriv\) == _TRUE\)\)$$/ ? 4 : 0; next } \
	     p && g == 4 { if (/^\t\treturn RTW_MGMT_UNPROTECTED;$$/) ok = 1; g = 0 } \
	     p && /rtw_zmalloc\(|_enter_critical_bh\(&padapter->security_key_mutex/ { a = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && a) }' $(CORE)/rtw_xmit.c || \
		{ echo "wiring: rtw_mgmt_xmitframe_coalesce() allocates or takes the key lock for a group-addressed frame before it knows the frame goes as given, or protects the group privacy frames of a vif that is not a mesh without an IGTK (rtw_pmf_tx_group_protected())"; exit 1; }
	@awk '/^#define CATEGORY_IS_GROUP_PRIVACY\(cat\) \\$$/ { d++; c = 1; next } \
	     c == 1 { if (/^\t\(cat == RTW_WLAN_CATEGORY_MESH \|\| cat == RTW_WLAN_CATEGORY_MULTIHOP\)$$/) ok = 1; c = 0 } \
	     /^\tRTW_WLAN_CATEGORY_MESH = 13,$$/ { m = 1 } \
	     /^\tRTW_WLAN_CATEGORY_MULTIHOP = 14,$$/ { h = 1 } \
	     END { exit !(d == 1 && ok && m && h) }' $(INC)/ieee80211.h || \
		{ echo "wiring: the group privacy categories are not Mesh (13) and Multihop (14), the two IEEE Std 802.11-2020 Table 9-51 gives group addressed privacy (CATEGORY_IS_GROUP_PRIVACY())"; exit 1; }
	@awk '/^static sint validate_mgmt_protect\(/ { p = 1 } \
	     p && /^\tif \(!rtw_pmf_rx_checked\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE,$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\tpsta && \(psta->flags & WLAN_STA_MFP\),$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\tpsta && psta->bpairwise_key_installed == _TRUE\)\)$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\treturn _SUCCESS;$$/) gate = 1; c = 0 } \
	     p && /SEC_IS_BIP_KEY_INSTALLED\(sec\) == _FALSE/ { bad = 1 } \
	     p && /^\t\t\tif \(!rtw_pmf_bip_verifiable\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE\)\)$$/ { v = 1; next } \
	     p && v == 1 { v = /^\t\t\t\tgoto fail;$$/ ? 2 : 0 } \
	     p && /igtk = sec->dot11wBIPKey\[sec->dot11wBIPKeyid\]\.skey;/ { if (v == 2) bip = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(gate && bip && !bad) }' $< || \
		{ echo "wiring: validate_mgmt_protect() does not go by rtw_pmf_rx_checked() and rtw_pmf_bip_verifiable()"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
