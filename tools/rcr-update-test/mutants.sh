#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the module's functions of the receive
# configuration register one way at a time in a scratch copy, rebuild, and
# require the build's cut or the test run to fail. A mutant that survives
# means that property is not tested; a pattern that no longer matches the
# source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
hal=${HAL:-../../hal}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:42,53,85
MV_FAIL='^FAIL ([a-z_0-9]+:[0-9]+: |read of |write of )'
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. HAL=. WARN=-w rcr_update_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" 2000 0 >"$1" 2>&1' "$tmp/rcr_update_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c shim.h "$inc"/hal_com_reg.h "$hal"/hal_com.c "$tmp"/ ||
		exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	case $file in hal_com.c) orig=$hal/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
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

H=hal_com.c
mutant "an add builds on a read of the register (the defect: a failed read writes the bit alone)" $H \
	's/(inline u8 rtw_hal_rcr_add\(_adapter \*adapter, u32 add\)\n\{\n.*?)\tif \(\(hal->ReceiveConfig \| add\) == hal->ReceiveConfig\)\n\t\treturn _SUCCESS;\n\n\trtw_hal_get_hwreg\(adapter, HW_VAR_RCR, \(u8 \*\)&rcr\);\n/$1\trcr = rtw_read32(adapter, REG_RCR);\n/s'
mutant "a clear builds on a read of the register" $H \
	's/(inline u8 rtw_hal_rcr_clear\(_adapter \*adapter, u32 clear\)\n\{\n.*?)\tif \(\(hal->ReceiveConfig & ~clear\) == hal->ReceiveConfig\)\n\t\treturn _SUCCESS;\n\n\trtw_hal_get_hwreg\(adapter, HW_VAR_RCR, \(u8 \*\)&rcr\);\n/$1\trcr = rtw_read32(adapter, REG_RCR);\n/s'
mutant "a read through HW_VAR_RCR stores what it read in the copy" $H \
	's/(\tif \(rcr\)\n\t\t\*rcr = v32;\n)(\treturn _SUCCESS;\n\}\n\n\/\* only check SW RCR variable)/$1\tGET_HAL_DATA(adapter)->ReceiveConfig = v32;\n$2/'
mutant "a read through HW_VAR_RCR returns the register whole" $H \
	's/v32 = GET_HAL_DATA\(adapter\)->ReceiveConfig \| \(rtw_read32\(adapter, REG_RCR\) & RCR_FW_LPS_BITS\);/v32 = rtw_read32(adapter, REG_RCR);/'
mutant "a read through HW_VAR_RCR hides the firmware's bits" $H \
	's/v32 = GET_HAL_DATA\(adapter\)->ReceiveConfig \| \(rtw_read32\(adapter, REG_RCR\) & RCR_FW_LPS_BITS\);/v32 = GET_HAL_DATA(adapter)->ReceiveConfig;/'
mutant "a write keeps the firmware's bits in the copy" $H \
	's/->ReceiveConfig = rcr & ~RCR_FW_LPS_BITS;/->ReceiveConfig = rcr;/'
mutant "a write that failed changes the copy" $H \
	's/\tif \(err == _SUCCESS\)\n(\t\tGET_HAL_DATA\(adapter\)->ReceiveConfig = rcr & ~RCR_FW_LPS_BITS;)/$1/'
mutant "an add writes without the firmware's bits" $H \
	's/(\t\treturn _SUCCESS;\n\n)\trtw_hal_get_hwreg\(adapter, HW_VAR_RCR, \(u8 \*\)&rcr\);\n\trcr \|= add;/$1\trcr = hal->ReceiveConfig | add;/'
mutant "a clear writes without the firmware's bits" $H \
	's/(\t\treturn _SUCCESS;\n\n)\trtw_hal_get_hwreg\(adapter, HW_VAR_RCR, \(u8 \*\)&rcr\);\n\trcr &= ~clear;/$1\trcr = hal->ReceiveConfig & ~clear;/'
mutant "an add that changes nothing still transfers" $H \
	's/\tif \(\(hal->ReceiveConfig \| add\) == hal->ReceiveConfig\)\n\t\treturn _SUCCESS;\n\n//'
mutant "a clear that changes nothing still transfers" $H \
	's/\tif \(\(hal->ReceiveConfig & ~clear\) == hal->ReceiveConfig\)\n\t\treturn _SUCCESS;\n\n//'
mutant "an add of a set bit and an unset one is taken as no change" $H \
	's/if \(\(hal->ReceiveConfig \| add\) == hal->ReceiveConfig\)/if (hal->ReceiveConfig \& add)/'
mutant "a clear of an unset bit and a set one is taken as no change" $H \
	's/if \(\(hal->ReceiveConfig & ~clear\) == hal->ReceiveConfig\)/if (!(hal->ReceiveConfig \& clear) || (hal->ReceiveConfig \& clear) != clear)/'
mutant "a clear keeps the bits" $H \
	's/\trcr &= ~clear;\n\treturn rtw_hal_set_hwreg/\trcr \&= clear;\n\treturn rtw_hal_set_hwreg/'
mutant "the firmware's bits leave one out" hal_com_reg.h \
	's/#define RCR_FW_LPS_BITS\t\t\t\(RCR_UC_MD_EN \| RCR_BC_MD_EN \| RCR_TIM_PARSER_EN\)/#define RCR_FW_LPS_BITS\t\t\t(RCR_UC_MD_EN | RCR_BC_MD_EN)/'

rm -rf "$tmp"
mv_summary
