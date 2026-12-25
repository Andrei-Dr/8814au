#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the rule engine's own checks can fail: every record of
# engine.mutants breaks ../source-rules-test/rules.c or rx.c in one place, in
# a scratch copy of that tool; the engine and rx-test are built from the
# copy and the engine's checks run on it, cheapest first:
#   rx-cases       rx-test cases: what the translation refuses, the literal runs
#   rx-pairs       rx-pairs.sh: every pattern and subject of rx-test.c as awk
#                  reads it
#   rules          the engine over the tree's *.rules
#   selftest       selftest.sh: the tool's own tests (rules.awk and the engine
#                  on its fixtures, mutants.sh on a tree of its own)
#   mutant-diff    mutant-diff.sh: the engine's mutant passes against plain
#                  passes on the same edits (MDIFF_N of each kind, seed 1)
#   engine-diff    engine-diff.sh: the engine against rules.awk on DIFF_N
#                  edits (seed 1)
# The first check that fails kills the mutant, with a FAIL line of its own
# (or a sanitizer's report in its output); the "checks:" line at the top of
# the mutant's log names it. MUTANT_ALL=1 runs every check on every mutant
# and names all that fail: which checks kill which mutants, and the ones
# that only one check kills. A record that changes nothing, or a mutant that
# does not build, is ABORTED. The unmutated copy must pass every check first.
#
# Two builds, both at -O0 and without -Werror (a mutant that only warns still
# runs): a plain one first, and for a mutant that passes every check on it the
# sanitizer build of the tool's Makefile (AddressSanitizer and
# UndefinedBehaviorSanitizer), whose run is its verdict; so a mutant the
# sanitizers alone catch is killed, and the rest pay for one plain build and
# run only. The sanitizer build has LeakSanitizer when the compiler has it
# (macOS's own clang does not; a clang of LLVM does: CC=<that clang>); without
# it a mutant that only leaks survives. MUTANT_ALL runs the sanitizer build
# alone. The unchanged copy passes both, beside the mutants.
#
# MUTANT_ONLY=<text>: only the mutants whose name holds it.
# MUTANT_JOBS=<n>: n mutants at once (default 1).
# DIFF_N=<n>, MDIFF_N=<n>: the edits of engine-diff (default 8) and the
#   mutants of each kind of mutant-diff (default 3, as make check), for each
#   mutant.
set -u
cd "$(dirname "$0")" || exit 2
only=${MUTANT_ONLY:-}
jobs=${MUTANT_JOBS:-1}
dn=${DIFF_N:-8}
mdn=${MDIFF_N:-3}
all=${MUTANT_ALL:-}
keep=${MUTANT_KEEP:-}
# the knobs of this run are not the checks': the tool's own runner, which
# the selftest runs, reads MUTANT_KEEP and MUTANT_ONLY too
unset MUTANT_KEEP MUTANT_ONLY MUTANT_ALL
for v in "$jobs" "$dn" "$mdn"; do
	case $v in
	'' | 0* | *[!0-9]*)
		echo "MUTANT_JOBS, DIFF_N and MDIFF_N are positive numbers: $jobs, $dn, $mdn"
		exit 2
		;;
	esac
done
root=$(cd ../.. && pwd) || exit 2
cc=${CC:-cc}
plain="-std=c11 -D_POSIX_C_SOURCE=200809L -O0 -g -Wall -Wextra -Wshadow"
cflags="-std=c11 -D_POSIX_C_SOURCE=200809L -O0 -g -fno-omit-frame-pointer -Wall -Wextra -Wshadow -fsanitize=address,undefined -fno-sanitize-recover=all"
work=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with every mutant's copy
trap '[ -n "$keep" ] || rm -rf "$work"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line of a check: rx-test and rx-pairs.sh
# ("FAIL rx: "), a rule of the tree ("FAIL <rules file>:<line>: "),
# selftest.sh ("FAIL selftest: "), mutant-diff.sh ("FAIL mutant-diff: ") or
# engine-diff.sh ("FAIL engine-diff: "); or the engine's refusal of a
# pattern of the tree's rules, which ends its pass with exit 2 ("rules: <why>
# in /<pattern>/", "rules: /<pattern>/ (as /<regex>/): <error>"); never the
# engine's other errors (out of memory, a failed fork or wait)
MV_FAIL='^(FAIL |rules: .+ in /.*/$|rules: /.*/ \(as /.*/\): .+$)'
. ../lib/mutant-verdict.sh
mv_init

