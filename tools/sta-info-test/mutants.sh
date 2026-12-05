#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the headers, rebuild, and require the test run to fail (a failed
# check or a sanitizer report). A mutant that survives means that rule is
# not tested; a pattern that no longer matches the source is an error too,
# so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=mutant.tmp
fail=0 total=0

mutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	for h in rtw_tx_rate_info.h rtw_txrpt_req.h rtw_chain_signal.h; do
		[ -f "$inc/$h" ] && cp "$inc/$h" "$tmp"/
	done
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if "$tmp/t" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

R=rtw_tx_rate_info.h
mutant "code past the last rate decoded" $R \
	's/if \(code > RTW_TXR_CODE_LAST\)\n\t\treturn false;\n//'
mutant "last rate refused" $R \
	's/code > RTW_TXR_CODE_LAST/code >= RTW_TXR_CODE_LAST/'
mutant "reported width ignored" $R \
	's/\tif \(rpt_bw < bw\)\n\t\tbw = rpt_bw;\n//'
mutant "reported width may widen the link" $R \
	's/if \(rpt_bw < bw\)/if (rpt_bw <= RTW_TXR_BW_160)/'
mutant "legacy rate keeps the link width" $R \
	's/\t\tout->sgi = 0;\n\t\tbw = RTW_TXR_BW_20;\n/\t\tout->sgi = 0;\n/'
mutant "legacy rate keeps short GI" $R \
	's/\t\tout->sgi = 0;\n\t\tbw = RTW_TXR_BW_20;\n/\t\tbw = RTW_TXR_BW_20;\n/'
mutant "HT rate wider than 40 MHz" $R \
	's/\t\tif \(bw > RTW_TXR_BW_40\)\n\t\t\tbw = RTW_TXR_BW_40;\n//'
mutant "HT streams not derived" $R \
	's/\t\tout->nss = out->mcs \/ 8 \+ 1;\n//'
mutant "VHT MCS not reduced per stream" $R \
	's/out->mcs = idx % 10;/out->mcs = idx;/'
mutant "VHT streams off by one" $R \
	's/out->nss = idx \/ 10 \+ 1;/out->nss = idx \/ 10;/'
mutant "80+80 link not counted as 160" $R \
	's/return bw == RTW_TXR_BW_80_80 \? RTW_TXR_BW_160 : RTW_TXR_BW_20;/return RTW_TXR_BW_20;/'
mutant "odd link width passed through" $R \
	's/\tif \(bw <= RTW_TXR_BW_160\)\n\t\treturn bw;\n\treturn bw == RTW_TXR_BW_80_80 \? RTW_TXR_BW_160 : RTW_TXR_BW_20;/\treturn bw;/'
mutant "short GI bit dropped" $R \
	's/out->sgi = !!\(rate & RTW_TXR_SGI\);/out->sgi = 0;/'
mutant "OFDM table shifted" $R \
	's/60, 90, 120, 180, 240, 360, 480, 540,/60, 90, 120, 180, 240, 360, 540, 480,/'
mutant "fixed rate not taken first" $R \
	's/\tif \(fixed\)\n\t\treturn RTW_TXR_SRC_FIXED;\n//'
mutant "initial rate taken while the firmware adapts" $R \
	's/\tif \(!fw_adapts\)\n\t\treturn macid_ok/\tif (!fw_adapts || !reported)\n\t\treturn macid_ok/'
mutant "report taken while the firmware does not adapt" $R \
	's/\tif \(!fw_adapts\)\n\t\treturn macid_ok \? RTW_TXR_SRC_INITIAL : RTW_TXR_SRC_NONE;\n//'
mutant "initial rate for a MAC ID that has none" $R \
	's/return macid_ok \? RTW_TXR_SRC_INITIAL : RTW_TXR_SRC_NONE;/return RTW_TXR_SRC_INITIAL;/'
mutant "report taken before one came" $R \
	's/return reported \? RTW_TXR_SRC_REPORT : RTW_TXR_SRC_NONE;/return RTW_TXR_SRC_REPORT;/'

echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
