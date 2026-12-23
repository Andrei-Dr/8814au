#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the handler, the scratch entry or its
# list one way at a time in a scratch copy of the source, rebuild, and
# require the run to fail (a failed check or a sanitizer report). A mutant
# that survives means that rule is not tested; one that only fails to build
# proves nothing and counts as not killed; a pattern that no longer matches
# the source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
inc=$(cd "${INC:-../../include}" && pwd) || exit 2
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
# a kill counts only with the test's failure line (main.c:31 prints
# "FAIL main.c:<line>: <check>: ..."), or a sanitizer report, which names the
# fault (the test is built with -fsanitize, Makefile:28 and :33)
MV_FAIL='^FAIL main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" || exit 2
	cp main.c shim.h golden.h Makefile "$tmp"/ || exit 2
	cp "$core"/rtw_mlme_ext.c "$core"/rtw_ap.c "$core"/rtw_wlan_util.c "$core"/rtw_p2p.c "$core"/rtw_sta_mgt.c \
		"$core"/rtw_ieee80211.c "$tmp/core"/ || exit 2
}
# a broken rule may leave a variable unused: warnings are not the point here
passes() {
	make -s -C "$tmp" CORE=core INC="$inc" WARN=-w assoc_req_test >"$tmp/build.log" 2>&1 || return 2
	# a sanitizer abort is a kill like any other: the shell need not report it
	sh -c '"$0" >"$1" 2>&1' "$tmp/assoc_req_test" "$tmp/run.log" 2>/dev/null || return 1
	return 0
}

# The scratch copy must pass before anything is broken: a harness that fails
# by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing broken (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/core/$file"
	if cmp -s "$core/$file" "$tmp/core/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	case $rc in
	0|1) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	*) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	esac
}

M=rtw_mlme_ext.c
A=rtw_ap.c

# every parser handed the station's entry again
for f in rtw_ap_parse_sta_capability rtw_ap_parse_sta_supported_rates rtw_ap_parse_sta_security_ie rtw_ap_parse_sta_wmm_ie \
	rtw_parse_sta_vendor_ie_8812 rtw_ap_parse_sta_ht_ie rtw_ap_parse_sta_vht_ie; do
	mutant "$f() is handed the station's entry" $M "s/$f\\(padapter, req/$f(padapter, pstat/"
done
mutant "process_assoc_req_p2p_ie() is handed the station's entry" $M \
	's/process_assoc_req_p2p_ie\(pwdinfo, pframe, pkt_len, req\)/process_assoc_req_p2p_ie(pwdinfo, pframe, pkt_len, pstat)/'

# the handler's own writes
mutant "TKIP takes HT and VHT from the station's entry, not from the scratch entry" $M \
	's/\t\treq->flags &= ~WLAN_STA_HT;\n\t\treq->flags &= ~WLAN_STA_VHT;\n/\t\tpstat->flags &= ~WLAN_STA_HT;\n\t\tpstat->flags &= ~WLAN_STA_VHT;\n/'
mutant "the TKIP rule reads the HT and VHT flags of the station's entry" $M \
	's/\(\(req->flags & WLAN_STA_HT\) \|\| \(req->flags & WLAN_STA_VHT\)\)/((pstat->flags & WLAN_STA_HT) || (pstat->flags & WLAN_STA_VHT))/'
mutant "the TKIP rule reads the ciphers of the station's entry" $M \
	's/\(\(req->wpa2_pairwise_cipher & WPA_CIPHER_TKIP\) \|\|\n\t     \(req->wpa_pairwise_cipher & WPA_CIPHER_TKIP\)\)/((pstat->wpa2_pairwise_cipher & WPA_CIPHER_TKIP) ||\n\t     (pstat->wpa_pairwise_cipher & WPA_CIPHER_TKIP))/'
mutant "the station's entry is told it is no P2P device ahead of the parsers" $M \
	's/\treq->is_p2p_device = _FALSE;\n/\tpstat->is_p2p_device = _FALSE;\n/'
mutant "the station's entry is told it is a P2P device ahead of the AID" $M \
	's/\t\t\treq->is_p2p_device = _TRUE;\n/\t\t\tpstat->is_p2p_device = _TRUE;\n/'