# the tool as it is, without what a build or a run left in it
mkdir "$work/base" "$work/base/source-rules-test" || exit 2
(cd ../source-rules-test && tar -cf - --exclude './mutant.*' --exclude ./rules-engine --exclude ./rules-engine-fast \
	--exclude ./rx-test --exclude '*.dSYM' .) | (cd "$work/base/source-rules-test" && tar -xf -) || exit 2
mkdir "$work/base/lib" && cp ../lib/mutant-verdict.sh "$work/base/lib/" || exit 2
sh ../source-rules-test/known.sh "$root" >"$work/known" && [ -s "$work/known" ] || {
	echo "known.sh read no configuration symbols from $root"
	exit 2
}

# LeakSanitizer: on where the compiler's build reports a leak with it
printf '#include <stdlib.h>\nint main(void) { void *p = malloc(16); p = 0; return p != 0; }\n' >"$work/leak.c"
if $cc $cflags -o "$work/leak" "$work/leak.c" >/dev/null 2>&1 &&
	ASAN_OPTIONS=detect_leaks=1 "$work/leak" 2>&1 | grep -q 'LeakSanitizer: detected memory leaks'; then
	ASAN_OPTIONS=${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=1
	export ASAN_OPTIONS
else
	echo "$cc has no LeakSanitizer: a mutant that only leaks survives"
fi
rm -rf "$work/leak" "$work/leak.c" "$work/leak.dSYM"

# checks <tmp> <flags> <build>: build the copy in <tmp>/w with <flags> and
# run the checks, to the first that fails (every one with MUTANT_ALL); their
# output in <tmp>/run.log, under a "checks:" line naming the ones that failed
# and a "build:" line; the exit 0 only when every one passed (3: the build
# failed)
checks() {
	tmp=$1
	t=$tmp/w/source-rules-test
	(cd "$t" && $cc $2 -o rules-engine rules.c rx.c && $cc $2 -o rx-test rx-test.c rx.c) >"$tmp/build.log" 2>&1 ||
		return 3
	failed=
	: >"$tmp/checks.log"
	for c in rx-cases rx-pairs rules selftest mutant-diff engine-diff; do
		[ -z "$failed" ] || [ -n "$all" ] || break
		echo "== $c" >>"$tmp/checks.log"
		case $c in
		rx-cases) (cd "$t" && ./rx-test cases) ;;
		rx-pairs) (cd "$t" && sh rx-pairs.sh) ;;
		rules) (cd "$t" && SRC="$root" KNOWN="$work/known" ./rules-engine ./*.rules) ;;
		selftest) (cd "$t" && sh selftest.sh) ;;
		mutant-diff) (cd "$t" && SRC="$root" KNOWN="$work/known" MDIFF_N=$mdn DIFF_SEED=1 DIFF_JOBS=1 sh mutant-diff.sh ./rules-engine) ;;
		engine-diff) (cd "$t" && SRC="$root" KNOWN="$work/known" DIFF_N=$dn DIFF_SEED=1 DIFF_JOBS=1 sh engine-diff.sh ./rules-engine) ;;
		esac >>"$tmp/checks.log" 2>&1 || failed="$failed $c"
	done
	{ echo "checks:${failed:- none failed}"; echo "build: $3"; cat "$tmp/checks.log"; } >"$tmp/run.log"
	rm -f "$tmp/checks.log"
	[ -z "$failed" ]
}

# check <tmp>: the plain build's checks, then for a copy that passes them the
# sanitizer build's (MUTANT_ALL: that one alone); the exit and run.log of the
# last
check() {
	if [ -z "$all" ]; then
		checks "$1" "$plain" plain || return
	fi
	checks "$1" "$cflags" sanitizers
}

# the records: <work>/m<i>/{name,file,subst}
n=0 bad=0
name= file=
while IFS= read -r line; do
	case $line in
	'mutant '*) name=${line#mutant } ;;
	'file '*) file=${line#file } ;;
	'perl '*)
		case $name in *"$only"*) ;; *) continue ;; esac
		n=$((n + 1))
		mkdir "$work/m$n" || exit 2
		printf '%s\n' "$name" >"$work/m$n/name"
		printf '%s\n' "$file" >"$work/m$n/file"
		printf '%s\n' "${line#perl }" >"$work/m$n/subst" ;;
	'' | '#'*) ;;
	*) echo "engine.mutants: unknown line: $line"; bad=$((bad + 1)) ;;
	esac
done <engine.mutants

# one mutant in <work>/m<i>: the edit, then check(); its result in m<i>/rc
# (the check's exit, or "stale"); the time into the library's mark after it
one() {
	m=$work/m$1
	f=$(cat "$m/file")
	cp -R "$work/base" "$m/w" || return 1
	perl -0pi -e "$(cat "$m/subst")" "$m/w/source-rules-test/$f" 2>"$m/perl.log"
	if cmp -s "$work/base/source-rules-test/$f" "$m/w/source-rules-test/$f"; then
		echo stale >"$m/rc"
	else
		check "$m"
		echo $? >"$m/rc"
	fi
	rm -rf "$m/w"
	date +%s >"$mv_mark"
}

# the unchanged copy must pass every check on both builds, or every mutant
# would look killed: checked beside the mutants, and nothing is judged before
mkdir "$work/clean" && cp -R "$work/base" "$work/clean/w" || exit 2
(
	check "$work/clean"
	echo $? >"$work/clean/rc"
) &

# MUTANT_JOBS workers, worker k on mutants k, k + jobs, ...
k=1
while [ "$k" -le "$jobs" ]; do
	(
		i=$k
		while [ "$i" -le "$n" ]; do
			one "$i"
			i=$((i + jobs))
		done
	) &
	k=$((k + 1))
done
wait
rc=$(cat "$work/clean/rc" 2>/dev/null)
if [ "$rc" != 0 ]; then
	echo "the unchanged copy fails (exit ${rc:-none}):"
	cat "$work/clean/build.log" "$work/clean/run.log" 2>/dev/null
	exit 2
fi
rm -rf "$work/clean"

i=1
while [ "$i" -le "$n" ]; do
	m=$work/m$i
	name=$(cat "$m/name")
	rc=$(cat "$m/rc" 2>/dev/null)
	case $rc in
	stale) mv_abort "$name" "STALE: the pattern does not match $(cat "$m/file")" "$m/perl.log" ;;
	3) mv_abort "$name" "NOBUILD: the mutant does not build" "$m/build.log" ;;
	'') mv_abort "$name" "no result: its run ended before it" ;;
	*) mv_judge "$name" "$rc" --run "$m/run.log" ;;
	esac
	i=$((i + 1))
done

# the checks that failed on each mutant
i=1
while [ "$i" -le "$n" ]; do
	[ -f "$work/m$i/run.log" ] && echo "  $(head -n 1 "$work/m$i/run.log") <- $(cat "$work/m$i/name")"
	i=$((i + 1))
done
[ "$bad" = 0 ] || echo "$bad unknown lines in engine.mutants"
[ "$n" -gt 0 ] || echo "no mutant holds \"$only\""
mv_summary && [ "$bad" = 0 ]
