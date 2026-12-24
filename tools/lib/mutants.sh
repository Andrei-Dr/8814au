#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the library's own test can fail: every record of verdict.mutants
# breaks mutant-verdict.sh in one place, in a scratch copy of this directory,
# and selftest.sh runs on the copy; it must fail with a FAIL line. A record
# that changes nothing is ABORTED. The unmutated copy must pass first.
#
# MUTANT_ONLY=<text>: only the mutants whose name holds it.
# MUTANT_JOBS=<n>: n mutants at once (default 1; the test sleeps on its time
#   limits most of its 30 s, so more jobs than CPUs is fine).
set -u
cd "$(dirname "$0")" || exit 2
only=${MUTANT_ONLY:-}
jobs=${MUTANT_JOBS:-1}
case $jobs in
'' | 0* | *[!0-9]*)
	echo "MUTANT_JOBS is not a positive number: $jobs"
	exit 2
	;;
esac
work=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with every mutant's run
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$work"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line of the test ("FAIL selftest: ")
MV_FAIL='^FAIL selftest: '
. ../lib/mutant-verdict.sh
mv_init

# <dir>: a copy of what selftest.sh reads
copy() {
	mkdir "$1" && cp mutant-verdict.sh selftest.sh tree-check.sh "$1/"
}

copy "$work/clean" || exit 2
if ! sh "$work/clean/selftest.sh" >"$work/clean.log" 2>&1; then
	echo "the unchanged library fails its test:"
	cat "$work/clean.log"
	exit 2
fi

n=0 bad=0 name=
while IFS= read -r line; do
	case $line in
	'mutant '*) name=${line#mutant } ;;
	'perl '*)
		case $name in *"$only"*) ;; *) continue ;; esac
		n=$((n + 1))
		mkdir "$work/m$n" || exit 2
		printf '%s\n' "$name" >"$work/m$n/name"
		printf '%s\n' "${line#perl }" >"$work/m$n/subst" ;;
	'' | '#'*) ;;
	*) echo "verdict.mutants: unknown line: $line"; bad=$((bad + 1)) ;;
	esac
done <verdict.mutants

# one mutant in <work>/m<i>: the edit, the test; its result in m<i>/rc (the
# test's exit, or "stale"); the time into the library's mark after it
one() {
	m=$work/m$1
	copy "$m/w" || return 1
	perl -0pi -e "$(cat "$m/subst")" "$m/w/mutant-verdict.sh" 2>"$m/perl.log"
	if cmp -s mutant-verdict.sh "$m/w/mutant-verdict.sh"; then
		echo stale >"$m/rc"
	else
		sh "$m/w/selftest.sh" >"$m/run.log" 2>&1
		echo $? >"$m/rc"
	fi
	rm -rf "$m/w"
	date +%s >"$mv_mark"
}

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

i=1
while [ "$i" -le "$n" ]; do
	m=$work/m$i
	name=$(cat "$m/name")
	rc=$(cat "$m/rc" 2>/dev/null)
	case $rc in
	stale) mv_abort "$name" "STALE: the pattern does not match mutant-verdict.sh" "$m/perl.log" ;;
	'') mv_abort "$name" "no result: its run ended before it" ;;
	*) mv_judge "$name" "$rc" --run "$m/run.log" ;;
	esac
	i=$((i + 1))
done
[ "$bad" = 0 ] || echo "$bad unknown lines in verdict.mutants"
[ "$n" -gt 0 ] || echo "no mutant holds \"$only\""
mv_summary && [ "$bad" = 0 ]
