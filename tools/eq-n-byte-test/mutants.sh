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
# a kill counts only with a failure line: the test's (main.c:111 to :462 print
# "FAIL <function>(...): ..."), the extract's bound check (Makefile:88), or a
# sanitizer report, which names the fault (the test is built with -fsanitize,
# Makefile:29 and :31); run.log is the test program's output alone, where the
# helper also takes the reports this shape does not name (the C library's
# fortify check)
MV_FAIL='^FAIL |^swg_extract\.h: a store in [^ ]+ that does not take its bound from its table'
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/hal" "$tmp/src/core/efuse" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/hal/hal_com.c "$drv"/hal/hal_com_phycfg.c "$tmp/src/hal/" || exit 2
	cp "$drv"/core/efuse/rtw_efuse.c "$tmp/src/core/efuse/" || exit 2
}
# the build and the test's own run each have their log ("make check" is the
# two in one)
passes() {
	: >"$tmp/run.log"
	make -s -C "$tmp/t" HAL=../src/hal CORE=../src/core eq_n_byte_test >"$tmp/build.log" 2>&1 &&
		(cd "$tmp/t" && ./eq_n_byte_test) >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/build.log and $tmp/run.log)"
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
	mv_judge "$name" "$?" "$tmp/build.log" --run "$tmp/run.log"
}

H=hal/hal_com.c
P=hal/hal_com_phycfg.c

mutant "eqNByte: the loop compares one byte more" $H \
	's/(eqNByte\(\n.*?for \(i = 0; i < num)(; i\+\+\))/$1 + 1$2/s'
mutant "eqNByte: a count of zero is equal" $H \
	's/(eqNByte\(\n.*?)\tif \(num == 0\)\n\t\treturn _FALSE;\n/$1/s'
mutant "ParseQualifiedString: a field of the size of its buffer fits" $H \
	's/\tif \(n >= OutSize\)\n/\tif (n > OutSize)\n/'
mutant "ParseQualifiedString: the end of the line does not end the search" $H \
	's/\t\tif \(In\[\*Start\] == .\\0.\)\n\t\t\treturn _FALSE;\n//'
mutant "phy_StoreSwingTable: one value more than the table is stored" $P \
	's/(phy_StoreSwingTable\(\n.*?)n < size;/$1n <= size;/s'
mutant "phy_StoreSwingTable: a store takes its bound from another size" $P \
	's/(define STORE_SWING_TABLE\(_array\).*?ARRAY_SIZE\(_array\))/$1 + 1/s'
mutant "phy_ParseTxPwrTrackLine: the data is cut into the group's buffer size" $P \
	's/(&i, data, )data_sz/$1(data_sz ? chnl_sz : 0)/'
mutant "phy_ParseTxPwrTrackLine: a line one byte short is parsed" $P \
	's/strlen\(szLine\) < 10/strlen(szLine) < 9/'

mv_summary
