#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail. A mutant that
# survives means that rule is not tested; a pattern that no longer matches
# the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_ra_rpt.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:22 prints
# "FAIL main.c:<line>: <check>"), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:16 and :18)
MV_FAIL='^FAIL main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

mutant "init leaves the PER at 0, as if a report said so" \
	's/\{ \.per = RTW_RA_NONE \}/{ .per = 0 }/'
mutant "init leaves the totals as they were" \
	's/\t\*a = \(struct rtw_ra_rpt_acc\)\{ \.per = RTW_RA_NONE \};/\ta->per = RTW_RA_NONE;/'
mutant "a fixed rate is not a reason" \
	's/\tcase 0xff:\n\t\treturn RTW_RA_RSN_FIXED;\n//'
mutant "reason 0 counts as a fixed rate" \
	's/\tcase 0xff:\n/\tcase 0:\n\tcase 0xff:\n/'
mutant "a try that succeeded counts as a try rate" \
	's/\tcase 1:\n\t\treturn RTW_RA_RSN_TRY_OK;/\tcase 1:\n\t\treturn RTW_RA_RSN_TRY;/'
mutant "a failed try and a step back are swapped" \
	's/\tcase 2:\n\t\treturn RTW_RA_RSN_TRY_FAIL;\n\tcase 3:\n\t\treturn RTW_RA_RSN_RATE_BACK;/\tcase 2:\n\t\treturn RTW_RA_RSN_RATE_BACK;\n\tcase 3:\n\t\treturn RTW_RA_RSN_TRY_FAIL;/'
mutant "the RSSI start rate is not a reason" \
	's/\tcase 4:\n\t\treturn RTW_RA_RSN_START_RSSI;\n//'
mutant "an unknown reason counts as a try rate" \
	's/\tdefault:\n\t\treturn -1;/\tdefault:\n\t\treturn RTW_RA_RSN_TRY;/'
mutant "a report is not counted" \
	's/\ta->reports\+\+;\n//'
mutant "a reason is not counted" \
	's/\tif \(r >= 0\)\n\t\ta->rsn\[r\]\+\+;\n//'
mutant "the streams are counted one off" \
	's/a->nss\[nss - 1\]\+\+;/a->nss[nss % RTW_RA_NSS_NUM]++;/'
mutant "a 4-stream rate counts as 3" \
	's/nss <= RTW_RA_NSS_NUM\)/nss <= RTW_RA_NSS_NUM + 1)/'
mutant "a report without a width counts at 20 MHz" \
	's/\tif \(bw < RTW_RA_BW_NUM\)\n\t\ta->bw\[bw\]\+\+;/\tif (bw < RTW_RA_BW_NUM)\n\t\ta->bw[bw]++;\n\telse\n\t\ta->bw[0]++;/'
mutant "a report without a PER clears it" \
	's/\tif \(per != RTW_RA_NONE\)\n\t\ta->per = per;/\ta->per = per;/'
mutant "the first PER sticks" \
	's/\tif \(per != RTW_RA_NONE\)\n/\tif (per != RTW_RA_NONE \&\& a->per == RTW_RA_NONE)\n/'
mutant "the totals are 16 bits" \
	's/\tu64 reports;/\tunsigned short reports;/'

rm -rf "$tmp"
mv_summary
