#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: break the join's rule
# rtw_bcn_interval_joinable(), rtw_modular64() or rtw_division64() one way
# at a time in a scratch copy, rebuild, and require "make check" there to
# fail. A mutant that survives means that part is not tested; a pattern
# that no longer matches is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:16 prints
# "FAIL <file>:<line>: <what>"); the cut's "N of the 5 functions found"
# (Makefile:51) and a compiler error are a build that failed. The test is
# built with -fsanitize (Makefile:25), but a divide by zero is counted by the
# shim (bcn_host.h:33 and :46), not done, so a sanitizer report is no kill
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. CORE=. OSDEP=. WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile main.c bcn_host.h "$inc"/rtw_mlme_ext.h "$core"/rtw_wlan_util.c "$core"/rtw_mlme.c \
			"$osdep"/osdep_service.c "$tmp"/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	cp "$tmp/$file" "$tmp/$file.orig"
	LC_ALL=C perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$tmp/$file.orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# one make builds and runs: a build that fails has no failure line
	run
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

# the join's rule
mutant "an interval of 0 joins" rtw_mlme_ext.h \
	's/return bcn_interval != 0;/return true;/'
mutant "an interval of 1 is refused too" rtw_mlme_ext.h \
	's/return bcn_interval != 0;/return bcn_interval > 1;/'
mutant "the rule is gone from the header" rtw_mlme_ext.h \
	's/static inline bool rtw_bcn_interval_joinable\(u16 bcn_interval\)\n\{\n\treturn bcn_interval != 0;\n\}\n//'

# rtw_modular64()
mutant "the remainder divides by a divisor of 0" osdep_service.c \
	's/(u64 rtw_modular64\(u64 x, u64 y\)\n\{\n)\tif \(y == 0\)\n\t\treturn 0;\n/$1/'
mutant "the remainder takes a wide divisor's low word" osdep_service.c \
	's/\tif \(y > 0xFFFFFFFFULL\)\n\t\treturn x - div64_u64\(x, y\) \* y;\n//'
mutant "the remainder of a wide divisor is the quotient's complement" osdep_service.c \
	's/return x - div64_u64\(x, y\) \* y;/return x - div64_u64(x, y);/'

# rtw_division64()
mutant "the quotient divides by a divisor of 0" osdep_service.c \
	's/(u64 rtw_division64\(u64 x, u64 y\)\n\{\n)\tif \(y == 0\)\n\t\treturn 0;\n/$1/'
mutant "the quotient takes a wide divisor's low word" osdep_service.c \
	's/\tif \(y > 0xFFFFFFFFULL\)\n\t\treturn div64_u64\(x, y\);\n//'

mv_summary
