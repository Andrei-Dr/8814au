#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header or of the source file, rebuild, and require the run
# (the tests and "make wiring") to fail. A mutant that survives means that
# rule is not tested; a pattern that no longer matches the source is an error
# too, so this list cannot silently rot.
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
iters=${MUTANT_ITERS:-3000}
# MUTANT_ONLY=<text>: run only the entries whose name holds it
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line: the tests' (t.h:17 prints "FAIL
# <file>:<line>: <check>: ..."), the source rules' (sites_lib.awk:23 prints
# "wiring: <what>" for body_sites.awk and defrag_sites.awk) or a sanitizer
# report: the tests are built with -fsanitize (Makefile:19), and mutants here
# take out length checks over buffers of the frame's exact length, which only
# the address sanitizer sees
MV_FAIL='^FAIL [^:]+:[0-9]+: |^wiring: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# every header the tests include, every source file "make wiring" reads and
# every file the cut test (test_cut.c) is cut out of
scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtw_rx_body.h "$inc"/rtw_sta_session.h "$inc"/rtw_rx_frame.h "$inc"/rtw_rx_defrag.h "$inc"/rtw_rx_pn.h "$core"/rtw_wlan_util.c "$core"/rtw_recv.c "$core"/rtw_sta_mgt.c "$core"/rtw_mlme.c "$core"/rtw_security.c "$tmp"/ || exit 2
	cp "$inc"/rtw_recv.h "$inc"/rtw_security.h "$inc"/osdep_service.h "$inc"/wifi.h "$inc"/ieee80211.h \
		"$inc"/rtw_ethtool_stats.h "$inc"/rtw_rx_trust.h "$inc"/rtw_memneq.h "$tmp"/ || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || return 2
	make -s CORE="$tmp" wiring >"$tmp/run.log" 2>&1 || return 1
	# a sanitizer abort is a failed run; the shell's report of it is not output
	sh -c '"$0" "$1" >>"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null || return 1
	return 0
}
# the cut test alone, built from the scratch copy: what a mutant of the
# functions it cuts out (mutant_cut) is judged by
passes_cut() {
	make -s CUT="$tmp/c" INC="$tmp" CORE="$tmp" WARN=-w "$tmp/c" >"$tmp/build.log" 2>&1 || return 2
	sh -c '"$0" >"$1" 2>&1' "$tmp/c" "$tmp/run.log" 2>/dev/null || return 1
	return 0
}

# The scratch copy must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
scratch
if ! passes || ! passes_cut; then
	echo "the scratch copy fails with no rule removed (see $tmp/build.log, $tmp/run.log)"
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
	if [ "$rc" = 2 ]; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	mv_judge "$name" "$rc" "$tmp/run.log"
}

# the same, judged by the cut test: a mutant of the functions it runs
mutant_cut() {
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
	passes_cut
	rc=$?
	if [ "$rc" = 2 ]; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	mv_judge "$name" "$rc" --run "$tmp/run.log"
}

B=rtw_rx_body.h
W=rtw_wlan_util.c
R=rtw_recv.c

mutant "eapol: no 802.1X header length check" $B \
	's/\tif \(len < RTW_EAPOL_HDR_LEN\)\n\t\treturn RTW_EAPOL_SHORT;\n//'
mutant "eapol: no key descriptor length check" $B \
	's/\tif \(len < RTW_EAPOL_KEY_END\)\n\t\treturn RTW_EAPOL_SHORT;\n//'
mutant "eapol: the key descriptor taken to end at its MIC" $B \
	's/#define RTW_EAPOL_KEY_END\t\t99/#define RTW_EAPOL_KEY_END\t\t97/'
mutant "eapol: a start with a body length taken for a start" $B \
	's/p\[1\] == 1 && p\[2\] == 0 && p\[3\] == 0/p[1] == 1 \&\& p[3] == 0/'
mutant "eapol: the key information read one byte early" $B \
	's/#define RTW_EAPOL_KEY_INFO_OFF\t\t5/#define RTW_EAPOL_KEY_INFO_OFF\t\t4/'
mutant "eapol: group messages told apart without the ACK bit" $B \
	's/return info & RTW_EAPOL_KEY_INFO_ACK \? RTW_EAPOL_GROUP_1 : RTW_EAPOL_GROUP_2;/return RTW_EAPOL_GROUP_2;/'
mutant "eapol: 4/4 told by its MIC bit alone" $B \
	's/\t\tif \(data_len == 0\)\n\t\t\treturn RTW_EAPOL_4WAY_4;\n//'
mutant "site: parsing_eapol_packet() reads past the length it was handed" $W \
	's/switch \(rtw_eapol_kind\(key_payload, len\)\)/switch (rtw_eapol_kind(key_payload, len + 2))/'
mutant "site: group 1/2 ends the WPA handshake" $W \
	's/(\tcase RTW_EAPOL_GROUP_1:\n)/$1\t\tif (psta)\n\t\t\tpsta->state &= (~WIFI_UNDER_KEY_HANDSHAKE);\n/'
mutant "site: a group 2/2 on its way out ends the WPA handshake" $W \
	's/if \(psta && !trx_type && psecuritypriv/if (psta \&\& psecuritypriv/'
mutant "site: only a group 2/2 on its way out ends the WPA handshake" $W \
	's/if \(psta && !trx_type && psecuritypriv/if (psta \&\& trx_type \&\& psecuritypriv/'