mutant "the P2P status of an accepted request goes to the station's entry at once" $M \
	's/(\t\}\n)\treq->p2p_status_code = p2p_status_code;\n/$1\tpstat->p2p_status_code = p2p_status_code;\n/'
mutant "a request taken while the radio is away from the operating channel goes on" $M \
	's/(\t \* operating channel\.\n\t \*\/\n)\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn _FAIL;\n/$1/'
mutant "the refusal of a station that has not authenticated sent around the limit" $M \
	's/\trtw_rx_answer_deauth\(padapter, get_addr2_ptr\(pframe\), status\);\n/\tissue_deauth(padapter, get_addr2_ptr(pframe), status);\n/'

# where the entry takes the scratch
mutant "the entry takes the scratch ahead of the AID" $M \
	's/\n(\t\/\* AID assignment \*\/\n.*?\n\t\}\n\n)(\t\/\*\n\t \* Accepted: nothing below.*?\trtw_ap_assoc_req_sta_commit\(pstat, req\);\n\n)/\n$2$1/s'
mutant "the entry takes the scratch once more, right behind the security elements" $M \
	's/(\tstatus = rtw_ap_parse_sta_security_ie\(padapter, req, &elems\);\n\tif \(status != _STATS_SUCCESSFUL_\)\n\t\tgoto OnAssocReqFail;\n)/$1\trtw_ap_assoc_req_sta_commit(pstat, req);\n/'
mutant "the entry takes the scratch once more, right behind the capability" $M \
	's/(\trtw_ap_parse_sta_capability\(padapter, req, pframe \+ WLAN_HDR_A3_LEN\);\n)/$1\trtw_ap_assoc_req_sta_commit(pstat, req);\n/'
mutant "the entry takes the scratch once more, right behind the rates" $M \
	's/(\t\t, pframe \+ WLAN_HDR_A3_LEN \+ ie_offset, pkt_len - WLAN_HDR_A3_LEN - ie_offset\);\n\tif \(status != _STATS_SUCCESSFUL_\)\n\t\tgoto OnAssocReqFail;\n)/$1\trtw_ap_assoc_req_sta_commit(pstat, req);\n/'
mutant "the entry never takes the scratch" $M \
	's/\trtw_ap_assoc_req_sta_commit\(pstat, req\);\n//'
mutant "the display session's elements are read ahead of the AID" $M \
	's/\n(\t\/\* AID assignment \*\/\n.*?)(#ifdef CONFIG_P2P\n#ifdef CONFIG_WFD\n\t\/\* what the request says of the peer.s display session.*?#endif \/\* CONFIG_P2P \*\/\n\n)/\n$2$1/s'

# refusals
mutant "a refused request is answered from the station's entry" $M \
	's/req \? req : pstat/pstat/g'
mutant "the scratch entry is memory the AP asks for with every request" $A \
	's/\tstruct sta_info \*req = &adapter->stapriv\.assoc_req_sta;\n/\tstruct sta_info *req = rtw_zmalloc(sizeof(*req));\n/'
mutant "the scratch entry is memory the AP asks for, and a request without it is refused" $A \
	's/\tstruct sta_info \*req = &adapter->stapriv\.assoc_req_sta;\n\n/\tstruct sta_info *req = rtw_zmalloc(sizeof(*req));\n\n\tif (!req)\n\t\treturn (struct sta_info *)sta;\n/'

# the scratch entry
mutant "the scratch entry starts empty: what the request does not speak of is lost" $A \
	's/\trtw_ap_assoc_req_sta_copy\(req, sta\);\n//'
mutant "the scratch entry does not name its station's AID" $A \
	's/\treq->cmn\.aid = sta->cmn\.aid;\n//'
mutant "the scratch entry does not name its station's address" $A \
	's/\t_rtw_memcpy\(req->cmn\.mac_addr, sta->cmn\.mac_addr, ETH_ALEN\);\n//'
mutant "the scratch entry does not know how its station authenticated" $A \
	's/\treq->authalg = sta->authalg;\n//'
mutant "the entry takes all of the scratch entry's HT state" $A \
	's/\tdst->htpriv\.ht_cap = src->htpriv\.ht_cap;\n/\tdst->htpriv = src->htpriv;\n/'
mutant "the entry takes the scratch entry's authentication algorithm" $A \
	's/(\tdst->capability = src->capability;\n)/$1\tdst->authalg = src->authalg + 1;\n/'
