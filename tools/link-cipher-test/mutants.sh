#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of the driver's source, and require "make check" on that copy to fail.
# A mutant that survives means the rule is not held by anything; a pattern
# that no longer matches the source is an error too.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:49
# ("main.c:<line>: <cond>")
MV_FAIL='^main\.c:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/include/rtw_security.h "$drv"/include/rtw_mlme.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

S=include/rtw_security.h

mutant "the authentication algorithm is the interface's for a bound link" $S \
	's/\(\(\(psta\) && \(psta\)->sec_bound\) \? \(u32\)\(psta\)->sec_auth_algo : \(psecuritypriv\)->dot11AuthAlgrthm\)/((psecuritypriv)->dot11AuthAlgrthm)/'
mutant "an open or WEP link's cipher is the interface's privacy" $S \
	's/(\t\tcase dot11AuthAlgrthm_WAPI:\\\n)\t\t\tif \(\(psta\) && \(psta\)->sec_bound\)\\\n\t\t\t\tencry_algo = \(u8\)\(psta\)->dot118021XPrivacy;\\\n\t\t\telse\\\n/$1/'
mutant "an 802.1X link's group cipher is the interface's" $S \
	's/\t\t\telse if \(\(psta\) && \(psta\)->sec_bound\)\\\n\t\t\t\tencry_algo = \(psta\)->sec_grp_privacy;\\\n//'
mutant "a WAPI link has no cipher" $S \
	's/\t\tcase dot11AuthAlgrthm_WAPI:\\\n//'

rm -rf "$tmp"
mv_summary
