#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the rule one way at a time in a
# scratch copy of core/rtw_pwrctrl.c, rebuild, and require the build's
# source checks or the test run to fail. A mutant that survives means that
# property is not tested; a pattern that no longer matches the source is an
# error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
mk=${MK:-../../Makefile}
file=rtw_pwrctrl.c
tmp=mutant.tmp
fail=0 total=0

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. CORE=. MK=Makefile.module WARN=-w ps_monitor_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/ps_monitor_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" && cp Makefile main.c shim.h "$inc"/rtw_mlme.h "$inc"/autoconf.h \
		"$core/$file" "$tmp"/ && cp "$mk" "$tmp"/Makefile.module || exit 2
}

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$core/$file" "$tmp/$file"; then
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
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "an interface in monitor mode is not a monitor interface" \
	's/\tif \(MLME_IS_MONITOR\(iface\)\)\n\t\treturn _TRUE;\n//'
mutant "a monitor vif that is up is not a monitor interface" \
	's/\tif \(rtw_cfg80211_mon_vif_running\(iface\)\)\n\t\treturn _TRUE;\n//'
mutant "IPS does not ask about monitor interfaces (the vendor's)" \
	's/\t\t\t\t\|\| rtw_pwr_mon_up\(iface\)\n//'
mutant "LPS asks only about monitor mode (the vendor's)" \
	's/\t\t\|\| rtw_pwr_mon_up\(padapter\)\n/\t\t|| MLME_IS_MONITOR(padapter)\n/'
mutant "IPS asks only about the interface it was called for" \
	's/(\t\t\t\t\|\| )rtw_pwr_mon_up\(iface\)\n/$1rtw_pwr_mon_up(adapter)\n/'
mutant "IPS entered ahead of the idle check" \
	's/(\tif \(rtw_pwr_unassociated_idle\(padapter\) == _FALSE\)\n\t\tgoto exit;\n)/\tips_enter(padapter);\n$1/'

rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
