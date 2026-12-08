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
fail=0 total=0

scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtw_pmf.h "$core"/rtw_recv.c "$core"/rtw_mlme_ext.c "$tmp"/ || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s OUT="$tmp/t" INC="$tmp" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || return 2
	make -s CORE="$tmp" wiring >"$tmp/run.log" 2>&1 || return 1
	"$tmp/t" >>"$tmp/run.log" 2>&1 || return 1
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

H=rtw_pmf.h
R=rtw_recv.c
mutant "gate: only from the BIP key on" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return bip_key;/'
mutant "gate: every frame of a protecting peer, keyed or not" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return bip_key || mfp_peer;/'
mutant "gate: every peer with a pairwise key, protecting or not" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return bip_key || peer_keyed;/'
mutant "gate: not from the BIP key" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return mfp_peer \&\& peer_keyed;/'
mutant "gate: always" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return 1;/'
mutant "BIP: verified without a key" $H \
	's/return bip_key != 0;/return 1;/'
mutant "BIP: never verified" $H \
	's/return bip_key != 0;/return 0;/'
mutant "site: the gate asks for the BIP key alone" $R \
	's/\tif \(!rtw_pmf_rx_checked\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE,\n[^\n]*\n[^\n]*\n/\tif (SEC_IS_BIP_KEY_INSTALLED(sec) == _FALSE)\n/'
mutant "site: the gate does not look at the peer's pairwise key" $R \
	's/\t\t\tpsta && psta->bpairwise_key_installed == _TRUE\)\)\n\t\treturn _SUCCESS;/\t\t\t1))\n\t\treturn _SUCCESS;/'
mutant "site: a group-addressed robust frame verified with the empty key slot" $R \
	's/\t\t\tif \(!rtw_pmf_bip_verifiable\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE\)\)\n\t\t\t\tgoto fail;\n//'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