mutant "the entry does not take the listen interval of its request" $A \
	's/\tdst->listen_interval = src->listen_interval;\n//'
mutant "a refused request writes the station's listen interval" $M \
	's/(\treq->listen_interval = listen_interval;\n)/$1\tpstat->listen_interval = listen_interval;\n/'
mutant "the listen interval of a request is not kept" $M \
	's/\treq->listen_interval = listen_interval;\n//'
mutant "a parser writes a member that is not on the list" $A \
	's/(\tsta->bssratelen = rate_num;\n)/$1\tsta->expire_to = sta->bssratelen;\n/'

# the mark of management frame protection: every accepted request settles it
mutant "mark: a request without protection leaves the mark of the association before" $A \
	's/\tsta->flags &= ~WLAN_STA_MFP;\n//'
mutant "mark: cleared for a request with an RSN element alone" $A \
	's/\tsta->flags &= ~WLAN_STA_MFP;\n/\tif (elems->rsn_ie)\n\t\tsta->flags &= ~WLAN_STA_MFP;\n/'
mutant "mark: cleared where the BSS takes part alone" $A \
	's/\tsta->flags &= ~WLAN_STA_MFP;\n/\tif (sec->mfp_opt >= MFP_OPTIONAL)\n\t\tsta->flags &= ~WLAN_STA_MFP;\n/'
mutant "mark: cleared behind the place that sets it" $A \
	's/\tsta->flags &= ~WLAN_STA_MFP;\n(.*?\n\telse if \(sec->mfp_opt >= MFP_OPTIONAL && mfp_opt >= MFP_OPTIONAL\)\n\t\tsta->flags \|= WLAN_STA_MFP;\n)/$1\tsta->flags &= ~WLAN_STA_MFP;\n/s'
mutant "mark: set for a station that offers protection to a BSS without" $A \
	's/\telse if \(sec->mfp_opt >= MFP_OPTIONAL && mfp_opt >= MFP_OPTIONAL\)\n/\telse if (mfp_opt >= MFP_OPTIONAL)\n/'
mutant "mark: set for every station of a BSS that takes part" $A \
	's/\telse if \(sec->mfp_opt >= MFP_OPTIONAL && mfp_opt >= MFP_OPTIONAL\)\n/\telse if (sec->mfp_opt >= MFP_OPTIONAL)\n/'
mutant "mark: the entry takes what the request said without its flags" $A \
	's/\tdst->flags = src->flags;\n/\tdst->flags = (dst->flags & WLAN_STA_MFP) | (src->flags & ~WLAN_STA_MFP);\n/'

# every member of the list: named, and not copied
for m in capability flags bssratelen dot8021xalg wpa_psk wpa_group_cipher wpa2_group_cipher wpa_pairwise_cipher \
	wpa2_pairwise_cipher akm_suite_type qos_option qos_info max_sp_len uapsd_bk uapsd_be uapsd_vi uapsd_vo has_legacy_ac \
	htpriv.ht_cap htpriv.op_present vhtpriv is_p2p_device p2p_status_code dev_cap config_methods num_of_secdev_type \
	dev_name_len vendor_8812; do
	p=$(printf '%s' "$m" | sed 's/\./\\./g')
	mutant "the list names $m and does not copy it" $A "s/\\tdst->$p = src->$p;\\n/\\t(void)dst->$m;\\n/"
done
for m in bssrateset wpa_ie htpriv.ht_op dev_addr primary_dev_type secdev_types_list dev_name; do
	p=$(printf '%s' "$m" | sed 's/\./\\./g')
	mutant "the list names $m and does not copy it" $A \
		"s/\\t_rtw_memcpy\\(dst->$p, src->$p, sizeof\\(dst->$p\\)\\);\\n/\\t(void)dst->$m;\\n/"
	# its last byte (of the rates: the last byte a request can set, the twelfth of sixteen)
	short=1
	[ "$m" = bssrateset ] && short=5
	mutant "the list copies $m without its last byte" $A \
		"s/(\\t_rtw_memcpy\\(dst->$p, src->$p, sizeof\\(dst->$p\\))\\);\\n/\$1 - $short);\\n/"
done

rm -rf "$tmp"
mv_summary
