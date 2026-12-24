#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break rtw_rx_quality.h or the vendor
# namespace of rtw_rx_radiotap.h one way at a time in a scratch copy, rebuild,
# and require the test run to fail. A mutant that survives means that rule is
# not tested; a pattern that no longer matches its header is an error too, so
# this list cannot silently rot.
#
# Each entry: name | header | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
host=$(cd "${HOST:-../rx-parser-test}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c prints
# "FAIL <function>:<line>: <what>") or a report of the sanitizers the test
# is built with: a header that writes past the buffer its contract names
MV_FAIL='^FAIL [^ :]+:[0-9]+: |ERROR: AddressSanitizer: |runtime error: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. HOST="$host" WARN=-w rx_quality_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/rx_quality_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile main.c "$inc"/rtw_rx_quality.h "$inc"/rtw_rx_radiotap.h "$tmp"/ || exit 2
}

mutant() {
	name=$1 hdr=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$hdr"
	if cmp -s "$inc/$hdr" "$tmp/$hdr"; then
		mv_abort "$name" "STALE: the pattern does not match $hdr"
		return
	fi
	# a build that fails has no failure line and comes out aborted
	run
	mv_judge "$name" "$?" "$tmp/build.log" --run "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

Q=rtw_rx_quality.h
R=rtw_rx_radiotap.h

mutant "the values are read whenever the user asked, with no interface that takes monitor frames" $Q \
	's/return on && \(monitor \|\| vif\);/return on;/'
mutant "the values are read while an interface takes monitor frames, asked or not" $Q \
	's/return on && \(monitor \|\| vif\);/return monitor || vif;/'
mutant "a monitor vif beside a station gets no values" $Q \
	's/return on && \(monitor \|\| vif\);/return on \&\& monitor;/'
mutant "an adapter in monitor mode gets no values without a vif" $Q \
	's/return on && \(monitor \|\| vif\);/return on \&\& vif;/'
mutant "a CCK frame gets quality values" $Q \
	's/if \(!physt \|\| rate <= RTW_RX_QUAL_RATE_CCK_LAST \|\| rate > RTW_RX_QUAL_RATE_VHT_LAST\)/if (!physt || rate > RTW_RX_QUAL_RATE_VHT_LAST)/'
mutant "a rate code that is none gets quality values" $Q \
	's/if \(!physt \|\| rate <= RTW_RX_QUAL_RATE_CCK_LAST \|\| rate > RTW_RX_QUAL_RATE_VHT_LAST\)/if (!physt || rate <= RTW_RX_QUAL_RATE_CCK_LAST)/'
mutant "the last CCK rate is taken for an OFDM rate" $Q \
	's/#define RTW_RX_QUAL_RATE_CCK_LAST\t0x03/#define RTW_RX_QUAL_RATE_CCK_LAST\t0x02/'
mutant "the first OFDM rate is taken for a CCK rate" $Q \
	's/#define RTW_RX_QUAL_RATE_CCK_LAST\t0x03/#define RTW_RX_QUAL_RATE_CCK_LAST\t0x04/'
mutant "the values of the frame before are left where a frame has none" $Q \
	's/\tmemset\(q, 0, sizeof\(\*q\)\);\n//'
mutant "a path that is off has a ratio" $Q \
	's/\t\tif \(!\(rx_paths & \(1u << i\)\)\)\n\t\t\tcontinue;\n(\t\tq->snr\[i\])/$1/'
mutant "a path that is off has an offset" $Q \
	's/\t\tif \(!\(rx_paths & \(1u << i\)\)\)\n\t\t\tcontinue;\n(\t\tq->cfo_short\[i\])/$1/'
mutant "the ratio of path B is read where path A's lies" $Q \
	's/RTW_RX_QUAL_OFF_SNR_AB, RTW_RX_QUAL_OFF_SNR_AB \+ 1, RTW_RX_QUAL_OFF_SNR_CD/RTW_RX_QUAL_OFF_SNR_AB, RTW_RX_QUAL_OFF_SNR_AB, RTW_RX_QUAL_OFF_SNR_CD/'
mutant "the ratio of paths C and D is read where the error vectors of C and D lie" $Q \
	's/RTW_RX_QUAL_OFF_SNR_CD, RTW_RX_QUAL_OFF_SNR_CD \+ 1 \};/RTW_RX_QUAL_OFF_EVM_CD, RTW_RX_QUAL_OFF_EVM_CD + 1 };/'
mutant "the ratio of paths A and B is read one byte early" $Q \
	's/#define RTW_RX_QUAL_OFF_SNR_AB\t\t15/#define RTW_RX_QUAL_OFF_SNR_AB\t\t14/'
mutant "the ratio of paths C and D is read one byte late" $Q \
	's/#define RTW_RX_QUAL_OFF_SNR_CD\t\t21/#define RTW_RX_QUAL_OFF_SNR_CD\t\t22/'
mutant "the error vector of streams 1 and 2 is read one byte late" $Q \
	's/#define RTW_RX_QUAL_OFF_EVM_AB\t\t13/#define RTW_RX_QUAL_OFF_EVM_AB\t\t14/'
mutant "the error vector of streams 3 and 4 is read one byte early" $Q \
	's/#define RTW_RX_QUAL_OFF_EVM_CD\t\t19/#define RTW_RX_QUAL_OFF_EVM_CD\t\t18/'
mutant "the error vector of the signal field is read one byte early" $Q \
	's/#define RTW_RX_QUAL_OFF_SIG_EVM\t\t25/#define RTW_RX_QUAL_OFF_SIG_EVM\t\t24/'
mutant "the offset of the short training field is read where the one of the frame's end lies" $Q \
	's/#define RTW_RX_QUAL_OFF_CFO_SHORT\t5/#define RTW_RX_QUAL_OFF_CFO_SHORT\t9/'
mutant "the offset of the frame's end is read one byte late" $Q \
	's/#define RTW_RX_QUAL_OFF_CFO_TAIL\t9/#define RTW_RX_QUAL_OFF_CFO_TAIL\t10/'
mutant "an error vector the chip did not measure is given as a value" $Q \
	's/\t\tif \(v == RTW_RX_QUAL_NO_EVM\)\n\t\t\tcontinue;\n//'
mutant "the mark of an error vector not measured is another value" $Q \
	's/#define RTW_RX_QUAL_NO_EVM\t\(-128\)/#define RTW_RX_QUAL_NO_EVM\t(-127)/'
mutant "a signal field's error vector the chip did not measure is given as a value" $Q \
	's/\t\tif \(v != RTW_RX_QUAL_NO_EVM\) \{\n(\t\t\tq->sig_evm = v;\n\t\t\tvalid \|= \(u16\)\(1u << RTW_RX_QUAL_V_SIG_EVM\);\n)\t\t\}\n/$1/'
mutant "an HT or VHT frame gets the error vector of a signal field" $Q \
	's/\tif \(rate <= RTW_RX_QUAL_RATE_OFDM_LAST\) \{\n(\t\tv = \(s8\)physt\[RTW_RX_QUAL_OFF_SIG_EVM\];)/\t{\n$1/'
mutant "every frame has the error vectors of four streams" $Q \
	's/for \(i = 0; i < streams; i\+\+\) \{/for (i = 0; i < RTW_RX_QUAL_PATHS; i++) {/'
mutant "a frame has the error vector of one stream fewer than its rate has" $Q \
	's/for \(i = 0; i < streams; i\+\+\) \{/for (i = 0; i + 1 < streams; i++) {/'
mutant "an HT rate has a stream per 10 codes" $Q \
	's/return \(rate - RTW_RX_QUAL_RATE_OFDM_LAST - 1\) \/ 8u \+ 1;/return (rate - RTW_RX_QUAL_RATE_OFDM_LAST - 1) \/ 10u + 1;/'
mutant "a VHT rate has a stream per 8 codes" $Q \
	's/return \(rate - RTW_RX_QUAL_RATE_HT_LAST - 1\) \/ 10u \+ 1;/return (rate - RTW_RX_QUAL_RATE_HT_LAST - 1) \/ 8u + 1;/'
mutant "the last HT rate is counted as a VHT rate" $Q \
	's/#define RTW_RX_QUAL_RATE_HT_LAST\t0x2b/#define RTW_RX_QUAL_RATE_HT_LAST\t0x2a/'
mutant "a legacy OFDM rate has a stream" $Q \
	's/if \(rate <= RTW_RX_QUAL_RATE_OFDM_LAST \|\| rate > RTW_RX_QUAL_RATE_VHT_LAST\)\n\t\treturn 0;/if (rate > RTW_RX_QUAL_RATE_VHT_LAST)\n\t\treturn 0;\n\tif (rate <= RTW_RX_QUAL_RATE_OFDM_LAST)\n\t\treturn 1;/'
mutant "the bit of a ratio is the bit of an error vector" $Q \
	's/valid \|= \(u16\)\(1u << \(RTW_RX_QUAL_V_SNR \+ i\)\);/valid |= (u16)(1u << (RTW_RX_QUAL_V_EVM + i));/'
mutant "the bit of an error vector is one too high" $Q \
	's/#define RTW_RX_QUAL_V_EVM\t\t4/#define RTW_RX_QUAL_V_EVM\t\t5/'
mutant "the bit of the signal field's error vector is one too low" $Q \
	's/#define RTW_RX_QUAL_V_SIG_EVM\t\t8/#define RTW_RX_QUAL_V_SIG_EVM\t\t7/'
mutant "the offset of the frame's end has no bit" $Q \
	's/valid \|= \(u16\)\(\(1u << \(RTW_RX_QUAL_V_CFO_SHORT \+ i\)\) \| \(1u << \(RTW_RX_QUAL_V_CFO_TAIL \+ i\)\)\);/valid |= (u16)(1u << (RTW_RX_QUAL_V_CFO_SHORT + i));/'
mutant "the mask of measurements is not handed out" $Q \
	's/\tq->valid = valid;\n//'
mutant "an offset is given for paths C and D too, out of other bytes" $Q \
	's/#define RTW_RX_QUAL_CFO_PATHS\t2/#define RTW_RX_QUAL_CFO_PATHS\t4/'
mutant "the header says it reads fewer bytes of a PHY status than it does" $Q \
	's/#define RTW_RX_QUAL_PHYST_LEN\t\t26/#define RTW_RX_QUAL_PHYST_LEN\t\t25/'

mutant "a header without the values is cleared to the length of one with them" $R \
	's/memset\(buf, 0, vendor \? RTW_RX_RTAP_QUAL_MAX_LEN : RTW_RX_RTAP_MAX_LEN\);/memset(buf, 0, RTW_RX_RTAP_QUAL_MAX_LEN);/'
mutant "a header with the values is cleared to the length of one without" $R \
	's/memset\(buf, 0, vendor \? RTW_RX_RTAP_QUAL_MAX_LEN : RTW_RX_RTAP_MAX_LEN\);/memset(buf, 0, RTW_RX_RTAP_MAX_LEN);/'
mutant "every header has the vendor namespace" $R \
	's/unsigned int vendor = qual \? 1 : 0;/unsigned int vendor = 1;/'
mutant "no header has the vendor namespace" $R \
	's/unsigned int vendor = qual \? 1 : 0;/unsigned int vendor = 0;/'
mutant "the vendor's presence word has no room" $R \
	's/\tlen \+= 4 \* vendor;\n//'
mutant "the namespace header is not aligned" $R \
	's/(\tif \(vendor\) \{\n)\t\tlen = \(len \+ 1\) & ~1u;\n/$1/'
mutant "the OUI is written in the other byte order" $R \
	's/buf\[len\] = RTW_RX_RTAP_OUI_0;\n\t\tbuf\[len \+ 1\] = RTW_RX_RTAP_OUI_1;\n\t\tbuf\[len \+ 2\] = RTW_RX_RTAP_OUI_2;/buf[len] = RTW_RX_RTAP_OUI_2;\n\t\tbuf[len + 1] = RTW_RX_RTAP_OUI_1;\n\t\tbuf[len + 2] = RTW_RX_RTAP_OUI_0;/'
mutant "the OUI is another" $R \
	's/#define RTW_RX_RTAP_OUI_1\t\t0xe0/#define RTW_RX_RTAP_OUI_1\t\t0xe1/'
mutant "the sub-namespace is not written" $R \
	's/\t\tbuf\[len \+ 3\] = RTW_RX_RTAP_QUAL_SUBNS;\n//'
mutant "the length a reader skips by is not written" $R \
	's/\t\trtw_rx_rtap_put16\(buf \+ len \+ 4, RTW_RX_RTAP_QUAL_LEN\);\n//'
mutant "the length a reader skips by counts the namespace header" $R \
	's/rtw_rx_rtap_put16\(buf \+ len \+ 4, RTW_RX_RTAP_QUAL_LEN\);/rtw_rx_rtap_put16(buf + len + 4, RTW_RX_RTAP_QUAL_LEN + 6);/'
mutant "the block is two bytes longer than the header says" $R \
	's/#define RTW_RX_RTAP_QUAL_LEN\t\t16/#define RTW_RX_RTAP_QUAL_LEN\t\t18/'
mutant "the namespace header is taken for five bytes" $R \
	's/(RTW_RX_RTAP_QUAL_LEN\);\n\t\tlen \+= )6;/${1}5;/'
mutant "the mask of measurements is not written" $R \
	's/\t\trtw_rx_rtap_put16\(buf \+ len, qual->valid\);\n//'
mutant "the ratios are written where the error vectors lie" $R \
	's/buf\[len \+ 2 \+ i\] = \(u8\)qual->snr\[i\];\n\t\t\tbuf\[len \+ 6 \+ i\] = \(u8\)qual->evm\[i\];/buf[len + 6 + i] = (u8)qual->snr[i];\n\t\t\tbuf[len + 2 + i] = (u8)qual->evm[i];/'
mutant "the error vector of the signal field is not written" $R \
	's/\t\tbuf\[len \+ 10\] = \(u8\)qual->sig_evm;\n//'
mutant "the offset of the frame's end is written over the one of the short training field" $R \
	's/buf\[len \+ 13 \+ i\] = \(u8\)qual->cfo_tail\[i\];/buf[len + 11 + i] = (u8)qual->cfo_tail[i];/'
mutant "the offsets are written one byte late" $R \
	's/buf\[len \+ 11 \+ i\] = \(u8\)qual->cfo_short\[i\];\n\t\t\tbuf\[len \+ 13 \+ i\] = \(u8\)qual->cfo_tail\[i\];/buf[len + 12 + i] = (u8)qual->cfo_short[i];\n\t\t\tbuf[len + 14 + i] = (u8)qual->cfo_tail[i];/'
mutant "the common word does not name the vendor's where no chain has a word" $R \
	's/\tif \(!left && vendor\)\n\t\tpresent \|= \(1u << RTW_RTAP_EXT\) \| \(1u << RTW_RTAP_VENDOR_NAMESPACE\);\n(\trtw_rx_rtap_put32\(buf \+ 4, present\);)/$1/'
mutant "the last chain's word does not name the vendor's" $R \
	's/\t\tif \(!left && vendor\)\n\t\t\tpresent \|= \(1u << RTW_RTAP_EXT\) \| \(1u << RTW_RTAP_VENDOR_NAMESPACE\);\n//'
mutant "the common word names the vendor's though chain words follow" $R \
	's/(\tif \(left\)\n\t\tpresent \|= \(1u << RTW_RTAP_EXT\) \| \(1u << RTW_RTAP_NAMESPACE\);\n)\tif \(!left && vendor\)\n/$1\tif (vendor)\n/'
mutant "a chain's word names the vendor's though another chain's follows" $R \
	's/(\t\t\tpresent \|= \(1u << RTW_RTAP_EXT\) \| \(1u << RTW_RTAP_NAMESPACE\);\n)\t\tif \(!left && vendor\)\n/$1\t\tif (vendor)\n/'
mutant "the word ahead of the vendor's names it as a radiotap namespace" $R \
	's/#define RTW_RTAP_VENDOR_NAMESPACE\t30/#define RTW_RTAP_VENDOR_NAMESPACE\t29/'
mutant "the vendor's presence word is not written" $R \
	's/\tif \(vendor\)\n\t\trtw_rx_rtap_put32\(buf \+ 4 \+ 4 \* words, 1u << RTW_RX_RTAP_QUAL_FIELD\);\n//'
mutant "the vendor's presence word names another field" $R \
	's/#define RTW_RX_RTAP_QUAL_FIELD\t\t0/#define RTW_RX_RTAP_QUAL_FIELD\t\t1/'
mutant "the vendor's presence word is written over the last chain's" $R \
	's/rtw_rx_rtap_put32\(buf \+ 4 \+ 4 \* words, 1u << RTW_RX_RTAP_QUAL_FIELD\);/rtw_rx_rtap_put32(buf + 4 * words, 1u << RTW_RX_RTAP_QUAL_FIELD);/'
mutant "the longest header with the values is said to be longer than it is" $R \
	's/#define RTW_RX_RTAP_QUAL_MAX_LEN\t90/#define RTW_RX_RTAP_QUAL_MAX_LEN\t92/'
mutant "the longest header with the values is said to be shorter than it is" $R \
	's/#define RTW_RX_RTAP_QUAL_MAX_LEN\t90/#define RTW_RX_RTAP_QUAL_MAX_LEN\t88/'

mv_summary
