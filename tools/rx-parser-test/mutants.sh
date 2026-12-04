#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one guard at a time from a scratch
# copy of the parser, rebuild, and require the test run to fail (a failed
# check or a sanitizer report). A mutant that survives means that guard is
# not tested; a pattern that no longer matches the source is an error too,
# so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${PARSER_INC:-../../include}
core=${CORE:-../../core}
tmp=mutant.tmp
iters=${MUTANT_ITERS:-3000}
fail=0 total=0

mutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtl8814a_rxparse.h "$inc"/rtw_rx_frame.h "$inc"/rtw_rx_radiotap.h "$inc"/rtl8814a_recv.h "$core"/rtw_security.c "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	[ "$file" = rtw_security.c ] && orig=$core/$file
	if cmp -s "$orig" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a removed guard may leave a variable unused: warnings are not the point here
	rm -f ccmp_extract.h
	if ! make -s OUT="$tmp/t" PARSER_INC="$tmp" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

P=rtl8814a_rxparse.h
mutant "length chain not checked against the transfer" $P \
	's/pkt_len == 0 \|\| pkt_offset > agg->remain/pkt_len == 0/'
mutant "zero length accepted" $P \
	's/pkt_len == 0 \|\| pkt_offset > agg->remain/pkt_offset > agg->remain/'
mutant "remainder of one descriptor parsed" $P \
	's/agg->remain <= RTL8814A_RXD_SIZE/agg->remain < RTL8814A_RXD_SIZE/'
mutant "step past the transfer not clamped" $P \
	's/if \(step >= agg->remain\) \{\n\t\tagg->remain = 0;\n\t\} else \{\n(\t\tagg->pos \+= step;\n\t\tagg->remain -= step;\n)\t\}/$1/'
mutant "step not padded to 8 bytes" $P \
	's/step = \(pkt_offset \+ 7\) & ~7u;/step = pkt_offset;/'
mutant "driver-info size not checked" $P \
	's/if \(drvinfo_sz != 0 && drvinfo_sz != RTL8814A_RX_PHYST_SIZE\)\n\t\treturn RTL8814A_RX_BAD_DRVINFO;\n//'
mutant "oversize length accepted" $P \
	's/if \(pkt_len > RTL8814A_RX_MAX_PKT_LEN\)\n\t\treturn RTL8814A_RX_BAD_LEN;\n//'
mutant "rate not checked" $P \
	's/if \(pkt->rate > RTL8814A_RX_RATE_MAX\)\n\t\t\treturn RTL8814A_RX_BAD_RATE;\n//'
mutant "PHY status without driver info accepted" $P \
	's/if \(\(dw0 & \(1u << 26\)\) && drvinfo_sz == 0\)\n\t\t\treturn RTL8814A_RX_BAD_PHYST;\n//'
mutant "error frames handed on unasked" $P \
	's/if \(!agg->pass_errors \|\| pkt->is_c2h \|\| pkt_len < min_len\)/if (pkt->is_c2h || pkt_len < min_len)/'
mutant "short error frames handed on" $P \
	's/if \(!agg->pass_errors \|\| pkt->is_c2h \|\| pkt_len < min_len\)/if (!agg->pass_errors || pkt->is_c2h)/'
mutant "corrupt firmware reports handed on" $P \
	's/if \(!agg->pass_errors \|\| pkt->is_c2h \|\| pkt_len < min_len\)/if (!agg->pass_errors || pkt_len < min_len)/'
mutant "runt not dropped" $P \
	's/if \(pkt_len < min_len\)\n\t\t\treturn RTL8814A_RX_RUNT;\n//'
mutant "runt minimum ignores the FCS" $P \
	's/min_len = RTL8814A_RX_MIN_FRAME_LEN \+ agg->fcs_len;/min_len = RTL8814A_RX_MIN_FRAME_LEN;/'
mutant "runt minimum assumes an FCS" $P \
	's/min_len = RTL8814A_RX_MIN_FRAME_LEN \+ agg->fcs_len;/min_len = RTL8814A_RX_MIN_FRAME_LEN + RTL8814A_RX_FCS_LEN;/'
