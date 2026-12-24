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
file=rtw_mac_rxcnt.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:25 prints
# "FAIL main.c:<line>: <check>"), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:17 and :19)
MV_FAIL='^FAIL main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$inc/hal_com_reg.h" "$tmp"/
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

mutant "the first reading is counted as if from zero" \
	's/\tif \(a->based\)\n\t\ta->total \+=/\ta->total +=/'
mutant "the difference is not taken modulo the width" \
	's/a->total \+= \(reg - a->last\) & mask;/a->total += reg - a->last;/'
mutant "the difference is taken at 16 bits whatever the width" \
	's/a->total \+= \(reg - a->last\) & mask;/a->total += (reg - a->last) \& 0xFFFF;/'
mutant "the last reading is not kept" \
	's/\ta->last = reg;\n//'
mutant "a total never gets its base" \
	's/\ta->based = 1;\n//'
mutant "a rebase keeps the base" \
	's/\ta->based = 0;\n//'
mutant "a rebase clears the total" \
	's/\ta->based = 0;\n/\ta->based = 0;\n\ta->total = 0;\n/'
mutant "the total is 32 bits" \
	's/\tu64\ttotal;/\tu32\ttotal;/'
mutant "a selection resets the counters" \
	's/reg &= ~\(RTW_MAC_RXCNT_SEL_FIELD \| RXERR_RPT_RST\);/reg \&= ~RTW_MAC_RXCNT_SEL_FIELD;/'
mutant "a selection keeps the old selector's bit 4" \
	's/\(_RXERR_RPT_SEL\(0xFu\) \| RTW_MAC_RXCNT_SEL_4\)/(_RXERR_RPT_SEL(0xFu))/'
mutant "a selection keeps the old selector" \
	's/\(_RXERR_RPT_SEL\(0xFu\) \| RTW_MAC_RXCNT_SEL_4\)/(RTW_MAC_RXCNT_SEL_4)/'
mutant "a selection drops the rest of the register" \
	's/\treg &= ~\([^\n]*\);\n\treturn reg \|/\treturn/'
mutant "the selector's bit 4 is not written" \
	's/ \| \(\(sel & 0x10\) \? RTW_MAC_RXCNT_SEL_4 : 0\)//'
mutant "the selector's field is 3 bits" \
	's/_RXERR_RPT_SEL\(\(u32\)\(sel & 0xF\)\)/_RXERR_RPT_SEL((u32)(sel \& 0x7))/'
mutant "the VHT OK counter is read without its fifth bit" \
	's/case RTW_MAC_RXCNT_OK_VHT:\treturn 0x10;/case RTW_MAC_RXCNT_OK_VHT:\treturn 0x0;/'
mutant "the FIFO drop is read from selector 15" \
	's/case RTW_MAC_RXCNT_FIFO_DROP:\treturn 0xA;/case RTW_MAC_RXCNT_FIFO_DROP:\treturn 0xF;/'
mutant "the CCK and OFDM OK counters are swapped" \
	's/case RTW_MAC_RXCNT_OK_CCK:\treturn 0x3;\n\tcase RTW_MAC_RXCNT_OK_OFDM:\treturn 0x0;/case RTW_MAC_RXCNT_OK_CCK:\treturn 0x0;\n\tcase RTW_MAC_RXCNT_OK_OFDM:\treturn 0x3;/'
mutant "the HT error counter is read as the HT OK one" \
	's/case RTW_MAC_RXCNT_ERR_HT:\treturn 0x7;/case RTW_MAC_RXCNT_ERR_HT:\treturn 0x6;/'
mutant "an unknown counter reads a real one" \
	's/default:\t\t\treturn 0xFF;/default:\t\t\treturn 0x0;/'
mutant "a failed transfer in the sequence is not seen" \
	's/return fails_before != fails_after \|\| cannot_io/return cannot_io/'
mutant "a device that can do no I/O is not seen" \
	's/ \|\| cannot_io \? 0 : ok;/ ? 0 : ok;/'
mutant "a failed sequence hands on its readings" \
	's/\? 0 : ok;/? ok : ok;/'
mutant "only a count that rose is a failure" \
	's/fails_before != fails_after/fails_after > fails_before/'

rm -rf "$tmp"
mv_summary
