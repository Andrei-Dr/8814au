#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the rules catch a broken check, not only that their patterns
# match: every mutant below breaks the source in one place, in a scratch
# copy of one file, and the rules must fail on it. A mutant that survives is
# a check the rules do not hold; a mutant that changes nothing is an error.
# The unmutated tree must pass first.
#
# Two sets:
# - generated: for every check of every rule, the mutants rules.awk prints
#   with GEN=1 (its header lists them): the check made dead, its condition
#   made false, its consequence emptied or put under if (0), the check
#   moved behind what it protects, the statement taken out, an ordered
#   statement moved past the next. Each is applied by edit.awk.
# - regression.mutants: broken fixes written by hand, records of
#     mutant <name>
#     file <path from the tree's root>
#     perl <substitution, applied by perl -0pi to the whole file>
#
# MUTANT_ONLY=<text>: only the mutants whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
src=${SRC:-../..}
only=${MUTANT_ONLY:-}
work=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$work"' EXIT
trap 'exit 130' HUP INT TERM
tmp=$work/t
# a kill counts only with a FAIL line of the rules pass (rules.awk bad() prints
# "FAIL <rules file>:<line>: <rule>: <why>"), on a pass that exits 1 and ends
# with its count line "source rules: N of M failed"
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
bad=0
tab=$(printf '\t')

# the configuration symbols of the unmutated tree, once for every run
sh known.sh "$src" >"$tmp.known" || exit 2
KNOWN=$tmp.known
export KNOWN

if ! SRC="$src" awk -f rules.awk ./*.rules >"$tmp.log" 2>&1; then
	echo "the tree fails the rules without a mutation:"
	cat "$tmp.log"
	rm -f "$tmp.log"
	exit 1
fi
mv_init

# check <name> <file>: the rules on the tree with $tmp/<file> in place of its file
# (only the checks of that file run: the others held on the tree as it is).
# Killed: the pass exits 1 with a FAIL line and its count line. Any other
# non-zero exit, or 1 without its count line, is a pass that did not finish:
# that mutant is ABORTED (no kill is counted for it). Every log is kept.
check() {
	SRC="$src" OVERLAY="$tmp" ONLY="$2" awk -f rules.awk ./*.rules >"$tmp.log" 2>&1
	rc=$?
	if [ "$rc" = 0 ] || { [ "$rc" = 1 ] && tail -n 1 "$tmp.log" | grep -Eq '^source rules: [0-9]+ of [0-9]+ failed$'; }; then
		mv_judge "$1" "$rc" "$tmp.log"
	else
		mv_abort "$1" "exit $rc: the rules pass did not finish" "$tmp.log"
	fi
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/$(dirname "$1")" && cp "$src/$1" "$tmp/$1" || exit 2
}

# generated
SRC="$src" GEN=1 awk -f rules.awk ./*.rules >"$tmp.gen" || { echo "mutant generation failed"; exit 2; }
while IFS="$tab" read -r name file op a b c; do
	case $name in *"$only"*) ;; *) continue ;; esac
	fresh "$file"
	awk -v op="$op" -v a="$a" -v b="$b" -v c="$c" -f edit.awk "$src/$file" >"$tmp/$file"
	if cmp -s "$src/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the edit changes nothing in $file"
		continue
	fi
	check "$name" "$file"
done <"$tmp.gen"

# by hand
for m in ./*.mutants; do
	[ -f "$m" ] || continue
	name= file=
	while IFS= read -r line; do
		case $line in
		'mutant '*) name=${line#mutant } ;;
		'file '*) file=${line#file } ;;
		'perl '*)
			subst=${line#perl }
			case $name in *"$only"*) ;; *) continue ;; esac
			fresh "$file"
			perl -0pi -e "$subst" "$tmp/$file"
			if cmp -s "$src/$file" "$tmp/$file"; then
				mv_abort "$name" "STALE: the pattern does not match $file"
			else
				check "$name" "$file"
			fi ;;
		''|'#'*) ;;
		*) echo "$m: unknown line: $line"; bad=$((bad + 1)) ;;
		esac
	done <"$m"
done

rm -rf "$tmp" "$tmp.log" "$tmp.gen" "$tmp.known"
[ "$bad" = 0 ] || echo "$bad unknown lines in the .mutants files"
mv_summary && [ "$bad" = 0 ]