mutant "FCS not stripped" $P \
	's/if \(!agg->keep_fcs\)\n\t\t\tpkt_len -= agg->fcs_len;\n//'
mutant "payload offset ignores the shift" $P \
	's/pkt->data = desc \+ RTL8814A_RXD_SIZE \+ drvinfo_sz \+ shift_sz;/pkt->data = desc + RTL8814A_RXD_SIZE + drvinfo_sz;/'
mutant "payload offset ignores the driver info" $P \
	's/pkt->data = desc \+ RTL8814A_RXD_SIZE \+ drvinfo_sz \+ shift_sz;/pkt->data = desc + RTL8814A_RXD_SIZE + shift_sz;/'

mutant "C2H: empty report accepted" $P \
	's/if \(len <= RTL8814A_C2H_HDR_SIZE \|\| len > RTL8814A_C2H_MAX_LEN\)/if (len > RTL8814A_C2H_MAX_LEN)/'
mutant "C2H: oversize report accepted" $P \
	's/if \(len <= RTL8814A_C2H_HDR_SIZE \|\| len > RTL8814A_C2H_MAX_LEN\)/if (len <= RTL8814A_C2H_HDR_SIZE)/'
mutant "C2H: per-ID minimum not applied" $P \
	's/if \(c2h->plen < rtl8814a_c2h_min_plen\(c2h->id\)\)\n\t\treturn RTL8814A_C2H_SHORT;\n//'
mutant "C2H: RA report minimum too small" $P \
	's/return 4;\t\/\* rate, MAC ID, -, state \*\//return 3;/'
mutant "C2H: TX report minimum too small" $P \
	's/return 6;\t\/\* MAC ID, TX ok, TX fail, initial rate \*\//return 5;/'
mutant "C2H: TX statistics minimum too small" $P \
	's/return 5;\t\/\* index, packets, retries \*\//return 4;/'
mutant "C2H: debug code minimum too small" $P \
	's/return 12;\t\/\* function, number, five 16-bit values \*\//return 11;/'
mutant "trace: text not bounded by the report" $P \
	's/while \(n < left && n < room - 1\) \{/while (n < room - 1) {/'
mutant "trace: text not bounded by the buffer" $P \
	's/while \(n < left && n < room - 1\) \{/while (n < left) {/'
mutant "trace: report without text walked" $P \
	's/if \(room == 0 \|\| \*off >= len \|\| len - \*off <= 3\)/if (room == 0 || *off >= len)/'
mutant "trace: next message past the report" $P \
	's/ && left - n >= 2 && text\[n\] != /  \&\& text[n] != /'

H=rtw_rx_frame.h
mutant "header: frames shorter than an ACK classified" $H \
	's/if \(len < RTW_RX_HDR_MIN\)\n\t\treturn RTW_RX_HDR_SHORT;\n//'
mutant "header: version not checked" $H \
	's/if \(RTW_RX_FC_VERSION\(f\) != 0\)\n\t\treturn RTW_RX_HDR_VERSION;\n//'
mutant "header: control frame length not checked" $H \
	's/if \(len < h->hdrlen\)\n\t\t\treturn RTW_RX_HDR_SHORT;\n//'
mutant "header: BAR as short as other control frames" $H \
	's/h->hdrlen = RTW_RX_HDR_A2 \+ 4;/h->hdrlen = RTW_RX_HDR_A2;/'
mutant "header: control wrapper given a transmitter" $H \
	's/h->stype == RTW_RX_STYPE_ACK \|\| h->stype == RTW_RX_STYPE_CTS\n\t\t\t\|\| h->stype == RTW_RX_STYPE_CTRL_WRAPPER\)/h->stype == RTW_RX_STYPE_ACK || h->stype == RTW_RX_STYPE_CTS)/'