mutant "site: the RX path hands over a frame shorter than an Ethernet header" $R \
	's/\tif \(ntohs\(ehdr->h_proto\) == 0x888e && pkt_len >= ETH_HLEN\)\n/\tif (ntohs(ehdr->h_proto) == 0x888e)\n/'

S=rtw_sta_mgt.c
mutant "tcp: no length check for the IP header" $B \
	's/len < RTW_BODY_ETH_HLEN \+ RTW_BODY_IPV4_HLEN \|\| //'
mutant "tcp: any EtherType taken for IPv4" $B \
	's/ \|\| eth\[12\] != 0x08 \|\| eth\[13\] != 0x00\)/)/'
mutant "tcp: any IP protocol taken for TCP" $B \
	's/\tif \(ip\[9\] != 6\)\n\t\treturn 0;\n//'
mutant "tcp: no check of the total length" $B \
	's/\tif \(tot_len < ihl \+ RTW_BODY_TCP_HLEN \|\| RTW_BODY_ETH_HLEN \+ tot_len > len\)\n\t\treturn 0;\n//'
mutant "tcp: a datagram shorter than its two headers taken" $B \
	's/tot_len < ihl \+ RTW_BODY_TCP_HLEN \|\| //'
mutant "tcp: the TCP header not counted in the total length" $B \
	's/tot_len < ihl \+ RTW_BODY_TCP_HLEN/tot_len < ihl/'
mutant "tcp: a datagram longer than its frame taken" $B \
	's/ \|\| RTW_BODY_ETH_HLEN \+ tot_len > len\)/)/'
mutant "tcp: the Ethernet header not counted against the frame" $B \
	's/RTW_BODY_ETH_HLEN \+ tot_len > len/tot_len > len/'
mutant "tcp: the total length read in the wrong byte order" $B \
	's/tot_len = \(\(u32\)ip\[2\] << 8\) \| ip\[3\];/tot_len = ((u32)ip[3] << 8) | ip[2];/'
mutant "tcp: an IHL below 5 taken for an IP header" $B \
	's/\tif \(ihl < RTW_BODY_IPV4_HLEN\)\n\t\treturn 0;\n//'
mutant "tcp: any IP version taken for 4" $B \
	's/\tif \(\(ip\[0\] >> 4\) != 4\)\n\t\treturn 0;\n//'
mutant "tcp: a later fragment taken for the first" $B \
	's/\tif \(\(ip\[6\] & 0x1f\) != 0 \|\| ip\[7\] != 0\)\n\t\treturn 0;\n//'
mutant "tcp: the fragment offset's low byte not read" $B \
	's/\(ip\[6\] & 0x1f\) != 0 \|\| ip\[7\] != 0/(ip[6] \& 0x1f) != 0/'
mutant "tcp: the fragment offset's high bits not read" $B \
	's/\(ip\[6\] & 0x1f\) != 0 \|\| ip\[7\] != 0/ip[7] != 0/'
mutant "tcp: the fragment offset read with MF" $B \
	's/\(ip\[6\] & 0x1f\) != 0/(ip[6] \& 0x3f) != 0/'
mutant "tcp: the fragment offset read with DF" $B \
	's/\(ip\[6\] & 0x1f\) != 0/(ip[6] \& 0x5f) != 0/'
mutant "tcp: the fragment offset read without its top bit" $B \
	's/\(ip\[6\] & 0x1f\) != 0/(ip[6] \& 0x0f) != 0/'
mutant "tcp: the IP header length counted in bytes" $B \
	's/ihl = \(u32\)\(ip\[0\] & 0x0f\) \* 4;/ihl = (u32)(ip[0] \& 0x0f);/'
mutant "site: the session tracker reads TCP behind an IP header it did not check" $S \
	's/\ttcp = ehdr_pos \+ tcp_off;/\ttcp = ip + GET_IPV4_IHL(ip) * 4;/'
mutant "site: the session tracker reads a frame that is no TCP" $S \
	's/\tif \(!tcp_off \|\| rtw_st_ctl_chk_reg_s_proto/\tif (rtw_st_ctl_chk_reg_s_proto/'

mutant "mic: no length check" $B \
	's/\tif \(len < hdrlen \+ iv_len \+ icv_len \+ RTW_BODY_TKIP_MIC_LEN\)\n\t\treturn 0;\n//'
mutant "mic: the MIC not counted in the length check" $B \
	's/if \(len < hdrlen \+ iv_len \+ icv_len \+ RTW_BODY_TKIP_MIC_LEN\)/if (len < hdrlen + iv_len + icv_len)/'
mutant "mic: the ICV counted in what the MIC covers" $B \
	's/\*data_len = len - hdrlen - iv_len - icv_len - RTW_BODY_TKIP_MIC_LEN;/*data_len = len - hdrlen - iv_len - RTW_BODY_TKIP_MIC_LEN;/'
mutant "site: the MIC check goes on with a frame too short for it" $R \
	's/(\t\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_DATA_SHORT\);\n\t\t\tres = _FAIL;\n)\t\t\tgoto exit;\n/$1/'
