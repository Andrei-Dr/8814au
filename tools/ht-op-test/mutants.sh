#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: take one rule at a time out of a scratch copy
# of core/rtw_wlan_util.c, and require "make check" on that copy to fail. A
# mutant that survives means nothing holds the rule; a pattern that no longer
# matches HT_info_handler() is an error too, so this list cannot silently rot.
#
# A mutant is killed only by a case of the test that failed: the line that
# names the case is printed with it. A run that fails any other way (a copy
# that does not compile, say) is ABORTED, which is an error, not a kill.
#
# Each entry: name | perl substitution applied to the handler's text only.
set -u
cd "$(dirname "$0")" || exit 2
drv=$(cd "${DRV:-../..}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the log the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
# a kill counts only with the test's failure line (main.c:60 prints
# "FAIL <function>:<line>: ") or the line that names the failed case
# (main.c:198 prints "FAILED case: <name>"); the count line is not one
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: |^FAILED case: '
. ../lib/mutant-verdict.sh
mv_init
F=core/rtw_wlan_util.c

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv/$F" "$tmp/src/core/" || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s -C "$tmp/t" CORE=../src/core INC="$drv/include" WARN=-w check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it: a copy that
# fails by itself would count every mutant as killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 subst=$2
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	SUB="$subst" perl -0pi -e 'my $sub = $ENV{SUB};
		s/^(void HT_info_handler\(.*?^\}\n)/my $f = $1; eval "\$f =~ $sub; 1" or die $@; $f/mse' "$tmp/src/$F" || exit 2
	if cmp -s "$drv/$F" "$tmp/src/$F"; then
		mv_abort "$name" "STALE: the pattern does not match HT_info_handler() in $F"
		return
	fi
	# one make builds and runs: a build that fails has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

mutant "a short element leaves the rest of the one stored before" \
	's/\t_rtw_memset\(&pmlmeinfo->HT_info, 0, sizeof\(pmlmeinfo->HT_info\)\);\n//'
mutant "only as much as the element has is cleared" \
	's/_rtw_memset\(&pmlmeinfo->HT_info, 0, sizeof\(pmlmeinfo->HT_info\)\);/_rtw_memset(&pmlmeinfo->HT_info, 0, pIE->Length);/'
mutant "the copy is cleared after the element is stored" \
	's/(\t_rtw_memset\(&pmlmeinfo->HT_info, 0, sizeof\(pmlmeinfo->HT_info\)\);\n)(\t_rtw_memcpy\(&\(pmlmeinfo->HT_info\), pIE->data, pIE->Length\);\n)/$2$1/'
mutant "an element that does not fit is stored" \
	's/\tif \(pIE->Length > sizeof\(struct HT_info_element\)\)\n\t\treturn;\n//'
mutant "an element that does not fit clears the stored one" \
	's/(\tif \(pIE->Length > sizeof\(struct HT_info_element\)\)\n)/\t_rtw_memset(&pmlmeinfo->HT_info, 0, sizeof(pmlmeinfo->HT_info));\n$1/'
mutant "an element that does not fit is marked as stored" \
	's/(\tif \(pIE->Length > sizeof\(struct HT_info_element\)\)\n)/\tpmlmeinfo->HT_info_enable = 1;\n$1/'
mutant "an element as long as the copy is refused" \
	's/if \(pIE->Length > sizeof\(struct HT_info_element\)\)/if (pIE->Length >= sizeof(struct HT_info_element))/'
mutant "an element is stored on an interface that does not use HT" \
	's/\tif \(phtpriv->ht_option == _FALSE\)\n\t\treturn;\n//'

rm -rf "$tmp"
mv_summary