mutant "header: management fixed fields not required" $H \
	's/if \(len < \(u32\)RTW_RX_HDR_A3 \+ rtw_rx_mgmt_fixed_len\(h->stype\)\)\n\t\t\treturn RTW_RX_HDR_MGMT_SHORT;\n//'
mutant "header: management header not required" $H \
	's/h->hdrlen = RTW_RX_HDR_A3;\n\t\tif \(len < RTW_RX_HDR_A3\)\n\t\t\treturn RTW_RX_HDR_SHORT;\n\t\tif \(len < \(u32\)RTW_RX_HDR_A3 \+/h->hdrlen = RTW_RX_HDR_A3;\n\t\tif (len < (u32)RTW_RX_HDR_A3 +/'
mutant "header: address 4 not counted" $H \
	's/h->hdrlen \+= 6;\t\t\/\* address 4 \*\///'
mutant "header: QoS control not counted" $H \
	's/h->hdrlen \+= 2;\t\t\/\* QoS control \*\///'
mutant "header: HT control not counted" $H \
	's/if \(h->order\)\n\t\t\t\th->hdrlen \+= 4;\n//'
mutant "header: HT control counted without QoS" $H \
	's/(\t\tif \(h->qos\) \{\n\t\t\th->hdrlen \+= 2;[^\n]*\n(?:[^\n]*\n)\t\t\tif \(h->order\)\n\t\t\t\th->hdrlen \+= 4;\n\t\t\})/$1\n\t\tif (!h->qos \&\& h->order)\n\t\t\th->hdrlen += 4;/'
mutant "header: IV and ICV of a protected frame not required" $H \
	's/\(u32\)h->hdrlen \+ \(h->prot \? 8 : 0\)/(u32)h->hdrlen/'
mutant "header: data header not required" $H \
	's/if \(len < \(u32\)h->hdrlen \+ \(h->prot \? 8 : 0\)\)\n\t\t\treturn RTW_RX_HDR_DATA_SHORT;\n//'
mutant "accessor: transmitter address of a short frame" $H \
	's/if \(len < RTW_RX_HDR_A2\)\n\t\treturn NULL;\n//'
mutant "accessor: transmitter address of an ACK" $H \
	's/if \(stype == RTW_RX_STYPE_ACK \|\| stype == RTW_RX_STYPE_CTS\n\t\t\t\|\| stype == RTW_RX_STYPE_CTRL_WRAPPER\)\n\t\t\treturn NULL;\n//'
mutant "accessor: BSSID of a short frame" $H \
	's/if \(len < RTW_RX_HDR_A3\)\n\t\treturn NULL;\n\ttype = /type = /'
mutant "accessor: BSSID of a control frame" $H \
	's/if \(type != RTW_RX_FTYPE_MGMT && type != RTW_RX_FTYPE_DATA\)\n\t\treturn NULL;\n//'

R=rtw_rx_radiotap.h
mutant "radiotap: RX flags not aligned" $R \
	's/\t\/\* RX flags: u16 \*\/\n\tlen = \(len \+ 1\) & ~1u;\n/\t\/* RX flags: u16 *\/\n/'
mutant "radiotap: A-MPDU status not aligned" $R \
	's/len = \(len \+ 3\) & ~3u;\n//'
# The VHT field's alignment is not mutated: with the fields in front of it today it
# always starts at an even offset, so removing the alignment changes no output.
mutant "radiotap: no extension bit before the chain words" $R \
	's/\tif \(left\)\n\t\tpresent \|= \(1u << RTW_RTAP_EXT\) \| \(1u << RTW_RTAP_NAMESPACE\);\n//'
mutant "radiotap: last chain word announces another" $R \
	's/if \(--left\)\n/--left;\n/'
mutant "radiotap: common antenna field kept with chains" $R \
	's/if \(!chains\) \{\n\t\tpresent \|= 1u << RTW_RTAP_ANTENNA;/{\n\t\tpresent |= 1u << RTW_RTAP_ANTENNA;/'
