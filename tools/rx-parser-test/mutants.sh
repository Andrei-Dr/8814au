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
tmp=mutant.tmp
iters=${MUTANT_ITERS:-3000}
fail=0 total=0

mutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtl8814a_rxparse.h "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if ! make -s OUT="$tmp/t" PARSER_INC="$tmp" "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if ("$tmp/t" "$iters" >"$tmp/run.log" 2>&1) 2>/dev/null; then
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
	's/if \(!agg->pass_errors \|\| pkt_len < min_len\)/if (pkt_len < min_len)/'
mutant "short error frames handed on" $P \
	's/if \(!agg->pass_errors \|\| pkt_len < min_len\)/if (!agg->pass_errors)/'
mutant "runt not dropped before the FCS strip" $P \
	's/if \(pkt_len < min_len\)\n\t\t\t\treturn RTL8814A_RX_RUNT;\n//'
mutant "FCS not stripped" $P \
	's/if \(!agg->keep_fcs\)\n\t\t\t\tpkt_len -= agg->fcs_len;\n//'
mutant "payload offset ignores the shift" $P \
	's/pkt->data = desc \+ RTL8814A_RXD_SIZE \+ drvinfo_sz \+ shift_sz;/pkt->data = desc + RTL8814A_RXD_SIZE + drvinfo_sz;/'
mutant "payload offset ignores the driver info" $P \
	's/pkt->data = desc \+ RTL8814A_RXD_SIZE \+ drvinfo_sz \+ shift_sz;/pkt->data = desc + RTL8814A_RXD_SIZE + shift_sz;/'

rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
