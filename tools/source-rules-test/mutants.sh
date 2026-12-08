#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the rules can fail: take one line a rule stands on out of a
# scratch copy of the driver source, in turn, and require the rules to fail
# there. A mutant that survives is a rule that does not hold the line; a
# pattern that no longer matches the source is an error too, so the list
# cannot rot. The scratch copy must pass the rules before any mutation.
#
# The mutants are in *.mutants, records of three lines:
#
#   mutant <name>
#   file <path from the tree's root>
#   perl <substitution, applied by perl -0pi to the whole file>
#
# MUTANT_ONLY=<text>: only the mutants whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
src=${SRC:-../..}
only=${MUTANT_ONLY:-}
tmp=mutant.tmp
fail=0 total=0

# the files the rules look at, copied once
files=$(awk '$1 == "in" { print $2 }' ./*.rules | sort -u)
fresh() {
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	for f in $files; do
		[ -f "$src/$f" ] || continue
		mkdir -p "$tmp/$(dirname "$f")" && cp "$src/$f" "$tmp/$f" || exit 2
	done
}

fresh
if ! SRC="$tmp" awk -f rules.awk ./*.rules >"$tmp.log" 2>&1; then
	echo "the scratch copy fails without a mutation:"
	cat "$tmp.log"
	rm -rf "$tmp" "$tmp.log"
	exit 1
fi

run() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	total=$((total + 1))
	fresh
	if [ ! -f "$tmp/$file" ]; then
		echo "STALE    $name: $file is not a file the rules look at"
		fail=$((fail + 1))
		return
	fi
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$src/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if SRC="$tmp" awk -f rules.awk ./*.rules >"$tmp.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# read the records: name, file, substitution
for m in ./*.mutants; do
	name= file=
	while IFS= read -r line; do
		case $line in
		'mutant '*) name=${line#mutant } ;;
		'file '*) file=${line#file } ;;
		'perl '*) run "$name" "$file" "${line#perl }"; name= file= ;;
		''|'#'*) ;;
		*) echo "$m: unknown line: $line"; fail=$((fail + 1)) ;;
		esac
	done <"$m"
done

rm -rf "$tmp" "$tmp.log"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ] && [ "$total" -gt 0 ]