mutant "radiotap: chain bits past the fourth counted" $R \
	's/u8 chains = in->chain_mask & \(\(1u << RTW_RX_RTAP_CHAINS\) - 1\);/u8 chains = in->chain_mask;/'
mutant "radiotap: chain antenna index wrong" $R \
	's/buf\[len\+\+\] = \(u8\)i;/buf[len++] = 0;/'
mutant "radiotap: signal emitted when unknown" $R \
	's/if \(in->have_signal\) \{/if (in->have_bw) {/'
mutant "radiotap: presence words not counted in the length" $R \
	's/len = 4 \+ 4 \* words;/len = 8;/'
mutant "radiotap: HT bandwidth claimed for 80 MHz" $R \
	's/if \(in->have_bw && in->bw <= RTW_RTAP_BW_40\) \{/if (in->have_bw) {/'

S=rtw_security.c
mutant "CCMP: MIC mismatch not reported" $S \
	's/pframe\(%x\) != computed\(%x\)\\n",\n\t\t\t\ti, pframe\[hdrlen \+ 8 \+ plen - 8 \+ i\], chain_buffer\[i\]\);\n\t\t\tres = _FAIL;/pframe(%x) != computed(%x)\\n",\n\t\t\t\ti, pframe[hdrlen + 8 + plen - 8 + i], chain_buffer[i]);/'
mutant "CCMP: payload without room for a MIC accepted" $S \
	's/\tif \(plen < 8\)\n\t\treturn _FAIL;\n//'
mutant "CCMP: MIC compared at the wrong offset" $S \
	's/if \(pframe\[hdrlen \+ 8 \+ plen - 8 \+ i\] != chain_buffer\[i\]\) \{/if (pframe[hdrlen + plen - 8 + i] != chain_buffer[i]) {/'
mutant "CCMP: MIC over one block less of the payload" $S \
	's/(\tpayload_remainder = \(plen - 8\) % 16;\n\tnum_blocks = \(plen - 8\) \/ 16;\n\n\t\/\* Find start of payload \*\/)/\tpayload_remainder = 0;\n\tnum_blocks = (plen - 8) \/ 16;\n\n\t\/* Find start of payload *\//'
# errors the two directions would share: only the known answers see these
mutant "CCMP: wrong flags in the first MIC block" $S \
	's/mic_iv\[0\] = 0x59;/mic_iv[0] = 0x41;/'
mutant "CCMP: first byte of address 1 not authenticated" $S \
	's/mic_header1\[4\] = mpdu\[4\];       \/\* A1 \*\//mic_header1[4] = 0;/'
mutant "CCMP: address 3 not authenticated" $S \
	's/mic_header2\[0\] = mpdu\[16\];    \/\* A3 \*\//mic_header2[0] = 0;/'
mutant "CCMP: packet number reversed in the nonce" $S \
	's/mic_iv\[i\] = pn_vector\[13 - i\];/mic_iv[i] = pn_vector[i - 8];/; s/ctr_preload\[i\] =    pn_vector\[13 - i\];/ctr_preload[i] =    pn_vector[i - 8];/'
mutant "CCMP: TID left out of the nonce" $S \
	's/mic_iv\[1\] = mpdu\[24\] & 0x0f;   \/\* mute bits 7-4   \*\//mic_iv[1] = 0;/; s/ctr_preload\[1\] = mpdu\[24\] & 0x0f;/ctr_preload[1] = 0;/'
mutant "CCMP: QoS control not authenticated" $S \
	's/mic_header2\[8\] = mpdu\[24\] & 0x0f; \/\* mute bits 15 - 4 \*\//mic_header2[8] = 0;/'
mutant "CCMP: Retry bit authenticated" $S \
	's/mic_header1\[3\] = mpdu\[1\] & 0xc7;/mic_header1[3] = mpdu[1] \& 0xcf;/'
mutant "AES: one S-box entry wrong" $S \
	's/0x63, 0x7c, 0x77, 0x7b,/0x63, 0x7c, 0x77, 0x7a,/'

rm -f ccmp_extract.h
rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
