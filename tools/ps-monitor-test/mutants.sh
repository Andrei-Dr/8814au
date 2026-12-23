#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the rule one way at a time in a
# scratch copy of core/rtw_pwrctrl.c or os_dep/linux/ioctl_cfg80211.c,
# rebuild, and require the build's source checks or the test run to fail. A
# mutant that survives means that property is not tested; a pattern that no
# longer matches the source is an error too, so this list cannot silently
# rot.
#
# Each entry: name | source file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep/linux}
mk=${MK:-../../Makefile}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:35 ("FAIL
# <text>"); Makefile:66 build-time rule (build.log)
MV_FAIL='^FAIL |^rtw_pwrctrl\.c: IPS is entered other than '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. CORE=. OSDEP=. MK=Makefile.module WARN=-w ps_monitor_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/ps_monitor_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" && cp Makefile main.c shim.h "$inc"/rtw_mlme.h "$inc"/autoconf.h \
		"$core"/rtw_pwrctrl.c "$osdep"/ioctl_cfg80211.c "$tmp"/ && cp "$mk" "$tmp"/Makefile.module || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	case $file in
	rtw_pwrctrl.c) src=$core ;;
	*) src=$osdep ;;
	esac
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$src/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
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

mutant "an interface in monitor mode is not a monitor interface" rtw_pwrctrl.c \
	's/\tif \(MLME_IS_MONITOR\(iface\)\)\n\t\treturn _TRUE;\n//'
mutant "a monitor vif that is up is not a monitor interface" rtw_pwrctrl.c \
	's/\tif \(rtw_cfg80211_mon_vif_running\(iface\)\)\n\t\treturn _TRUE;\n//'
mutant "IPS does not ask about monitor interfaces (the vendor's)" rtw_pwrctrl.c \
	's/\t\t\t\t\|\| rtw_pwr_mon_up\(iface\)\n//'
mutant "LPS asks only about monitor mode (the vendor's)" rtw_pwrctrl.c \
	's/\t\t\|\| rtw_pwr_mon_up\(padapter\)\n/\t\t|| MLME_IS_MONITOR(padapter)\n/'
mutant "IPS asks only about the interface it was called for" rtw_pwrctrl.c \
	's/(\t\t\t\t\|\| )rtw_pwr_mon_up\(iface\)\n/$1rtw_pwr_mon_up(adapter)\n/'
mutant "IPS entered ahead of the idle check" rtw_pwrctrl.c \
	's/(\tif \(rtw_pwr_unassociated_idle\(padapter\) == _FALSE\)\n\t\tgoto exit;\n)/\tips_enter(padapter);\n$1/'
mutant "the monitor vif's open leaves power saving as it finds it (the parent's)" ioctl_cfg80211.c \
	's/\tif \(padapter->netif_up\)\n\t\trtw_pwr_wakeup\(padapter\);\n//'
mutant "the monitor vif's open leaves power saving after its command" ioctl_cfg80211.c \
	's/(\tif \(padapter->netif_up\)\n\t\trtw_pwr_wakeup\(padapter\);\n)(.*?)(\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n)/$2$3$1/s'
mutant "a monitor vif of an interface that is down powers the radio up" ioctl_cfg80211.c \
	's/\tif \(padapter->netif_up\)\n\t\t(rtw_pwr_wakeup\(padapter\);\n)/\t$1/'

rm -rf "$tmp"
mv_summary
