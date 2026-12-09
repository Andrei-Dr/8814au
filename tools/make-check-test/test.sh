#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The root `make check` over fixture tools (HOST_CHECKS on the command line):
#   - a failing tool ahead of a passing one: both run, the run fails, and it
#     reports 1 of 2 passed and names the one that failed;
#   - two passing tools: the run passes and reports 2 of 2.
#
# Environment: ROOT (the tree whose Makefile is tested, default ../..), so
# that mutants.sh can test a scratch copy.
set -u
here=$(cd "$(dirname "$0")" && pwd) || exit 2
root=${ROOT:-$here/../..}
fx=$here/fixtures
fail=0

run() { # run <HOST_CHECKS>: the output in $out, the exit code in $rc
	out=$(make --no-print-directory -C "$root" check HOST_CHECKS="$1" 2>&1)
	rc=$?
}
has() { # has <case> <line>
	printf '%s\n' "$out" | grep -qxF "$2" || { echo "FAIL $1: no line \"$2\""; fail=1; }
}
hasnt() { # hasnt <case> <fixed string>
	if printf '%s\n' "$out" | grep -qF "$2"; then echo "FAIL $1: a line holds \"$2\""; fail=1; fi
}

run "$fx/fail/ $fx/pass/"
[ "$rc" -ne 0 ] || { echo "FAIL a failing tool first: make check exited 0"; fail=1; }
has "a failing tool first" "fixture fail ran"
has "a failing tool first" "fixture pass ran"
has "a failing tool first" "check: 1 of 2 passed"
has "a failing tool first" "check: 1 failed: $fx/fail/"

run "$fx/pass/ $fx/pass/"
[ "$rc" -eq 0 ] || { echo "FAIL two passing tools: make check exited $rc"; fail=1; }
has "two passing tools" "check: 2 of 2 passed"
hasnt "two passing tools" "failed"

if [ "$fail" -ne 0 ]; then
	printf '%s\n' "--- the last run:" "$out"
	exit 1
fi
echo "make-check-test: the root check runs every tool past a failure and counts them: ok"
