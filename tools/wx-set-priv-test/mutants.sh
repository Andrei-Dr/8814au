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
fail=0 total=0
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/os_dep/linux" "$tmp/src/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/os_dep/linux/ioctl_linux.c "$drv"/os_dep/linux/rtw_android.c "$tmp/src/os_dep/linux/" || exit 2
	cp "$drv"/include/rtw_android.h "$drv"/include/osdep_service.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include OSDEP=../src/os_dep/linux check >"$tmp/run.log" 2>&1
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
	total=$((total + 1))
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if passes; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

L=os_dep/linux/ioctl_linux.c

mutant "set_priv: the block has no byte for the NUL" $L \
	's/\text = rtw_vmalloc\(len \+ 1\);/\text = rtw_vmalloc(len);/'
mutant "set_priv: the request is not ended" $L \
	's/\n\text\[len\] = \x27\\0\x27;\n/\n/'
mutant "set_priv: the block is freed with the request's length" $L \
	's/\trtw_vmfree\(ext, len \+ 1\);\n\t#ifdef CONFIG_DEBUG_RTW_WX_SET_PRIV/\trtw_vmfree(ext, len);\n\t#ifdef CONFIG_DEBUG_RTW_WX_SET_PRIV/'
mutant "set_priv: the RSSI reply is not bounded" $L \
	's/snprintf\(ext, len \+ 1, "%\.\*s rssi %d",/snprintf(ext, 4096, "%.*s rssi %d",/'
mutant "set_priv: the RSSI reply prints the SSID up to a NUL" $L \
	's/"%\.\*s rssi %d",\n\s+\(int\)rtw_min\(pcur_network->network\.Ssid\.SsidLength,\n\s+sizeof\(pcur_network->network\.Ssid\.Ssid\)\),\n\s+/"%s rssi %d", /'
mutant "set_priv: the MACADDR reply is not bounded" $L \
	's/snprintf\(ext, len \+ 1, "MACADDR = "/snprintf(ext, 64, "MACADDR = "/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
