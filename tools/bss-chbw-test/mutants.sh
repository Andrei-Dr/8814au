#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: break rtw_ies_get_chbw(),
# rtw_bss_get_chbw() or rtw_check_for_vht20() one way at a time in a scratch
# copy, rebuild, and require "make check" there to fail. A mutant that
# survives means that part is not tested; a pattern that no longer matches is
# an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
host=${HOST:-../rx-parser-test}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0

run() {
	make -s -C "$tmp" INC=. CORE=. HOST=. WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/cmn_info" &&
		cp Makefile main.c base_chbw.c chbw_host.h "$inc"/basic_types.h "$inc"/rtw_ht.h "$inc"/rtw_vht.h \
			"$inc"/rtw_rf.h "$inc"/wifi.h "$inc"/ieee80211.h "$inc"/rtw_rx_ie.h "$host"/rxparse_host.h \
			"$core"/rtw_ieee80211.c "$core"/rtw_vht.c "$tmp"/ &&
		cp "$inc"/cmn_info/rtw_sta_info.h "$tmp"/cmn_info/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	fresh
	cp "$tmp/$file" "$tmp/$file.orig"
	LC_ALL=C perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$tmp/$file.orig" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if run; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

# rtw_ies_get_chbw(): 40 MHz needs a side, 80 MHz needs such a 40
mutant "40 MHz with no side is kept" rtw_ieee80211.c \
	's/\t\tif \(\*bw == CHANNEL_WIDTH_40 && \*offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE\)\n\t\t\t\*bw = CHANNEL_WIDTH_20;\n//'
mutant "every 40 MHz drops to 20, a side's too" rtw_ieee80211.c \
	's/\t\tif \(\*bw == CHANNEL_WIDTH_40 && \*offset == HAL_PRIME_CHNL_OFFSET_DONT_CARE\)\n/\t\tif (*bw == CHANNEL_WIDTH_40)\n/'
mutant "80 MHz over any HT width" rtw_ieee80211.c \
	's/if \(vht_op_ie && vht_op_ielen && \*bw == CHANNEL_WIDTH_40\) \{/if (vht_op_ie && vht_op_ielen) {/'
mutant "80 MHz over an HT 20 MHz too" rtw_ieee80211.c \
	's/if \(vht_op_ie && vht_op_ielen && \*bw == CHANNEL_WIDTH_40\) \{/if (vht_op_ie && vht_op_ielen && *bw <= CHANNEL_WIDTH_40) {/'
mutant "the VHT width is read from an empty element" rtw_ieee80211.c \
	's/if \(vht_op_ie && vht_op_ielen && \*bw == CHANNEL_WIDTH_40\) \{/if (vht_op_ie && *bw == CHANNEL_WIDTH_40) {/'

# rtw_bss_get_chbw(): elements of another channel describe no width of the BSS
mutant "the join keeps the width of elements that name another channel" rtw_ieee80211.c \
	's/\t\t\*bw = CHANNEL_WIDTH_20;\n\t\t\*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;\n\t\}\n\}\n/\t}\n}\n/'
mutant "the join keeps the side of elements that name another channel" rtw_ieee80211.c \
	's/\t\t\*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;\n\t\}\n\}\n/\t}\n}\n/'
mutant "the join takes the channel the elements name" rtw_ieee80211.c \
	's/\t\t\*ch = bss->Configuration\.DSConfig;\n\t\t\*bw = CHANNEL_WIDTH_20;/\t\t*bw = CHANNEL_WIDTH_20;/'
mutant "the join warns again on elements that name another channel" rtw_ieee80211.c \
	's/(\t\t\*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;\n)(\t\}\n\}\n)/$1\t\trtw_warn_on(1);\n$2/'

# rtw_check_for_vht20(): the AP beacon's 80 MHz over an HT 20 MHz is dropped
mutant "the AP beacon rewrite asks the parser for 80 MHz again" rtw_vht.c \
	's/\tif \(ht_bw == CHANNEL_WIDTH_20 && vht_op_ie && vht_op_ielen\n\t\t&& GET_VHT_OPERATION_ELE_CHL_WIDTH\(vht_op_ie \+ 2\) >= 1\) \{/\tu8 vht_ch, vht_bw, vht_offset;\n\n\trtw_ies_get_chbw(ies, ies_len, &vht_ch, &vht_bw, &vht_offset, 1, 1);\n\tif (ht_bw == CHANNEL_WIDTH_20 && vht_bw >= CHANNEL_WIDTH_80) {/'
mutant "the AP beacon rewrite tests no VHT width" rtw_vht.c \
	's/\n\t\t&& GET_VHT_OPERATION_ELE_CHL_WIDTH\(vht_op_ie \+ 2\) >= 1\) \{/) {/'
mutant "the AP beacon rewrite tests no HT width" rtw_vht.c \
	's/\tif \(ht_bw == CHANNEL_WIDTH_20 && vht_op_ie && vht_op_ielen\n/\tif (vht_op_ie && vht_op_ielen\n/'

echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
