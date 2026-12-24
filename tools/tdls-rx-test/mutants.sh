#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one test at a time from a scratch
# copy of the functions the Makefile cuts out of the driver, rebuild, and
# require the run to fail. A mutant that survives means that test is not
# tested; a pattern that no longer matches the source is an error too, so
# this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# MUTANT_ONLY=<text>: run only the entries whose name holds it
only=${MUTANT_ONLY:-}
# a kill counts only with the test's failure line (t.h:17 prints "FAIL
# <file>:<line>: <check>: "), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:21) where a mutant takes a
# length test out of the walk of an element
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# every file the build reads from the tree: the headers it includes and
# the files the Makefile cuts out of
scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtw_rx_ie.h "$inc"/ethernet.h \
		"$inc"/ieee80211.h "$inc"/rtw_security.h "$inc"/osdep_service.h "$inc"/rtw_mlme.h \
		"$inc"/rtw_mlme_ext.h "$inc"/rtw_tdls.h "$inc"/rtw_rx_trust.h "$core"/rtw_tdls.c "$core"/rtw_recv.c "$tmp"/ || exit 2
}
# a removed test may leave a variable unused: warnings are not the point here
passes() {
	make -s OUT="$tmp/t" INC="$tmp" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || return 2
	# a sanitizer abort is a failed run; the shell's report of it is not output
	sh -c '"$0" >"$1" 2>&1' "$tmp/t" "$tmp/run.log" 2>/dev/null || return 1
	return 0
}

# The scratch copy must pass before any test is removed: a harness that
# fails by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with no test removed (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	case $file in *.c) orig=$core/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	case $rc in
	2) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	*) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	esac
}

T=rtw_tdls.c
R=rtw_recv.c

mutant "teardown: a frame without its reason taken" $T \
	's/(\t\/\* a frame that does not hold its reason code is ignored \*\/\n)\tif \(parsing_length < 3\)\n\t\treturn _SUCCESS;\n/$1/'
mutant "teardown: a frame one byte short of its reason taken" $T \
	's/(\t\/\* a frame that does not hold its reason code is ignored \*\/\n\tif \(parsing_length < )3\)/${1}2)/'
mutant "teardown: the ICV counted as body" $T \
	's/(int On_TDLS_Teardown\(.*?)\t\t\t - prx_pkt_attrib->icv_len\n/$1/s'
mutant "indication: a frame without its token answered" $T \
	's/(\t\/\* a frame that does not hold its dialog token is ignored \*\/\n)\tif \(parsing_length < 3\)\n\t\treturn _SUCCESS;\n/$1/'
mutant "indication: a frame one byte short of its token answered" $T \
	's/(\t\/\* a frame that does not hold its dialog token is ignored \*\/\n\tif \(parsing_length < )3\)/${1}2)/'
mutant "indication: the ICV counted as body" $T \
	's/(int On_TDLS_Peer_Traffic_Indication\(.*?)\t\t\t - pattrib->icv_len\n/$1/s'

# the TDLS hand-off in recv_func_posthandle()
mutant "order: the handlers called before the reassembly" $R \
	's/(\tprframe = recvframe_chk_defrag\(padapter, prframe\);\n.*?\tpattrib = &prframe->u\.hdr\.attrib;\n\n)(#ifdef CONFIG_TDLS\n.*?#endif \/\* CONFIG_TDLS \*\/\n\n)/$2$1/s'
mutant "order: the handlers given the frame the function was called with" $R \
	's/(static int recv_func_posthandle\(_adapter \*padapter, union recv_frame \*prframe\)\n\{\n)/$1\tunion recv_frame *orig_prframe = prframe;\n/; s/if \(OnTDLS\(padapter, prframe\) == _FAIL\)/if (OnTDLS(padapter, orig_prframe) == _FAIL)/'
mutant "order: the frame read through the attributes it was called with" $R \
	's/(\tpsnap_type = get_recvframe_data\(prframe\) \+ pattrib->hdrlen)/\tpattrib = \&orig_prframe->u.hdr.attrib;\n$1/; s/(static int recv_func_posthandle\(_adapter \*padapter, union recv_frame \*prframe\)\n\{\n)/$1\tunion recv_frame *orig_prframe = prframe;\n/'
