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
tmp=mutant.tmp
fail=0 total=0
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in mutant.tmp) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_mlme.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/rtw_mlme.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core check >"$tmp/run.log" 2>&1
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

C=core/rtw_mlme.c
H=include/rtw_mlme.h
LOCK='\t_enter_critical_bh\(&mlme->probe_req_ie_lock, &irqL\);\n'
UNLOCK='\t_exit_critical_bh\(&mlme->probe_req_ie_lock, &irqL\);\n'

mutant "set: the swap is not locked" $C \
	"s/${LOCK}(\told = \*slot;)/\$1/; s/${UNLOCK}(\n\tif \(old\)\n)/\$1/"
mutant "copy: the IEs are read unlocked" $C \
	"s/${LOCK}(\tfor \(bit)/\$1/; s/(unlock:\n)${UNLOCK}/\$1/"
mutant "set: the old IE is freed under the lock" $C \
	's/(\t_exit_critical_bh\(&mlme->probe_req_ie_lock, &irqL\);\n)\n(\tif \(old\)\n\t\trtw_mfree\(old, old_len\);\n)/$2$1/'
mutant "set: the copy is allocated under the lock" $C \
	"s/${LOCK}(\told = \*slot;)/\$1/; s/(\tif \(ie && ie_len\) \{\n\t\tcopy = rtw_malloc)/\t_enter_critical_bh(&mlme->probe_req_ie_lock, &irqL);\n\$1/"
mutant "set: the old IE is not freed" $C \
	's/\t\trtw_mfree\(old, old_len\);\n\treturn ret;/\t\t;\n\treturn ret;/'
mutant "set: an allocation failure keeps the old IE" $C \
	's/\t\*slot = copy;\n\t\*slot_len = copy \? ie_len : 0;\n/\tif (copy) {\n\t\t*slot = copy;\n\t\t*slot_len = ie_len;\n\t} else {\n\t\told = NULL;\n\t}\n/'
mutant "set: the length kept is the old IE's" $C \
	's/\t\*slot_len = copy \? ie_len : 0;/\t*slot_len = old_len;/'
mutant "copy: an IE not set does not stop the copy" $C \
	's/\t\t\tlen = 0;\n\t\t\tgoto unlock;/\t\t\tcontinue;/'
mutant "copy: a name outside the IEs is taken" $C \
	's/if \(!which \|\| \(which & ~RTW_PROBE_REQ_IE_ALL\)\)/if (!which)/'
mutant "copy: a count copies" $C \
	's/\tif \(dst\) \{\n\t\tu32 off = 0;/\tif (1) {\n\t\tu32 off = 0;/'
mutant "slot: the P2P IE is the WPS IE" $C \
	's/\*len = &mlme->p2p_probe_req_ie_len;\n\t\treturn &mlme->p2p_probe_req_ie;/*len = &mlme->wps_probe_req_ie_len;\n\t\treturn &mlme->wps_probe_req_ie;/'
mutant "enum: the WFD IE is not among all" $H \
	's/RTW_PROBE_REQ_IE_ALL = BIT\(0\) \| BIT\(1\) \| BIT\(2\),/RTW_PROBE_REQ_IE_ALL = BIT(0) | BIT(1),/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
