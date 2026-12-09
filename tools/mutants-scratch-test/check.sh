#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Two runs of one mutants.sh in one tree must not share a scratch directory:
# a fixed name lets one run replace the tree another run is judging, and a
# mutant verdict then comes from the wrong tree. Each script must name its
# scratch directory with mktemp and remove it when it exits.
set -u
cd "$(dirname "$0")/.." || exit 2
fail=0 n=0
for f in */mutants.sh; do
	n=$((n + 1))
	if grep -Eq '^[[:space:]]*(work|tmp)=mutant[.a-z]*[[:space:]]*$' "$f"; then
		echo "FAIL $f: a fixed scratch directory name"
		fail=$((fail + 1))
	elif ! grep -Eq 'mktemp -d' "$f"; then
		echo "FAIL $f: the scratch directory is not made with mktemp -d"
		fail=$((fail + 1))
	elif ! grep -Eq "^trap '.*rm -rf .*' EXIT" "$f"; then
		echo "FAIL $f: the scratch directory is not removed on exit"
		fail=$((fail + 1))
	fi
done
[ "$n" -gt 0 ] || { echo "no mutants.sh found"; exit 2; }
echo "$((n - fail)) of $n mutants.sh use a scratch directory of their own"
[ "$fail" -eq 0 ]
