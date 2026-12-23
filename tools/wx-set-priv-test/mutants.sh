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
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line: the test's (main.c:173 prints
# "<file>:<line>: <check>") or a sanitizer report: the test is built with
# -fsanitize (Makefile:19), and the mutants take out the byte for the NUL, the
# NUL itself, the length of a free and the bound of a copy, which only the
# address sanitizer sees
MV_FAIL='^main\.c:[0-9]+: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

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
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# one "make check" builds and runs: a compile error has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

L=os_dep/linux/ioctl_linux.c

mutant "set_priv: the block has no byte for the NUL" $L \
	's/\text = rtw_vmalloc\(len \+ 1\);/\text = rtw_vmalloc(len);/'
mutant "set_priv: the request is not ended" $L \
	's/\n\text\[len\] = \x27\\0\x27;\n/\n/'
mutant "set_priv: the block is freed with the request's length" $L \
	's/\trtw_vmfree\(ext, len \+ 1\);\n\t#ifdef CONFIG_DEBUG_RTW_WX_SET_PRIV/\trtw_vmfree(ext, len);\n\t#ifdef CONFIG_DEBUG_RTW_WX_SET_PRIV/'
mutant "set_priv: a reply copied back past the caller's length" $L \
	's/min_t\(size_t, len, strlen\(reply\) \+ 1\)/strlen(reply) + 1/'
mutant "set_priv: the RSSI reply prints the SSID up to a NUL" $L \
	's/"%\.\*s rssi %d",\n\s+\(int\)rtw_min\(pcur_network->network\.Ssid\.SsidLength,\n\s+sizeof\(pcur_network->network\.Ssid\.Ssid\)\),\n\s+/"%s rssi %d", /'

rm -rf "$tmp"
mv_summary
