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
tmp=mutant.tmp
iters=${MUTANT_ITERS:-3000}
# MUTANT_ONLY=<text>: run only the entries whose name holds it
only=${MUTANT_ONLY:-}
fail=0 total=0

# every header the tests include and every source file "make wiring" reads
scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtw_rx_body.h "$inc"/rtw_rx_frame.h "$core"/rtw_wlan_util.c "$core"/rtw_recv.c "$core"/rtw_sta_mgt.c "$tmp"/ || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || return 2
	make -s CORE="$tmp" wiring >"$tmp/run.log" 2>&1 || return 1
	# a sanitizer abort is a failed run; the shell's report of it is not output
	sh -c '"$0" "$1" >>"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null || return 1
	return 0
}

# The scratch copy must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with no rule removed (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	total=$((total + 1))
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	case $file in *.c) orig=$core/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	passes
	case $? in
	0) echo "SURVIVED $name"; fail=$((fail + 1)) ;;
	2) echo "NOBUILD  $name (see $tmp/build.log)"; fail=$((fail + 1)) ;;
	*) echo "killed   $name" ;;
	esac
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
mutant "site: the RX path hands over a frame shorter than an Ethernet header" $R \
	's/\tif \(ntohs\(ehdr->h_proto\) == 0x888e && pkt_len >= ETH_HLEN\)\n/\tif (ntohs(ehdr->h_proto) == 0x888e)\n/'

S=rtw_sta_mgt.c
mutant "tcp: no length check for the IP header" $B \
	's/len < RTW_BODY_ETH_HLEN \+ RTW_BODY_IPV4_HLEN \|\| //'
mutant "tcp: any EtherType taken for IPv4" $B \
	's/ \|\| eth\[12\] != 0x08 \|\| eth\[13\] != 0x00\)/)/'
mutant "tcp: any IP protocol taken for TCP" $B \
	's/\tif \(ip\[9\] != 6\)\n\t\treturn 0;\n//'
mutant "tcp: no length check for the TCP header" $B \
	's/\tif \(len < RTW_BODY_ETH_HLEN \+ ihl \+ RTW_BODY_TCP_HLEN\)\n\t\treturn 0;\n//'
mutant "tcp: an IHL below 5 taken for an IP header" $B \
	's/\tif \(ihl < RTW_BODY_IPV4_HLEN\)\n\t\treturn 0;\n//'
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
	's/(\t\t\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_DATA_SHORT\);\n\t\t\t\tres = _FAIL;\n)\t\t\t\tgoto exit;\n/$1/'
mutant "site: the MIC length taken from a length the frame does not have" $R \
	's/rtw_rx_tkip_mic_body\(precvframe->u\.hdr\.len, /rtw_rx_tkip_mic_body(precvframe->u.hdr.len + 8, /'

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

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
