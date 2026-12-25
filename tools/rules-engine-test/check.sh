#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The list of engine.mutants cannot rot between mutant runs: every record
# must change the file it names (a pattern that no longer matches is STALE in
# the run, and the run fails) and the mutated file must still compile, so
# that each mutant tests a check and not the compiler.
set -u
cd "$(dirname "$0")" || exit 2
cc=${CC:-cc}
t=../source-rules-test
w=$(mktemp -d "${TMPDIR:-/tmp}/rules-engine-test.XXXXXX") || exit 2
trap 'rm -rf "$w"' EXIT
n=0 fails=0 name= file=
while IFS= read -r line; do
	case $line in
	'mutant '*) name=${line#mutant } ;;
	'file '*) file=${line#file } ;;
	'perl '*)
		n=$((n + 1))
		case $file in
		rules.c | rx.c) ;;
		*) echo "FAIL rules-engine-test: $name: no such file $file"; fails=$((fails + 1)); continue ;;
		esac
		cp "$t/rules.c" "$t/rx.c" "$t/rx.h" "$w/" || exit 2
		perl -0pi -e "${line#perl }" "$w/$file" 2>"$w/perl.log"
		if cmp -s "$t/$file" "$w/$file"; then
			echo "FAIL rules-engine-test: $name: the pattern does not match $file"
			fails=$((fails + 1))
		elif ! $cc -std=c11 -D_POSIX_C_SOURCE=200809L -fsyntax-only "$w/$file" -I"$w" 2>"$w/cc.log"; then
			echo "FAIL rules-engine-test: $name: the mutated $file does not compile: $(grep -m1 error "$w/cc.log")"
			fails=$((fails + 1))
		fi ;;
	'' | '#'*) ;;
	*) echo "FAIL rules-engine-test: unknown line: $line"; fails=$((fails + 1)) ;;
	esac
done <engine.mutants
[ "$n" -gt 0 ] || { echo "FAIL rules-engine-test: engine.mutants holds no mutant"; exit 1; }
echo "rules-engine-test: $((n - fails)) of $n mutants of the engine apply and compile"
[ "$fails" -eq 0 ]
