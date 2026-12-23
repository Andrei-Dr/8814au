#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rules of rtw_mon_flags.h one way at
# a time in a scratch copy, rebuild, and require the test run to fail. A
# mutant that survives means that rule is not tested; a pattern that no
# longer matches the header is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:37
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. WARN=-w mon_fcsfail_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/mon_fcsfail_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c "$inc"/rtw_mon_flags.h "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/rtw_mon_flags.h"
	if cmp -s "$inc/rtw_mon_flags.h" "$tmp/rtw_mon_flags.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_mon_flags.h"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a station's receive filter takes FCS-error frames when the vif carries the flag" \
	's/return monitor && \(fcsfail & up\) != 0;/return (fcsfail \& up) != 0;/'
mutant "monitor mode asks the MAC for FCS-error frames unasked" \
	's/return monitor && \(fcsfail & up\) != 0;/return monitor;/'
mutant "the MAC is never asked for FCS-error frames" \
	's/return monitor && \(fcsfail & up\) != 0;/return false;/'
mutant "only the interface's flag asks the MAC, not the vif's" \
	's/return monitor && \(fcsfail & up\) != 0;/return monitor \&\& (fcsfail \& up \& RTW_MON_FCSFAIL_IF) != 0;/'
mutant "only the vif's flag asks the MAC, not the interface's" \
	's/return monitor && \(fcsfail & up\) != 0;/return monitor \&\& (fcsfail \& up \& RTW_MON_FCSFAIL_VIF) != 0;/'
mutant "an interface that is down still asks the MAC for FCS-error frames" \
	's/return monitor && \(fcsfail & up\) != 0;/return monitor \&\& fcsfail != 0;/'
mutant "the request of an interface that is down counts while the other one is up" \
	's/return monitor && \(fcsfail & up\) != 0;/return monitor \&\& fcsfail != 0 \&\& up != 0;/'
mutant "an interface that is up asks the MAC without having asked" \
	's/return monitor && \(fcsfail & up\) != 0;/return monitor \&\& up != 0;/'
mutant "a good frame needs the flag" \
	's/return !bad_fcs \|\| \(fcsfail & who\) != 0;/return (fcsfail \& who) != 0;/'
mutant "either flag serves both interfaces" \
	's/return !bad_fcs \|\| \(fcsfail & who\) != 0;/return !bad_fcs || fcsfail != 0;/'
mutant "every monitor interface gets FCS-error frames" \
	's/return !bad_fcs \|\| \(fcsfail & who\) != 0;/return true;/'
mutant "no interface gets FCS-error frames" \
	's/return !bad_fcs \|\| \(fcsfail & who\) != 0;/return !bad_fcs;/'
mutant "ethtool -S reports an interface as asking when the other one asked" \
	's/return rtw_mon_fcs_wanted\(fcsfail, who, true\);/return fcsfail != 0;/'
mutant "ethtool -S reports every interface as asking" \
	's/return rtw_mon_fcs_wanted\(fcsfail, who, true\);/return rtw_mon_fcs_wanted(fcsfail, who, false);/'
mutant "ethtool -S reports no interface as asking" \
	's/return rtw_mon_fcs_wanted\(fcsfail, who, true\);/return false;/'
mutant "ethtool -S reports the interface by the vif's flag and the vif by the interface's" \
	's/return rtw_mon_fcs_wanted\(fcsfail, who, true\);/return rtw_mon_fcs_wanted(fcsfail, who ^ (RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF), true);/'
mutant "the two flags are one bit" \
	's/RTW_MON_FCSFAIL_VIF\t0x2/RTW_MON_FCSFAIL_VIF\t0x1/'
mutant "the flag survives the interface leaving monitor mode" \
	's/\tif \(!monitor\)\n\t\treturn false;\n//'
mutant "given flags do not replace the old ones" \
	's/\tif \(given\)\n\t\treturn fcsfail;\n/\tif (given)\n\t\treturn fcsfail || cur;\n/'
mutant "given flags are ignored" \
	's/\tif \(given\)\n\t\treturn fcsfail;\n//'
mutant "any given flags set fcsfail" \
	's/\tif \(given\)\n\t\treturn fcsfail;\n/\tif (given)\n\t\treturn true;\n/'
mutant "a request without flags clears the flag of a monitor interface" \
	's/return was_monitor && cur;/return false;/'
mutant "an interface that becomes a monitor interface inherits a stale flag" \
	's/return was_monitor && cur;/return cur;/'
mutant "a monitor interface gets the flag without asking" \
	's/return was_monitor && cur;/return was_monitor;/'

rm -rf "$tmp"
mv_summary