mutant "site: a TKIP frame whose station is gone taken without a MIC check" $R \
	's/\t\tif \(stainfo == NULL\) \{\n\t\t\trtw_rx_drop[^\n]*\n\t\t\tres = _FAIL;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant "site: the MIC length taken from a length the frame does not have" $R \
	's/rtw_rx_tkip_mic_body\(precvframe->u\.hdr\.len, /rtw_rx_tkip_mic_body(precvframe->u.hdr.len + 8, /'
mutant "mic: a frame of an association that is over taken by its MIC" $B \
	's/(\tif \(!rtw_sta_session_same\(now, then\)\)\n\t\treturn RTW_RX_MIC_GONE;\n)(\tif \(!keyed\)\n\t\treturn RTW_RX_MIC_BAD;\n\tif \(mic_ok\)\n\t\treturn RTW_RX_MIC_TAKE;\n)/$2$1/'
mutant "mic: a frame whose key is not in place goes by its MIC" $B \
	's/\tif \(!keyed\)\n\t\treturn RTW_RX_MIC_BAD;\n//'
mutant "mic: a frame whose key is not in place taken by its MIC" $B \
	's/(\tif \(!keyed\)\n\t\treturn RTW_RX_MIC_BAD;\n)(\tif \(mic_ok\)\n\t\treturn RTW_RX_MIC_TAKE;\n)/$2$1/'
mutant "site: the pairwise key in place not asked" $R \
	's/\t\t\tkeyed = READ_ONCE\(stainfo->rx_key\.installed\);\n//'
mutant "site: the verdict told every key is in place" $R \
	's/precvframe->u\.hdr\.sta_session, keyed, /precvframe->u.hdr.sta_session, 1, /'
mutant "mic: a wrong MIC reported while a replacement key waits" $B \
	's/\tif \(replacing\)\n\t\treturn RTW_RX_MIC_REKEY;\n//'
mutant "mic: a rekey drop swapped for a report" $B \
	's/\t\treturn RTW_RX_MIC_REKEY;/\t\treturn RTW_RX_MIC_REPORT;/'
mutant "mic: a frame of the new key refused while its replacement waits" $B \
	's/(\tif \(mic_ok\)\n\t\treturn RTW_RX_MIC_TAKE;\n)(\tif \(replacing\)\n\t\treturn RTW_RX_MIC_REKEY;\n)/$2$1/'
mutant "site: whether a replacement key waits not asked" $R \
	's/\t\t\treplacing = READ_ONCE\(stainfo->rx_key\.pending\);\n//'
mutant "site: whether a replacement of a group key waits not asked" $R \
	's/\t\t\treplacing = READ_ONCE\(psecuritypriv->grp_rx_key\[prxattrib->key_index\]\.pending\);\n//'
mutant "site: a group frame asks whether the station's pairwise key is replaced" $R \
	's/replacing = READ_ONCE\(psecuritypriv->grp_rx_key\[prxattrib->key_index\]\.pending\);/replacing = READ_ONCE(stainfo->rx_key.pending);/'
mutant "site: a group frame asks about the key ID in use, not its own" $R \
	's/grp_rx_key\[prxattrib->key_index\]\.pending/grp_rx_key[pmlmeinfo->key_index].pending/'
mutant "site: the verdict told no replacement key waits" $R \
	's/precvframe->u\.hdr\.sta_session, keyed, replacing, /precvframe->u.hdr.sta_session, keyed, 0, /'
mutant "site: a rekey drop counted as a MIC failure" $R \
	's/(\t\tif \(verdict == RTW_RX_MIC_REKEY\) \{\n\t\t\trtw_rx_drop\(&adapter->recvpriv, )RTW_RX_DROP_REKEY/${1}RTW_RX_SKIP_DECRYPT/'
mutant "site: the rekey verdict not acted on" $R \
	's/\t\tif \(verdict == RTW_RX_MIC_REKEY\) \{\n(\t\t\t[^\n]*\n)*?\t\t\}\n//'
mutant "mic: the session not compared" $B \
	's/\tif \(!rtw_sta_session_same\(now, then\)\)\n\t\treturn RTW_RX_MIC_GONE;\n//'
mutant "mic: the session of a free entry taken for a station's" $B \
	's/if \(!rtw_sta_session_same\(now, then\)\)/if (now != then)/'
mutant "mic: a failure reported for a frame the MAC left encrypted" $B \
	's/return decrypted && key_current \? RTW_RX_MIC_REPORT/return key_current ? RTW_RX_MIC_REPORT/'
mutant "mic: a failure reported under a group key index not in use" $B \
	's/return decrypted && key_current \? RTW_RX_MIC_REPORT/return decrypted ? RTW_RX_MIC_REPORT/'
mutant "site: the MIC checked with the station looked up again by address" $R \
	's/\t\tstainfo = precvframe->u\.hdr\.psta;\n/\t\tstainfo = rtw_get_stainfo(&adapter->stapriv, &prxattrib->ta[0]);\n/'
mutant "site: the session read before the MIC key is" $R \
	's/\t\tsmp_rmb\(\);\n(\t\t\/\*\n\t\t \* A group key index)/$1/'
mutant "site: the MIC key read before the session recorded at the bind" $R \
	's/(\t\t\/\* the key read after the session recorded at the bind: [^\n]*\n)\t\tsmp_rmb\(\);\n/$1/'
mutant "site: the session compared with itself, not with the one validated in" $R \
	's/READ_ONCE\(stainfo->session\),\n([ \t]+)precvframe->u\.hdr\.sta_session,/READ_ONCE(stainfo->session),\n$1READ_ONCE(stainfo->session),/'
mutant "site: every wrong MIC reported" $R \
	's/\t\t\tif \(verdict == RTW_RX_MIC_REPORT\)\n\t\t\t\trtw_handle_tkip_mic_err/\t\t\trtw_handle_tkip_mic_err/'
mutant "site: a MIC failure names the address in the station entry, not the transmitter" $R \
	's/rtw_handle_tkip_mic_err\(adapter, prxattrib->ta, /rtw_handle_tkip_mic_err(adapter, stainfo->cmn.mac_addr, /'
mutant "site: a frame of an association that is over goes on" $R \
	's/\t\tif \(verdict == RTW_RX_MIC_GONE\) {\n(\t\t\t[^\n]*\n)*?\t\t}\n//'
mutant "site: a frame bound in a session read again after the lookup" $R \
	's/(\tprecv_frame->u\.hdr\.psta = psta;\n)/$1\tprecv_frame->u.hdr.sta_session = READ_ONCE(psta->session);\n/'
mutant "site: a validator looks a station up without its session" $R \
	's/\*psta = rtw_get_stainfo_session\(pstapriv, pattrib->ta, &precv_frame->u\.hdr\.sta_session\);/*psta = rtw_get_stainfo(pstapriv, pattrib->ta);/'
mutant "site: the station mode lookup hands no session over" $R \
	's/\*psta = recv_get_stainfo\(adapter, pattrib->ta, &precv_frame->u\.hdr\.sta_session\);/*psta = recv_get_stainfo(adapter, pattrib->ta, \&unused);/'
mutant "site: a reused lookup takes the session without the generation checked" $R \
	's/\t\t\tif \(READ_ONCE\(pstapriv->sta_hash_gen\) == gen\) \{/\t\t\tif (1) {/'
mutant "site: a reused lookup reads the generation before the session" $R \
	's/(\t\t\t\/\* the session before the generation it is checked against \*\/\n)\t\t\tsmp_rmb\(\);\n/$1/'
mutant "site: a lookup missed in the walk hands no session over" $R \
	's/\t\tpsta = rtw_get_stainfo_session\(pstapriv, ta, session\);\n/\t\tpsta = rtw_get_stainfo(pstapriv, ta);\n/'
mutant "site: a refused TKIP frame counted again by the caller" $R \
	's/(\t\tif \(recvframe_chkmic\(padapter,  prtnframe\) == _FAIL\) \{\n)/$1\t\t\trtw_rx_drop(\&padapter->recvpriv, RTW_RX_SKIP_DECRYPT);\n/'
mutant "site: a frame of an association that is over counted as a MIC failure" $R \
	's/(\t\tif \(verdict == RTW_RX_MIC_GONE\) \{\n\t\t\trtw_rx_drop\(&adapter->recvpriv, )RTW_RX_DROP_ASSOC_END/${1}RTW_RX_SKIP_DECRYPT/'
mutant "site: a wrong MIC not counted" $R \
	's/(\t\t\tRTW_INFO\(" mic error :prxattrib->bdecrypted=%d\\n", prxattrib->bdecrypted\);\n)\t\t\trtw_rx_drop\([^\n]*\n/$1/'
mutant "site: a group frame without its key not counted" $R \
	's/(\t\t\tif \(!rtw_group_key_slot_ready\(psecuritypriv, prxattrib->key_index\)\) \{\n)\t\t\t\trtw_rx_drop\([^\n]*\n/$1/'

C=rtw_security.c
mutant "site: a key taken away by user space zeroes the RX key state outside the walk hold" $C \
	's/(\t_rtw_memset\(&psta->dot11tkiprxmickey, 0, sizeof\(psta->dot11tkiprxmickey\)\);\n\}\n)/\t_rtw_memset(&psta->rx_key, 0, sizeof(psta->rx_key));\n$1/'
mutant "pairwise: a unicast frame taken with no key in place" $B \
	's/\tif \(!keyed\)\n\t\treturn RTW_RX_PAIRWISE_NO_KEY;\n//'
mutant "pairwise: the session not compared after software decryption" $B \
	's/\tif \(sw && !rtw_sta_session_same\(now, then\)\)\n\t\treturn RTW_RX_PAIRWISE_GONE;\n//'
mutant "pairwise: the session of a free entry taken for a station's" $B \
	's/if \(sw && !rtw_sta_session_same\(now, then\)\)/if (sw \&\& now != then)/'
mutant "pairwise: the session compared only where the MAC decrypted" $B \
	's/if \(sw && !rtw_sta_session_same\(now, then\)\)/if (!sw \&\& !rtw_sta_session_same(now, then))/'
mutant "site: decryption does not ask whether the pairwise key is in place" $R \
	's/\t\tkeyed = psta \? READ_ONCE\(psta->rx_key\.installed\) : 0;\n//'
mutant "site: the key in place read before the session recorded at the bind" $R \
	's/(\tif \(pairwise\) \{\n)\t\tsmp_rmb\(\);\n/$1/'
mutant "site: the session read before the last byte of the key" $R \
	's/(\t\t\/\* after the last read of the key: rtw_sta_pairwise_key_forget\(\) \*\/\n)\t\tsmp_rmb\(\);\n/$1/'
mutant "site: decryption tells the verdict the MAC decrypted" $R \
	's/rtw_rx_pairwise_verdict\(keyed, sw && keyed, /rtw_rx_pairwise_verdict(keyed, 0, /'
mutant "site: decryption compares the session with itself" $R \
	's/precv_frame->u\.hdr\.sta_session\);/keyed ? READ_ONCE(psta->session) : 0);/'
mutant "site: a frame is decrypted with no key in place" $R \
	's/switch \(keyed \? prxattrib->encrypt : _NO_PRIVACY_\)/switch (prxattrib->encrypt)/'
mutant "site: a frame the pairwise verdict refuses goes on" $R \
	's/(RTW_RX_DROP_NO_KEY\);\n)\t\t\trtw_free_recvframe\(return_packet, [^\n]*\n\t\t\treturn NULL;\n/$1/'
mutant "site: a protected management frame is decrypted with no key in place" $R \
	's/\tkeyed = psta \? READ_ONCE\(psta->rx_key\.installed\) : 0;\n\tif \(keyed && /\tkeyed = psta != NULL;\n\tif (keyed \&\& /'
mutant "site: a management frame's key in place read before the session of its lookup" $R \
	's/\tsmp_rmb\(\);\n(\tkeyed = psta)/$1/'
mutant "site: a management frame's session read before the last byte of its key" $R \
	's/(\t\/\* after the last read of the key: rtw_sta_pairwise_key_forget\(\) \*\/\n)\tsmp_rmb\(\);\n(\tverdict = )/$1$2/'
mutant "site: a protected management frame is taken without its session compared" $R \
	's/rtw_rx_pairwise_verdict\(keyed, keyed, /rtw_rx_pairwise_verdict(keyed, 0, /'
mutant "site: a management frame is looked up without its session" $R \
	's/rtw_get_stainfo_session\(&padapter->stapriv, get_addr2_ptr\(precv_frame->u\.hdr\.rx_data\),\n\t+  &precv_frame->u\.hdr\.sta_session\);/rtw_get_stainfo(\&padapter->stapriv, get_addr2_ptr(precv_frame->u.hdr.rx_data));/'
mutant "site: a protected management frame the pairwise verdict refuses is taken" $R \
	's/(RTW_RX_DROP_NO_KEY\);\n)\t\tgoto fail;\n/$1/'
mutant "site: TKIP decryption looks the station up again by address" $C \
	's/(\tif \(prxattrib->encrypt == _TKIP_\) \{\n\n[^\n]*\n)\t\tstainfo = \(\(union recv_frame \*\)precvframe\)->u\.hdr\.psta;/$1\t\tstainfo = rtw_get_stainfo(\&padapter->stapriv, \&prxattrib->ta[0]);/'
mutant "site: CCMP decryption looks the station up again by address" $C \
	's/(\tif \(prxattrib->encrypt == _AES_\) \{\n\n[^\n]*\n)\t\tstainfo = \(\(union recv_frame \*\)precvframe\)->u\.hdr\.psta;/$1\t\tstainfo = rtw_get_stainfo(\&padapter->stapriv, \&prxattrib->ta[0]);/'

M=rtw_mlme.c
mutant "join: the pairwise key zeroed with the session live" $S \
	's/\tif \(ended\)\n\t\tWRITE_ONCE\(psta->session, rtw_sta_session_end\(psta->session\)\);\n//'
mutant "join: the session moved on in one step before the zeroing" $S \
	's/WRITE_ONCE\(psta->session, rtw_sta_session_end\(psta->session\)\);/WRITE_ONCE(psta->session, rtw_sta_session_issue(&pstapriv->session_last));/'
mutant "join: the end not ordered before the zeroing" $S \
	's/(\t\/\* the end before the first byte zeroed \*\/\n)\tsmp_wmb\(\);\n/$1/'
mutant "join: the zeroing not ordered before the begin" $S \
	's/(\t\/\* the last byte zeroed before the new session \*\/\n)\tsmp_wmb\(\);\n/$1/'
mutant "join: a key byte zeroed after the session began" $S \
	's/\t(_rtw_memset\(&psta->dot11tkiprxmickey, 0, sizeof\(psta->dot11tkiprxmickey\)\);)\n(.*?WRITE_ONCE\(psta->session, rtw_sta_session_issue\(&pstapriv->session_last\)\);\n)/$2\t$1\n/s'
mutant "join: the session begun for an entry given back meanwhile" $S \
	's/\n\t    && rtw_get_stainfo_locked\(pstapriv, psta->cmn\.mac_addr\) == psta\)/)/'
mutant "join: a session begun that the call did not end" $S \
	's/if \(ended && !rtw_sta_session_live\(psta->session\)/if (!rtw_sta_session_live(psta->session)/'
mutant "join: the key zeroed with the port left open" $S \
	's/(\tspin_lock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)\tpsta->ieee8021x_blocked = _TRUE;\n/$1/'
mutant "join: the zeroed key left marked installed" $S \
	's/(\tpsta->ieee8021x_blocked = _TRUE;\n)\tpsta->bpairwise_key_installed = _FALSE;\n/$1/'
mutant "join: the port closed outside tx_key_lock" $S \
	's/(\tspin_lock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)(\tpsta->ieee8021x_blocked = _TRUE;\n)/$2$1/'
mutant "join: the TX key zeroed outside tx_key_lock" $S \
	's/(\t_rtw_memset\(&psta->dot118021x_UncstKey, [^\n]*\n\t_rtw_memset\(&psta->dot11tkiptxmickey, [^\n]*\n)(\tspin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)/$2$1/'
mutant "join: the TX key zeroed with the RX key, after the locks" $S \
	's/(\t_rtw_memset\(&psta->dot118021x_UncstKey, [^\n]*\n)(.*?)(\t_rtw_memset\(&psta->dot11tkiprxmickey, )/$2$1$3/s'
mutant "join: the fragments of the session that ended kept" $S \
	's/\n\trtw_rx_defrag_flush\(padapter, psta\);\n}/\n}/'
mutant "join: the fragments dropped before the session moved" $S \
	's/(\tbool ended;\n\n)(.*?)\n\trtw_rx_defrag_flush\(padapter, psta\);\n}/$1\trtw_rx_defrag_flush(padapter, psta);\n$2\n}/s'
mutant "join: the join zeroes the pairwise key in a live session" $M \
	's/\n\t\t\trtw_sta_pairwise_key_forget\(padapter, psta\);\n/\n\t\t\t_rtw_memset(\&psta->rx_key, 0, sizeof(psta->rx_key));\n/'
mutant "join: the fast transition zeroes the pairwise key in a live session" $M \
	's/\n\t\trtw_sta_pairwise_key_forget\(padapter, psta\);\n/\n\t\t_rtw_memset(\&psta->dot11tkiprxmickey, 0, sizeof(union Keytype));\n/'

mutant "llc: no length check" $B \
	's/\tif \(len < body_off \+ RTW_BODY_SNAP_LEN \+ 2\)\n\t\treturn RTW_RX_LLC_SHORT;\n//'
mutant "llc: the EtherType not counted in the length check" $B \
	's/if \(len < body_off \+ RTW_BODY_SNAP_LEN \+ 2\)/if (len < body_off + RTW_BODY_SNAP_LEN)/'
mutant "llc: IPX stripped" $B \
	's/ && type != RTW_BODY_ETH_P_IPX//'
mutant "llc: AppleTalk ARP stripped" $B \
	's/ && type != RTW_BODY_ETH_P_AARP//'
mutant "llc: bridge tunnel kept" $B \
	's/\n\t    \|\| !memcmp\(llc, bridge_tunnel, RTW_BODY_SNAP_LEN\)\)/)/'
mutant "llc: the last byte of the OUI not compared" $B \
	's/!memcmp\(llc, rfc1042, RTW_BODY_SNAP_LEN\)/!memcmp(llc, rfc1042, RTW_BODY_SNAP_LEN - 1)/'
mutant "site: the LLC/SNAP header looked for in front of the IV" $R \
	's/(\tllc = rtw_rx_llc_kind\(ptr, precvframe->u\.hdr\.len,\n\t\t\t      pattrib->hdrlen) \+ pattrib->iv_len/$1/'
mutant "site: a body too short for an LLC/SNAP header converted" $R \
	's/(\tif \(llc == RTW_RX_LLC_SHORT\) \{\n\t\trtw_rx_drop\([^\n]*\n)\t\treturn _FAIL;\n/$1/'
mutant "site: every body taken for RFC 1042" $R \
	's/\tbsnaphdr = llc == RTW_RX_LLC_STRIP;/\tbsnaphdr = _TRUE;/'

mutant "mgmt: no length check" $B \
	's/\tif \(len < hdrlen \+ iv_len \+ icv_len \+ rtw_rx_mgmt_fixed_len\(stype\)\)\n\t\treturn 0;\n//'
mutant "mgmt: the fixed fields not counted" $B \
	's/if \(len < hdrlen \+ iv_len \+ icv_len \+ rtw_rx_mgmt_fixed_len\(stype\)\)/if (len < hdrlen + iv_len + icv_len)/'
mutant "mgmt: the MIC counted in the body" $B \
	's/\*data_len = len - hdrlen - iv_len - icv_len;/*data_len = len - hdrlen - iv_len;/'
mutant "site: a protected management frame too short for its subtype decrypted" $R \
	's/(\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_MGMT_SHORT\);\n)\t\tgoto fail;\n/$1/'
mutant "site: the body of a protected management frame taken by the wrong subtype" $R \
	's/(pattrib->icv_len,\n\t\t\t\t   )subtype, &data_len\)\)/${1}WIFI_ACTION, \&data_len))/'

D=rtw_rx_defrag.h
mutant "defrag: fragment number not compared" $D \
	's/return f->frag == tail->frag \+ 1\n\t\t&& /return /'
mutant "defrag: a repeated fragment number taken" $D \
	's/f->frag == tail->frag \+ 1/f->frag >= tail->frag/'
mutant "defrag: sequence number not compared" $D \
	's/\t\t&& f->seq == tail->seq\n//'
mutant "defrag: protection not compared" $D \
	's/\t\t&& f->privacy == tail->privacy\n//'
mutant "defrag: cipher not compared" $D \
	's/\t\t&& f->encrypt == tail->encrypt\n//'
mutant "defrag: key not compared" $D \
	's/\t\t&& f->key == tail->key\n//'
mutant "defrag: packet numbers not compared" $D \
	's/\t\t&& \(!tail->key \|\| rtw_rx_pn_frag_follows\(tail->ccmp, tail->pn, f->pn\)\)\n//'
mutant "defrag: packet numbers compared as TKIP for CCMP" $D \
	's/rtw_rx_pn_frag_follows\(tail->ccmp, /rtw_rx_pn_frag_follows(0, /'
mutant "defrag: frame type not compared" $D \
	's/\t\t&& f->ftype == tail->ftype\n//'
mutant "defrag: transmitter not compared" $D \
	's/\t\t&& memcmp\(f->ta, tail->ta, 6\) == 0\n//'
mutant "defrag: transmitter compared in 5 bytes" $D \
	's/memcmp\(f->ta, tail->ta, 6\)/memcmp(f->ta, tail->ta, 5)/'
mutant "defrag: no timeout" $D \
	's/\n\t\t&& ms <= RTW_RX_DEFRAG_TIMEOUT_MS;/;/'
mutant "defrag: a negative elapsed time taken for a short one" $D \
	's/const struct rtw_rx_frag \*f, u32 ms\)/const struct rtw_rx_frag *f, s32 ms)/'
mutant "defrag: the timeout one millisecond short" $D \
	's/ms <= RTW_RX_DEFRAG_TIMEOUT_MS/ms < RTW_RX_DEFRAG_TIMEOUT_MS/'
mutant "defrag: the join takes any fragment number" $D \
	's/return frag == curfrag && seq == msdu_seq;/return seq == msdu_seq;/'
mutant "defrag: the join takes any sequence number" $D \
	's/return frag == curfrag && seq == msdu_seq;/return frag == curfrag;/'
mutant "defrag: the MSDU cap without the MIC" $D \
	's/#define RTW_RX_DEFRAG_MAX_BODY\t\t\(2304 \+ 8\)/#define RTW_RX_DEFRAG_MAX_BODY\t\t2304/'
mutant "defrag: the MSDU cap without the header" $D \
	's/return hdrlen \+ iv_len \+ RTW_RX_DEFRAG_MAX_BODY;/return iv_len + RTW_RX_DEFRAG_MAX_BODY;/'
mutant "defrag: no room check" $D \
	's/if \(len > room \|\| have \+ len > max_len\)/if (have + len > max_len)/'
mutant "defrag: no MSDU cap" $D \
	's/if \(len > room \|\| have \+ len > max_len\)/if (len > room)/'
mutant "defrag: the room one byte larger" $D \
	's/if \(len > room \|\| /if (len > room + 1 || /'
mutant "defrag: no packet number span check" $D \
	's/\tif \(last - first > 0xffff\)\n\t\treturn 0;\n//'
mutant "defrag: the queues may hold the whole pool" $D \
	's/\(\(pool\) \/ 4\)/(pool)/'
mutant "defrag: the queues may hold a third of the pool" $D \
	's/\(\(pool\) \/ 4\)/((pool) \/ 3)/'
mutant "defrag: a queue at the time limit taken for one past it" $D \
	's/return ms > RTW_RX_DEFRAG_TIMEOUT_MS;/return ms >= RTW_RX_DEFRAG_TIMEOUT_MS;/'
mutant "defrag: no queue is ever past the time limit" $D \
	's/return ms > RTW_RX_DEFRAG_TIMEOUT_MS;/return 0;/'
mutant "defrag: a negative age taken for a short one" $D \
	's/rtw_rx_defrag_expired\(u32 ms\)/rtw_rx_defrag_expired(s32 ms)/'
mutant "defrag: the share full one frame late" $D \
	's/return parked >= share;/return parked > share;/'
mutant "defrag: an untrusted fragment takes the place of a queue" $D \
	's/if \(trusted && untrusted_waits\)/if (untrusted_waits)/'
mutant "defrag: a trusted fragment takes the place of a trusted queue" $D \
	's/if \(trusted && untrusted_waits\)/if (trusted)/'
mutant "defrag: a fragment below the share not simply parked" $D \
	's/\tif \(!rtw_rx_defrag_full\(parked, share\)\)\n\t\treturn RTW_RX_DEFRAG_PARK;\n//'
mutant "defrag: a queue that began trusted gives way" $D \
	's/return !queued_trusted && /return /'
mutant "defrag: the youngest untrusted queue gives way" $D \
	's/ms > have_ms/ms < have_ms/'
mutant "site: a fragment described without its transmitter" $R \
	's/\tf->ta = h->attrib\.ta;\n/\tf->ta = (const u8 *)"\\0\\0\\0\\0\\0";\n/'
mutant "site: a fragment described without its key" $R \
	's/\tf->key = h->rx_key;\n/\tf->key = NULL;\n/'
mutant "site: a fragment described without its cipher kind" $R \
	's/\tf->ccmp = h->attrib\.encrypt == _AES_;\n/\tf->ccmp = 0;\n/'
mutant "site: the queue takes a fragment without asking the rule" $R \
	's/\treturn rtw_rx_frag_follows\(&tail, &f, rtw_get_passing_time_ms\(start\)\);/\treturn _TRUE;/'
mutant "site: the clock not started at a first fragment" $R \
	's/\t\tpsta->sta_recvpriv\.defrag_start = rtw_get_current_time\(\);\n//'
mutant "site: a group-addressed fragment queued" $R \
	's/\tif \(IS_MCAST\(pfhdr->attrib\.ra\)\) \{\n\t\trtw_rx_drop\(&padapter->recvpriv, RTW_RX_DROP_DEFRAG\);\n[^\n]*\n[^\n]*\n\t\}\n//'
mutant "site: the join copies without the rule" $R \
	's/\t\tif \(!rtw_rx_defrag_append\([^\n]*\n[^\n]*\n\t\t\tgoto drop;\n/\t\t_rtw_memcpy(pfhdr->rx_tail, pnfhdr->rx_data, pnfhdr->len);\n/'
mutant "site: the join takes a first fragment of any number" $R \
	's/\tif \(!rtw_rx_defrag_in_order\(curfragnum, pfhdr->attrib\.seq_num, pfhdr->attrib\.frag_num, pfhdr->attrib\.seq_num\)\)\n\t\tgoto drop;\n//'
mutant "site: the join takes fragments out of order" $R \
	's/\t\tif \(!rtw_rx_defrag_in_order\(curfragnum, [^\n]*\n\t\t\tgoto drop;\n//'
mutant "site: the MSDU cap left out" $R \
	's/\tmax_len = rtw_rx_defrag_max_len\(pfhdr->attrib\.hdrlen, pfhdr->attrib\.iv_len\);/\tmax_len = 0xffff;/'
mutant "site: the packet number span not checked" $R \
	's/\tif \(pfhdr->rx_key && !rtw_rx_defrag_pn_span\(pfhdr->attrib\.pn, last_pn, &pfhdr->attrib\.pn_span\)\)\n\t\tgoto drop;\n/\tpfhdr->attrib.pn_span = (u16)(last_pn - pfhdr->attrib.pn);\n/'
mutant "site: a fragment whose station left dropped uncounted" $R \
	's/(\t\t\/\* no station, no defrag queue: [^\n]*\n)\t\trtw_rx_drop\([^\n]*\n/$1/'
mutant "site: a fragment whose association ended dropped uncounted" $R \
	's/(\tif \(!rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)\) \{\n\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n)\t\trtw_rx_drop\([^\n]*\n/$1/'

# the functions themselves, run by the cut test (test_cut.c)
mutant_cut "cut: a fragment of a new session joins the old one's (the old code)" $R \
	's/\t\tpsta->sta_recvpriv\.defrag_session = session;\n\t\} else if \(psta->sta_recvpriv\.defrag_session != session\) \{\n.*?\t\treturn NULL;\n(\t\} else if \(!recvframe_defrag_continues\()/$1/s'
mutant_cut "cut: a continuation of another session joins the queue" $R \
	's/\t\} else if \(psta->sta_recvpriv\.defrag_session != session\) \{\n.*?\t\treturn NULL;\n(\t\} else if \(!recvframe_defrag_continues\()/$1/s'
mutant_cut "cut: the session of a queue not taken at its first fragment" $R \
	's/\t\tpsta->sta_recvpriv\.defrag_session = session;\n//'
mutant_cut "cut: the old session's fragments left waiting" $R \
	's/(\t\} else if \(psta->sta_recvpriv\.defrag_session != session\) \{\n.*?)\t\trecvframe_defrag_q_drop\(padapter, pdefrag_q\);\n/$1/s'
mutant_cut "cut: a fragment of another session left with the queue's lock held" $R \
	's/(\t\} else if \(psta->sta_recvpriv\.defrag_session != session\) \{\n.*?)\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n/$1/s'
mutant_cut "cut: an MSDU past its time limit kept by the two refusals (the old code)" $R \
	's/\trecvframe_defrag_q_expire\(padapter, pdefrag_q, psta->sta_recvpriv\.defrag_start\);\n//'
mutant_cut "cut: an MSDU dropped by the next fragment while its time limit has not passed" $R \
	's/(\tif \()(rtw_rx_defrag_expired\(rtw_get_passing_time_ms\(start\)\)\)\n\t\trecvframe_defrag_q_drop\(adapter, defrag_q\);)/$1!$2/'
mutant_cut "cut: an MSDU past its time limit dropped only behind the refusal of a fragment that is not the peer's" $R \
	's/(\trecvframe_defrag_q_expire\(padapter, [^\n]*\n)(.*?\tif \(!rtw_rx_frag_joins\([^\n]*\n.*?\n\t\}\n)/$2$1/s'
mutant_cut "cut: an MSDU past its time limit dropped only behind both refusals" $R \
	's/(\trecvframe_defrag_q_expire\(padapter, [^\n]*\n)(.*?\tif \(recvframe_defrag_copy\(pdefrag_q, [^\n]*\n.*?\n\t\}\n)/$2$1/s'
mutant_cut "cut: the expiry passes over a queue that holds an MSDU" $R \
	's/(static void recvframe_defrag_q_expire\([^\n]*\n\{\n\tif \(_rtw_queue_empty\(defrag_q\) == )_TRUE\)/${1}_FALSE)/'
mutant_cut "cut: a stale TKIP frame has its MIC checked and a failure reported (the old code)" $R \
	's/\t\tif \(precvframe->u\.hdr\.trust == RTW_RX_STALE\) \{\n\t\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_REPLAY\);\n\t\t\tres = _FAIL;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant_cut "cut: a stale TKIP frame dropped uncounted" $R \
	's/(\t\tif \(precvframe->u\.hdr\.trust == RTW_RX_STALE\) \{\n)\t\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_REPLAY\);\n/$1/'
mutant_cut "cut: a stale TKIP frame counted as a MIC failure" $R \
	's/(\t\tif \(precvframe->u\.hdr\.trust == RTW_RX_STALE\) \{\n\t\t\trtw_rx_drop\(&adapter->recvpriv, )RTW_RX_DROP_REPLAY\);/${1}RTW_RX_SKIP_DECRYPT);/'
mutant_cut "cut: a stale TKIP frame taken" $R \
	's/(\t\tif \(precvframe->u\.hdr\.trust == RTW_RX_STALE\) \{\n\t\t\trtw_rx_drop\([^\n]*\n)\t\t\tres = _FAIL;\n/$1\t\t\tres = _SUCCESS;\n/'

rm -rf "$tmp"
mv_summary
