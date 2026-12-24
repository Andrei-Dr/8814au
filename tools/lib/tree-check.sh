#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Every tools/*/mutants.sh takes its verdicts from mutant-verdict.sh: it
# sources the helper, declares its own failure-line shape (MV_FAIL=, not an
# empty or match-anything one: '', '.', '.*', '^', '$'), calls mv_init, ends
# with mv_summary as its last command (so the run's exit is the summary's,
# not ended by "|| ..." or a later command), and prints no verdict line of
# its own (no bare "killed", "SURVIVED", "ABORTED", "STALE" or "NOBUILD" by
# echo or printf, where a kill could be counted without its failure line).
# A runner that judges in one batch (mv_judge_all) hands it the names of all
# its mutants as well, so that a mutant with no result is judged, not dropped.
# It reads the text only: an exit taken on some path before the summary is
# for review to see.
# tree-check.sh [<dir>]: the runners under <dir> (default: tools/)
cd "${1:-$(dirname "$0")/..}" || exit 2
verdict="(echo|printf) [\"']?(killed|SURVIVED|ABORTED|TIMEOUT|STALE|NOBUILD)[ \"'\\\\]"
fail=0 n=0
for f in */mutants.sh; do
	n=$((n + 1))
	why=
	last=$(grep -vE '^[[:space:]]*(#|$)' "$f" | tail -n 1)
	grep -Eq '^[[:space:]]*\. [^#]*lib/mutant-verdict\.sh' "$f" || why="does not source lib/mutant-verdict.sh"
	[ -n "$why" ] || grep -Eq "^[[:space:]]*MV_FAIL=" "$f" || why="declares no failure-line shape (MV_FAIL=)"
	[ -n "$why" ] || ! grep -Eq "^[[:space:]]*MV_FAIL=(''|\"\"|'\\^?\\.\\*?'|'\\^'|'\\$')?[[:space:]]*(#.*)?$" "$f" ||
		why="declares a failure-line shape that matches any line"
	[ -n "$why" ] || grep -Eq '^[[:space:]]*mv_init([[:space:]]|$)' "$f" || why="does not call mv_init"
	[ -n "$why" ] || { printf '%s\n' "$last" | grep -Eq '^[[:space:]]*mv_summary([[:space:]]|$)' &&
		! printf '%s\n' "$last" | grep -Eq '\|\||;'; } || why="does not end with mv_summary as its last command: $(printf '%s' "$last" | cut -c1-60)"
	[ -n "$why" ] || ! grep -Eq "$verdict" "$f" || why="prints a verdict of its own: $(grep -nE "$verdict" "$f" | head -1 | cut -c1-80)"
	[ -n "$why" ] || ! grep -E '(^|[;&|[:space:]])mv_judge_all([[:space:]]|$)' "$f" |
		grep -vqE '(^|[;&|[:space:]])mv_judge_all[[:space:]]+[^[:space:]#;&|]+[[:space:]]+[^[:space:]#;&|]+' ||
		why="calls mv_judge_all without the names of its mutants"
	if [ -n "$why" ]; then
		echo "FAIL $f: $why"
		fail=$((fail + 1))
	fi
done
[ "$n" -gt 0 ] || { echo "no mutants.sh found"; exit 2; }
echo "$((n - fail)) of $n mutants.sh take their verdicts from lib/mutant-verdict.sh"
[ "$fail" -eq 0 ]