mutant "refused: the frame not freed" $R \
	's/(\tif \(OnTDLS\(padapter, prframe\) == _FAIL\) \{\n)\t\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n/$1/'
mutant "refused: the frame received" $R \
	's/(\tif \(OnTDLS\(padapter, prframe\) == _FAIL\) \{\n\t\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n)\t\t\tret = _FAIL;\n/$1/'
mutant "refused: the frame handed on" $R \
	's/(\tif \(OnTDLS\(padapter, prframe\) == _FAIL\) \{\n\t\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n\t\t\tret = _FAIL;\n)\t\t\tgoto _exit_recv_func;\n/$1/'
mutant "length: the category not counted" $R \
	's/PAYLOAD_TYPE_LEN \+ 1 \+ pattrib->icv_len \&\&/PAYLOAD_TYPE_LEN + pattrib->icv_len \&\&/'
mutant "length: the ICV not counted" $R \
	's/PAYLOAD_TYPE_LEN \+ 1 \+ pattrib->icv_len \&\&/PAYLOAD_TYPE_LEN + 1 \&\&/'
mutant "type: any ether type taken" $R \
	's/\(_rtw_memcmp\(psnap_type, SNAP_ETH_TYPE_TDLS, ETH_TYPE_LEN\)\) \&\&/1 \&\&/'

# OnTDLS(), the dispatcher
mutant "dispatch: the action read without its length test" $R \
	's/\tif \(body_len < 2\) \{\n\t\tret = _FAIL;\n\t\tgoto exit;\n\t\}\n//'
mutant "dispatch: the action one byte short" $R \
	's/if \(body_len < 2\) \{/if (body_len < 1) {/'
mutant "dispatch: the ICV counted as body" $R \
	's/(sint OnTDLS\(.*?)\t\t   - pattrib->icv_len\n/$1/s'
mutant "dispatch: the vendor case read without its length test" $R \
	's/\t\tif \(body_len < 5\) \{\n\t\t\tret = _FAIL;\n\t\t\tbreak;\n\t\t\}\n//'
mutant "dispatch: the vendor case one byte short" $R \
	's/if \(body_len < 5\) \{/if (body_len < 4) {/'
mutant "dispatch: the vendor case tested after its compare" $R \
	's/(\t\tif \(body_len < 5\) \{\n\t\t\tret = _FAIL;\n\t\t\tbreak;\n\t\t\}\n)(\t\tif \(_rtw_memcmp\(WFA_OUI, paction, 3\)\) \{\n.*?\n\t\t\}\n)/$2$1/s'
mutant "dispatch: a short vendor frame not refused" $R \
	's/(\t\tif \(body_len < 5\) \{\n)\t\t\tret = _FAIL;\n/$1/'

# OnTDLS(): the entry a frame acts on (rtw_tdls_frame_for_entry())
mutant "entry: the dispatcher's test removed" $R \
	's/\t\/\* a frame that does not belong to the entry its source names[^\n]*\n\tif \(ptdls_sta != NULL && rtw_tdls_frame_for_entry\(adapter, ptdls_sta, \*paction\) == _FALSE\) \{\n\t\tret = _FAIL;\n\t\tgoto exit;\n\t\}\n//'
mutant "entry: a response taken by the side that answered a request" $T \
	's/return \(\(psta->tdls_sta_state & TDLS_RESPONDER_STATE\) &&/return ((psta->tdls_sta_state \& TDLS_INITIATOR_STATE) \&\&/'
mutant "entry: a response taken by a station that answered a request" $T \
	's/return \(\(psta->tdls_sta_state & TDLS_RESPONDER_STATE\) &&/return ((psta->tdls_sta_state \& (TDLS_RESPONDER_STATE | TDLS_INITIATOR_STATE)) \&\&/'
mutant "entry: a confirm taken by the side that sent a request" $T \
	's/return \(\(psta->tdls_sta_state & TDLS_INITIATOR_STATE\) &&/return ((psta->tdls_sta_state \& TDLS_RESPONDER_STATE) \&\&/'
mutant "entry: a teardown taken on any entry" $T \
	's/(\tcase TDLS_TEARDOWN:\n\t\treturn )\(psta->tdls_sta_state & \(TDLS_INITIATOR_STATE \| TDLS_RESPONDER_STATE \| TDLS_LINKED_STATE\)\) \? _TRUE : _FALSE;/${1}_TRUE;/'
