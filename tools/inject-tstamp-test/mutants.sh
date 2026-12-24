#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of include/rtw_inject_tstamp.h and require the test run to fail. A mutant
# that survives means that rule is not tested; one that only fails to build
# proves nothing and counts as not killed; a pattern that no longer matches
# is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
root=${ROOT:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
iters=${MUTANT_ITERS:-2000}
# a kill counts only with a failure line: the test's (shim.h's CHECK prints
# "main.c:<line>: <check>") or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile's SAN)
MV_FAIL='^main\.c:[0-9]+: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

F=include/rtw_inject_tstamp.h

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/include" || exit 2
	cp "$root/$F" "$tmp/$F" || exit 2
}

mk() {
	make -s INC="$tmp/include" OUT="$tmp/t" "$@"
}

mutant() {
	name=$1 subst=$2
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$F"
	if cmp -s "$root/$F" "$tmp/$F"; then
		mv_abort "$name" "STALE: the pattern does not match $F"
		return
	fi
	if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the baseline first: a scratch copy that fails without a mutation would "kill" every mutant
scratch
if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" "$iters" >"$tmp/run.log" 2>&1; then
	echo "BASELINE the scratch copy fails without a mutation (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a frame of no socket held" \
	's/return skb->sk && \(skb_shinfo/return (skb_shinfo/'
mutant "a frame that asked for no stamp held" \
	's/\(skb_shinfo\(skb\)->tx_flags & SKBTX_SW_TSTAMP\)/1/'
mutant "a frame that asked for a hardware stamp held" \
	's/tx_flags & SKBTX_SW_TSTAMP\)/tx_flags \& (SKBTX_SW_TSTAMP | SKBTX_HW_TSTAMP))/'
mutant "frames held in the reverse order" \
	's/\twhile \(\*end\)\n\t\tend = &\(\*end\)->next;\n\tskb->next = NULL;\n\t\*end = skb_get\(skb\);/\tskb->next = *head;\n\t*head = skb_get(skb);/'
mutant "a frame held without a reference of its own" \
	's/\*end = skb_get\(skb\);/*end = skb;/'
mutant "a held frame keeps the list pointer it came with" \
	's/\tskb->next = NULL;\n\t\*end/\t*end/'
mutant "the list left on the buffer it was taken from" \
	's/\t\*head = NULL;\n\treturn list;/\treturn list;/'
mutant "a submitted frame not stamped" \
	's/\t\tskb_tstamp_tx\(list, NULL\);\n//'
mutant "a submitted frame not let go of" \
	's/(\t\tskb_tstamp_tx\(list, NULL\);\n)\t\tdev_kfree_skb_any\(list\);\n/$1/'
mutant "a submitted frame let go of before it is stamped" \
	's/(\t\tskb_tstamp_tx\(list, NULL\);\n)(\t\tdev_kfree_skb_any\(list\);\n)/$2$1/'
mutant "a submitted frame let go of on the list" \
	's/\t\tlist->next = NULL;\n\t\tskb_tstamp_tx/\t\tskb_tstamp_tx/'
mutant "only the first submitted frame stamped" \
	's/for \(; list; list = next\) \{\n(\t\tnext = list->next;\n\t\tlist->next = NULL;\n\t\tskb_tstamp_tx)/for (; list; list = NULL) {\n$1/'
mutant "a dropped frame stamped" \
	's/(\t\tlist->next = NULL;\n)(\t\tdev_kfree_skb_any\(list\);\n\t\}\n\}\n\n#endif)/$1\t\tskb_tstamp_tx(list, NULL);\n$2/'
mutant "a dropped frame not let go of" \
	's/(\t\tlist->next = NULL;\n)\t\tdev_kfree_skb_any\(list\);\n(\t\}\n\}\n\n#endif)/$1$2/'
mutant "only the first dropped frame let go of" \
	's/for \(; list; list = next\) \{\n(\t\tnext = list->next;\n\t\tlist->next = NULL;\n\t\tdev_kfree_skb_any)/for (; list; list = NULL) {\n$1/'

mv_summary
