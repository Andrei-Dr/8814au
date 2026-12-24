#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# awk against the translation: every pattern and subject of "rx-test pairs",
# judged by the awk on the path as a rule file's pattern is read (a dynamic
# regular expression, the text from input). The two must read each pair
# alike. Each pattern goes to awk alone first: an awk that refuses one gives
# an answer too (FAIL: the translation takes what this awk refuses), never a
# crash of the whole test.
#
# What the awks themselves read apart is listed below with the reason, and
# only there: a pair of a listed pattern that this awk reads otherwise is
# counted apart, by name, not as a failure. A rule file cannot hold one of
# them (see the reason).
set -u
cd "$(dirname "$0")" || exit 2
t=$(mktemp "${TMPDIR:-/tmp}/rx-pairs.XXXXXX") || exit 2
trap 'rm -f "$t" "$t.refused"' EXIT
trap 'exit 130' HUP INT TERM
./rx-test pairs >"$t" || exit 1

# pattern TAB why the awks read it apart
dep='\y	gawk reads \y as a word boundary, the one-true-awk as "y"; a check that holds \y is refused (rules.awk and the engine)'

LC_ALL=C awk -F '\001' '!seen[$1]++ { print $1 }' "$t" | while IFS= read -r p; do
	printf '%s\n' "$p" | LC_ALL=C awk '{ r = ("" ~ $0) }' >/dev/null 2>&1 || printf '%s\n' "$p"
done >"$t.refused"

RX_DEP=$dep RX_REFUSED=$t.refused LC_ALL=C awk -F '\001' '
	BEGIN {
		k = split(ENVIRON["RX_DEP"], d, "\n"); for (i = 1; i <= k; i++) { split(d[i], f, "\t"); why[f[1]] = f[2] }
		while ((getline l < ENVIRON["RX_REFUSED"]) > 0) refused[l] = 1
	}
	$1 in refused {
		bad++; n++
		if (!told[$1]++) print "FAIL rx: /" $1 "/: this awk refuses it, the translation takes it"
		next
	}
	{
		a = ($2 ~ $1) ? 1 : 0; n++
		if (a == $3) next
		if ($1 in why) { apart++; if (!told[$1]++) names = names " /" $1 "/ (" why[$1] ")"; next }
		bad++; print "FAIL rx: /" $1 "/ on \"" $2 "\": awk " a ", regcomp " $3
	}
	END {
		print "rx: " n - bad - apart " of " n " pairs read as awk reads them" \
			(apart ? "; " apart " read otherwise by this awk, listed:" names : "")
		exit bad > 0
	}' "$t"
