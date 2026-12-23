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
fail=0 total=0 aborted=0 kept=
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

# check <name> <file>: the rules on the tree with $tmp/<file> in place of its file
# (only the checks of that file run: the others held on the tree as it is).
# Killed: the pass exits 1 with a FAIL line. Any other non-zero exit, or 1
# without a FAIL line, is a pass that did not finish: that mutant is ABORTED
# (no kill is counted for it), and its log is kept in a directory of its own
# that outlives the run.
check() {
	SRC="$src" OVERLAY="$tmp" ONLY="$2" awk -f rules.awk ./*.rules >"$tmp.log" 2>&1
	rc=$?
	if [ "$rc" = 0 ]; then
		echo "SURVIVED $1"
		fail=$((fail + 1))
	elif [ "$rc" = 1 ] && grep -q '^FAIL ' "$tmp.log"; then
		echo "killed   $1"
	else
		aborted=$((aborted + 1))
		if [ -z "$kept" ]; then
			kept=$(mktemp -d "$PWD/mutant.aborted.XXXXXX") || exit 2
		fi
		{ echo "mutant $1"; echo "exit $rc"; cat "$tmp.log"; } >"$kept/$aborted.log"
		echo "ABORTED  $1 (exit $rc; log: $kept/$aborted.log)"
	fi
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/$(dirname "$1")" && cp "$src/$1" "$tmp/$1" || exit 2
}

# generated
SRC="$src" GEN=1 awk -f rules.awk ./*.rules >"$tmp.gen" || { echo "mutant generation failed"; exit 2; }
while IFS="$tab" read -r name file op a b c; do
	case $name in *"$only"*) ;; *) continue ;; esac
	total=$((total + 1))
	fresh "$file"
	awk -v op="$op" -v a="$a" -v b="$b" -v c="$c" -f edit.awk "$src/$file" >"$tmp/$file"
	if cmp -s "$src/$file" "$tmp/$file"; then
		echo "STALE    $name: the edit changes nothing in $file"
		fail=$((fail + 1))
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
			total=$((total + 1))
			fresh "$file"
			perl -0pi -e "$subst" "$tmp/$file"
			if cmp -s "$src/$file" "$tmp/$file"; then
				echo "STALE    $name: the pattern does not match $file"
				fail=$((fail + 1))
			else
				check "$name" "$file"
			fi ;;
		''|'#'*) ;;
		*) echo "$m: unknown line: $line"; fail=$((fail + 1)) ;;
		esac
	done <"$m"
done

rm -rf "$tmp" "$tmp.log" "$tmp.gen" "$tmp.known"
echo "$((total - fail - aborted)) of $total mutants killed"
if [ "$aborted" -gt 0 ]; then
	echo "$aborted of $total mutants aborted (the rules pass did not finish; logs in $kept)"
fi
[ "$fail" -eq 0 ] && [ "$aborted" -eq 0 ] && [ "$total" -gt 0 ]