mutant "entry: a request from the AP taken" $T \
	's/\(IS_MCAST\(psta->cmn\.mac_addr\) \|\| _rtw_memcmp\(psta->cmn\.mac_addr, get_bssid\(&padapter->mlmepriv\), ETH_ALEN\)\)/IS_MCAST(psta->cmn.mac_addr)/'
mutant "entry: a request from a group address taken" $T \
	's/\(IS_MCAST\(psta->cmn\.mac_addr\) \|\| (_rtw_memcmp\(psta->cmn\.mac_addr, get_bssid\(&padapter->mlmepriv\), ETH_ALEN\))\)/$1/'
mutant "entry: a response taken by any direct link set up" $T \
	's/ && \(!\(psta->tdls_sta_state & TDLS_LINKED_STATE\) \|\| \(psta->tdls_sta_state & TDLS_RESETUP_RSP_STATE\)\)\)/)/'
mutant "entry: a confirm taken by any direct link set up" $T \
	's/ && \(!\(psta->tdls_sta_state & TDLS_LINKED_STATE\) \|\| \(psta->tdls_sta_state & TDLS_RESETUP_CFM_STATE\)\)\)/)/'
mutant "entry: a response taken by a direct link that answered a request again" $T \
	's/\(psta->tdls_sta_state & TDLS_RESETUP_RSP_STATE\)/(psta->tdls_sta_state \& (TDLS_RESETUP_RSP_STATE | TDLS_RESETUP_CFM_STATE))/'
mutant "entry: a confirm refused to a direct link that answered a request again" $T \
	's/\(psta->tdls_sta_state & TDLS_RESETUP_CFM_STATE\)/(psta->tdls_sta_state \& TDLS_RESETUP_RSP_STATE)/'
mutant "entry: a request from a group address with no entry taken" $R \
	's/\t\t\t\/\* a group address is no peer: no entry is made for it \*\/\n\t\t\tif \(IS_MCAST\(get_sa\(ptr\)\)\) \{\n\t\t\t\tret = _FAIL;\n\t\t\t\tgoto exit;\n\t\t\t\}\n//'
mutant "entry: a request from a station with no entry refused" $R \
	's/if \(IS_MCAST\(get_sa\(ptr\)\)\) \{/if (!IS_MCAST(get_sa(ptr))) {/'

# the trust test in front of the hand-off
mutant "trust: a frame its link does not vouch for handed to the handlers" $R \
	's/\t\tif \(prframe->u\.hdr\.trust != RTW_RX_TRUSTED\) \{\n.*?\t\t\}\n//s'
mutant "trust: a copy behind its packet number handed to the handlers" $R \
	's/if \(prframe->u\.hdr\.trust != RTW_RX_TRUSTED\)/if (prframe->u.hdr.trust == RTW_RX_UNVOUCHED)/'
mutant "trust: a dropped frame not freed" $R \
	's/(RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT\);\n)\t\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n/$1/'
mutant "trust: a copy counted as plaintext" $R \
	's/prframe->u\.hdr\.trust == RTW_RX_STALE \? RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT/RTW_RX_DROP_PLAINTEXT/'
mutant "trust: a dropped frame not counted" $R \
	's/\t\t\trtw_rx_drop\(&padapter->recvpriv, prframe->u\.hdr\.trust == RTW_RX_STALE[^\n]*\n//'

# the direct-path frame from an entry without a key, in front of the hand-off
mutant "unkeyed: a direct frame without a key handed to the handlers" $R \
	's/\t\tif \(rtw_tdls_rx_unkeyed\(padapter, prframe\)\) \{\n.*?\t\t\}\n//s'
mutant "unkeyed: a dropped frame not freed" $R \
	's/(rtw_tdls_rx_unkeyed\(padapter, prframe\)\) \{\n\t\t\trtw_rx_drop[^\n]*\n)\t\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n/$1/'
mutant "unkeyed: counted as a copy" $R \
	's/(rtw_tdls_rx_unkeyed\(padapter, prframe\)\) \{\n\t\t\trtw_rx_drop\(&padapter->recvpriv, )RTW_RX_DROP_PLAINTEXT/$1RTW_RX_DROP_REPLAY/'

rm -rf "$tmp"
mv_summary
