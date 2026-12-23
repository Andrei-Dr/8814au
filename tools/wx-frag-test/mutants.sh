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
# a kill counts only with a failure line of "make check": the test's
# (main.c:55 prints "<file>:<line>: <check>", main.c:103 and :121 print
# "frag <n>: returned ..." and "frag <n>: in the advertised range ...") or one
# of its source rules (Makefile:68 and :73 print "sources: the fragment loop
# ..." and "sources: a frame's fragments ..."; Makefile:74's "sources: one
# MPDU ..." is the passing line and is left out)
MV_FAIL='^main\.c:[0-9]+: |^frag -?[0-9]+: (returned|in the advertised range)|^sources: (the fragment loop|a frame.s fragments)'
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/os_dep/linux" "$tmp/src/include" "$tmp/src/hal" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/core/*.c "$tmp/src/core/" || exit 2
	cp "$drv"/os_dep/linux/*.c "$tmp/src/os_dep/linux/" || exit 2
	cp "$drv"/include/ieee80211.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core OSDEP=../src/os_dep/linux HAL=../src/hal check \
		>"$tmp/run.log" 2>&1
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

X=core/rtw_xmit.c
L=os_dep/linux/ioctl_linux.c

mutant "coalesce: a frame over the threshold goes on to a second fragment" $X \
	's/\t\tres = _FAIL;\n\t\tgoto exit;\n(\t\}\n\n\tif \(xmitframe_addmic\()/$1/'
mutant "coalesce: the drop is left by a continue ahead of it" $X \
	's/(\t\tres = _FAIL;\n\t\tgoto exit;\n\t\}\n\n\tif \(xmitframe_addmic\()/\t\tif (frg_inx < 2)\n\t\t\tcontinue;\n$1/'
mutant "coalesce: the frame is failed and the loop goes on" $X \
	's/(\t\tres = _FAIL;\n)\t\tgoto exit;\n(\t\}\n\n\tif \(xmitframe_addmic\()/$1$2/'
mutant "a sender states two fragments" $X \
	's/\tpattrib->nr_frags = 1;\n/\tpattrib->nr_frags = 2;\n/'
mutant "set_frag: a threshold below the maximum is taken" $L \
	's/\t\tif \(wrqu->frag\.value != \(int\)MAX_FRAG_THRESHOLD\)\n\t\t\treturn -EOPNOTSUPP;\n//'
mutant "set_frag: the caller's value is what is stored" $L \
	's/\tpadapter->xmitpriv\.frag_len = MAX_FRAG_THRESHOLD;\n/\tpadapter->xmitpriv.frag_len = wrqu->frag.value;\n/'

rm -rf "$tmp"
mv_summary
