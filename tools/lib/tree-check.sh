#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Every tools/*/mutants.sh takes its verdicts from mutant-verdict.sh: it
# sources the helper, declares its own failure-line shape (MV_FAIL=), ends
# with mv_summary, and prints no verdict line of its own (no bare "killed",
# "SURVIVED", "STALE" or "NOBUILD" echo, where a kill could be counted
# without its failure line).
cd "$(dirname "$0")/.." || exit 2
fail=0 n=0
for f in */mutants.sh; do
	n=$((n + 1))
	why=
	grep -Eq '^[[:space:]]*\. [^#]*lib/mutant-verdict\.sh' "$f" || why="does not source lib/mutant-verdict.sh"
	[ -n "$why" ] || grep -Eq "^[[:space:]]*MV_FAIL=" "$f" || why="declares no failure-line shape (MV_FAIL=)"
	[ -n "$why" ] || grep -Eq '^[[:space:]]*mv_summary' "$f" || why="does not end with mv_summary"
	[ -n "$why" ] || ! grep -Eq "echo [\"']?(killed|SURVIVED|STALE|NOBUILD)[ \"']" "$f" || why="prints a verdict of its own: $(grep -nE "echo [\"']?(killed|SURVIVED|STALE|NOBUILD)[ \"']" "$f" | head -1 | cut -c1-80)"
	if [ -n "$why" ]; then
		echo "FAIL $f: $why"
		fail=$((fail + 1))
	fi
done
[ "$n" -gt 0 ] || { echo "no mutants.sh found"; exit 2; }
echo "$((n - fail)) of $n mutants.sh take their verdicts from lib/mutant-verdict.sh"
[ "$fail" -eq 0 ]
