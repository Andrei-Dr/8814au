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
# MUTANT_JOBS=<n>: n workers run the mutants' rules passes at once (default 1).
#   A gate sets it to the CPUs it holds, "MUTANT_JOBS=6 make mutants" (or
#   "make check"); the report is the same for every n: the verdicts come in
#   the order of the list, one per mutant, whatever the workers' timing.
#   Worker k takes every n-th mutant of the list from the k-th, in its own
#   overlay directory, and leaves each mutant's log and exit under the
#   mutant's number; the runner judges them in order as they come. A mutant
#   whose worker ended before its result fails the run (and a new worker
#   takes the rest of that slice), as does a worker that did not end
#   cleanly, or a number of verdicts other than the mutants of the list.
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
work=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# stop: the workers still running (children of this shell; a number the
# system gave out again is left alone) end before the scratch directory goes
stop() {
	k=0
	while [ "$k" -lt "$jobs" ]; do
		k=$((k + 1))
		eval "p=\${pid_$k:-}"
		[ -n "$p" ] && [ "$(ps -o ppid= -p "$p" 2>/dev/null | tr -d ' ')" = "$$" ] || continue
		kill "$p" 2>/dev/null
		wait "$p" 2>/dev/null
	done
}
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap 'stop; [ -n "${MUTANT_KEEP:-}" ] || rm -rf "$work"' EXIT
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

# check <name> <exit> <log>: the verdict on the rules pass with the mutated
# file in place of its own (only the checks of that file ran: the others held
# on the tree as it is). Killed: the pass exits 1 with a FAIL line and its
# count line. Any other non-zero exit, or 1 without its count line, is a pass
# that did not finish: that mutant is ABORTED (no kill is counted for it).
# Every log is kept.
check() {
	if [ "$2" = 0 ] || { [ "$2" = 1 ] && tail -n 1 "$3" | grep -Eq '^source rules: [0-9]+ of [0-9]+ failed$'; }; then
		mv_judge "$1" "$2" "$3"
	else
		mv_abort "$1" "exit $2: the rules pass did not finish" "$3"
	fi
}

# fresh <overlay> <file>: the overlay holds a copy of that file alone
fresh() {
	rm -rf "$1" && mkdir -p "$1/$(dirname "$2")" && cp "$src/$2" "$1/$2" || exit 2
}

# worker <k>: the mutants of its slice (lines "<number> TAB <list line>" on
# its input), each in the overlay $work/w<k>: the rules pass's output goes to
# $res/<number>/t.log, then its exit (or "stale" for an edit that changes
# nothing) to $res/<number>/rc, moved in place last so that the runner never
# reads half of one. It ends when the runner's shell is gone. The overlay is
# its own: a second worker on it stops at once ($ov.own).
worker() {
	ov=$work/w$1
	mkdir "$ov.own" || exit 2
	while IFS="$tab" read -r i kind name file op a b c; do
		kill -0 "$$" 2>/dev/null || exit 3
		d=$res/$i
		mkdir "$d" || exit 2
		if [ "$kind" = p ]; then
			{ IFS= read -r name; IFS= read -r file; IFS= read -r subst; } <"$hand/$i" || exit 2
			fresh "$ov" "$file"
			perl -0pi -e "$subst" "$ov/$file"
		else
			fresh "$ov" "$file"
			awk -v op="$op" -v a="$a" -v b="$b" -v c="$c" -f edit.awk "$src/$file" >"$ov/$file"
		fi
		if cmp -s "$src/$file" "$ov/$file"; then
			echo stale >"$d/rc.new"
		else
			SRC="$src" OVERLAY="$ov" ONLY="$file" awk -f rules.awk ./*.rules >"$d/t.log" 2>&1
			echo "$?" >"$d/rc.new"
		fi
		mv "$d/rc.new" "$d/rc" || exit 2
	done
}

# start <k> <after>: a worker for slice k, from the first mutant behind number <after>
start() {
	awk -F"$tab" -v k="$1" -v n="$jobs" -v after="$2" \
		'(NR - 1) % n + 1 == k && NR > after { print NR "\t" $0 }' "$list" >"$work/slice.$1" || exit 2
	worker "$1" <"$work/slice.$1" &
	eval "pid_$1=\$!"
}

# nap: a short wait for the next result
nap() {
	sleep 0.1 2>/dev/null || sleep 1
}

# the list, in the order of the report: "g TAB <the generated line>", or "p"
# for a record by hand (its name, file and substitution in $hand/<number>)
list=$work/list hand=$work/hand res=$work/r
mkdir "$hand" "$res" || exit 2
SRC="$src" GEN=1 awk -f rules.awk ./*.rules >"$tmp.gen" || { echo "mutant generation failed"; exit 2; }
n=0
while IFS="$tab" read -r name file op a b c; do
	case $name in *"$only"*) ;; *) continue ;; esac
	n=$((n + 1))
	printf 'g\t%s\t%s\t%s\t%s\t%s\t%s\n' "$name" "$file" "$op" "$a" "$b" "$c"
done <"$tmp.gen" >"$list"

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
			echo p >>"$list" ;;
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
lost=0
if [ "$n" != "$want" ]; then
	echo "the list holds $n mutants, the generated and hand-written ones are $want"
	lost=$((lost + 1))
fi

k=0
while [ "$k" -lt "$jobs" ]; do
	k=$((k + 1))
	start "$k" 0
done

# the verdicts, in the order of the list
i=0 judged=0
while IFS="$tab" read -r kind name file op a b c; do
	i=$((i + 1))
	[ "$kind" = p ] && { IFS= read -r name; IFS= read -r file; } <"$hand/$i"
	d=$res/$i
	k=$(((i - 1) % jobs + 1))
	eval "p=\$pid_$k"
	while [ ! -f "$d/rc" ] && kill -0 "$p" 2>/dev/null; do
		nap
	done
	judged=$((judged + 1))
	if [ ! -f "$d/rc" ]; then
		# the worker is gone: its exit, then a new one for the rest of its slice
		wait "$p"
		echo "worker $k ended (exit $?) before mutant $i ($name) had a result"
		lost=$((lost + 1))
		mv_abort "$name" "no result: its worker ended before it"
		rmdir "$work/w$k.own" 2>/dev/null
		start "$k" "$i"
		continue
	fi
	read -r rc <"$d/rc"
	if [ "$rc" = stale ]; then
		if [ "$kind" = p ]; then
			mv_abort "$name" "STALE: the pattern does not match $file"
		else
			mv_abort "$name" "STALE: the edit changes nothing in $file"
		fi
	elif [ -f "$d/t.log" ]; then
		check "$name" "$rc" "$d/t.log"
	else
		lost=$((lost + 1))
		mv_abort "$name" "exit $rc: the rules pass left no log"
	fi
done <"$list"

# every worker ended cleanly, and every mutant has its verdict
k=0
while [ "$k" -lt "$jobs" ]; do
	k=$((k + 1))
	eval "p=\$pid_$k"
	wait "$p"
	rc=$?
	eval "pid_$k="
	if [ "$rc" != 0 ]; then
		echo "worker $k ended with exit $rc"
		lost=$((lost + 1))
	fi
done
if [ "$judged" != "$want" ]; then
	echo "$judged verdicts for $want mutants"
	lost=$((lost + 1))
fi

rm -rf "$tmp" "$tmp.log" "$tmp.gen" "$tmp.known"
[ "$bad" = 0 ] || echo "$bad unknown lines in the .mutants files"
[ "$lost" = 0 ] || echo "$lost lost results: the run is incomplete"
mv_summary && [ "$bad" = 0 ] && [ "$lost" = 0 ]
