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
# - generated: for every check of every rule, the mutants the engine prints
#   with GEN=1 (rules.awk's header lists them): the check made dead, its
#   condition made false, its consequence emptied or put under if (0), the
#   check moved behind what it protects, the statement taken out, an
#   ordered statement moved past the next. Each is applied as edit.awk
#   applies it.
# - regression.mutants: broken fixes written by hand, records of
#     mutant <name>
#     file <path from the tree's root>
#     perl <substitution, applied by perl -0pi to the whole file>
#
# The engine (RULES_ENGINE, ./rules-engine unless set: make mutants names
# rules-engine-fast, make mutants-san rules-engine, the sanitizer build, both
# built from rules.c by the Makefile) makes every mutant's pass in one
# process: the edit,
# then the rules with the mutated file in place of its own (ONLY that file:
# the others held on the tree as it is), its output in a log of its own. Its
# pass always ends on its count line, so its exit is the verdict's: 1 with a
# FAIL line killed, 0 survived. The verdicts are the shared library's, in one
# batch (mv_judge_all), in the order of the list; every log is kept. A
# worker that dies of its own fault (an exit, or a signal such as SIGABRT or
# SIGSEGV) has its mutant ABORTED, with the log of its pass as far as it got,
# and a new worker takes the rest of its slice; one killed from outside gets
# none. A run that ends before a mutant's result has that mutant ABORTED (no
# result), or TIMEOUT when the library's time limit (MV_LIMIT seconds with no
# result) ended it. Any of these ends the run non-zero, each by its name, so
# that MUTANT_ONLY can run it again alone.
#
# MUTANT_ONLY=<text>: only the mutants whose name holds it.
# MUTANT_JOBS=<n>: n workers (processes of the engine) at once (default 1);
#   the report is the same for every n. A gate sets it to the CPUs it holds,
#   "MUTANT_JOBS=6 make mutants" (or "make check", which runs the mutants
#   on both builds).
set -u
cd "$(dirname "$0")" || exit 2
src=${SRC:-../..}
only=${MUTANT_ONLY:-}
jobs=${MUTANT_JOBS:-1}
case $jobs in
'' | 0* | *[!0-9]*)
	echo "MUTANT_JOBS is not a positive number: $jobs"
	exit 2
	;;
esac
engine=${RULES_ENGINE:-./rules-engine}
[ -x "$engine" ] || {
	echo "no engine $engine (make rules-engine builds it)"
	exit 2
}
work=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the engine's own output
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$work"' EXIT
trap 'exit 130' HUP INT TERM
tmp=$work/t
# a kill counts only with a FAIL line of the rules pass (bad() prints
# "FAIL <rules file>:<line>: <rule>: <why>"), on a pass that exits 1
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
bad=0 lost=0
tab=$(printf '\t')

# the configuration symbols of the unmutated tree, once for every run
sh known.sh "$src" >"$tmp.known" || exit 2
KNOWN=$tmp.known
export KNOWN

if ! SRC="$src" "$engine" ./*.rules >"$tmp.log" 2>&1; then
	echo "the tree fails the rules without a mutation:"
	cat "$tmp.log"
	rm -f "$tmp.log"
	exit 1
fi
mv_init

# the list, in the order of the report: "g TAB <the generated line>", or "p"
# for a record by hand (its name, file and substitution in $hand/<number>);
# the names of the same mutants, one a line, in $names
list=$work/list hand=$work/hand names=$work/names
mkdir "$hand" || exit 2
SRC="$src" GEN=1 "$engine" ./*.rules >"$tmp.gen" || { echo "mutant generation failed"; exit 2; }
n=0
while IFS="$tab" read -r name file op a b c; do
	case $name in *"$only"*) ;; *) continue ;; esac
	n=$((n + 1))
	printf 'g\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$file" "$op" "$a" "$b" "$c" >&3
	printf '%s\n' "$name"
done <"$tmp.gen" >"$names" 3>"$list"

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
			n=$((n + 1))
			printf '%s\n%s\n%s\n' "$name" "$file" "$subst" >"$hand/$n" || exit 2
			echo p >>"$list"
			printf '%s\n' "$name" >>"$names" ;;
		''|'#'*) ;;
		*) echo "$m: unknown line: $line"; bad=$((bad + 1)) ;;
		esac
	done <"$m"
done

# the number of mutants, counted apart from the list: every generated line
# and every perl line whose name holds MUTANT_ONLY
want=$(MUTANT_ONLY="$only" awk -F"$tab" '
	function holds(s) { return ENVIRON["MUTANT_ONLY"] == "" || index(s, ENVIRON["MUTANT_ONLY"]) }
	FILENAME ~ /\.gen$/ { if (holds($1)) n++; next }
	FNR == 1 { name = "" }
	/^mutant / { name = substr($0, 8) }
	/^perl / && holds(name) { n++ }
	END { print n + 0 }' "$tmp.gen" ./*.mutants)
if [ "$n" != "$want" ]; then
	echo "the list holds $n mutants, the generated and hand-written ones are $want"
	lost=$((lost + 1))
fi

# every mutant's pass; the results "name TAB exit TAB log" (or "name TAB
# -abort TAB why") in $rows, in the order of the list. The engine writes the
# time into the library's mark after each mutant, for its time limit.
: >"$work/rows"
SRC="$src" MUTANT_LIST="$list" MUTANT_HAND="$hand" MUTANT_WORK="$work" MUTANT_TSV="$work/rows" \
	MUTANT_JOBS="$jobs" MUTANT_MARK="$mv_mark" "$engine" ./*.rules
rc=$?
[ "$rc" = 0 ] || echo "the engine ended with exit $rc"
if [ "$rc" != 0 ] && [ ! -s "$work/rows" ]; then
	# the engine ended before its table: what its workers wrote ("number TAB
	# row"), in the order of the list; a mutant with none is "-none"
	cat "$work"/rows.* 2>/dev/null | awk -F"$tab" -v names="$names" '
		$1 ~ /^[1-9][0-9]*$/ { i = $1; sub(/^[0-9]+\t/, ""); row[i] = $0; if (i > n) n = i }
		END {
			for (i = 1; i <= n && (getline name < names) > 0; i++)
				print (i in row) ? row[i] : name "\t-none"
		}' >"$work/rows"
fi
mv_judge_all "$work/rows" "$names" || { echo "the results could not be judged"; lost=$((lost + 1)); }

# every mutant has its verdict, and an engine that ended well its result
rows=$(wc -l <"$work/rows" | tr -d ' ')
judged=$(wc -l <"$names" | tr -d ' ')
if [ "$rc" = 0 ] && [ "$rows" != "$judged" ]; then
	echo "the engine's table holds $rows results for $judged mutants"
	lost=$((lost + 1))
fi
[ "$rows" -gt "$judged" ] && judged=$rows
if [ "$judged" != "$want" ]; then
	echo "$judged verdicts for $want mutants"
	lost=$((lost + 1))
fi

rm -f "$tmp.log" "$tmp.gen" "$tmp.known"
[ "$bad" = 0 ] || echo "$bad unknown lines in the .mutants files"
[ "$lost" = 0 ] || echo "$lost lost results: the run is incomplete"
mv_summary && [ "$bad" = 0 ] && [ "$lost" = 0 ] && [ "$rc" = 0 ]
