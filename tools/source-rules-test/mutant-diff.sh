#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The engine's mutant passes against plain passes on the same edits. A
# mutant run (mutants.sh) makes every mutant's pass in one process, with
# shortcuts of its own: the edit made in memory (as edit.awk makes it), and
# what cannot differ from the unmutated file's pass left out. Here MDIFF_N
# mutants of each kind (default 3: of every op of the generated ones, of the
# generated wraps of more than one line, and of the records by hand), drawn
# from DIFF_SEED (default 1), go through one such
# run; then each one again on its own: its edit made by edit.awk (a generated
# one) or perl (one by hand) into an overlay, and a plain pass of the engine
# on it (ONLY that file). The two must print the same bytes and exit the same
# (an edit that changes nothing: STALE in both). DIFF_JOBS at once (default 1).
#
#   sh mutant-diff.sh <engine>
#
# The last line: "mutant-diff: N of N mutants pass as their edits do (seed S)";
# each one that does not is a FAIL line, with its work kept.
set -u
cd "$(dirname "$0")" || exit 2
eng=${1:?usage: mutant-diff.sh <engine>}
case $eng in /*) ;; *) eng=$PWD/$eng ;; esac
src=${SRC:-../..}
per=${MDIFF_N:-3}
seed=${DIFF_SEED:-1}
jobs=${DIFF_JOBS:-1}
for v in "$per" "$seed" "$jobs"; do
	case $v in '' | *[!0-9]*) echo "mutant-diff: MDIFF_N, DIFF_SEED and DIFF_JOBS are numbers"; exit 2 ;; esac
done
[ -x "$eng" ] || { echo "mutant-diff: no engine $eng"; exit 2; }
w=$(mktemp -d "${TMPDIR:-/tmp}/mutant-diff.XXXXXX") || exit 2
trap 'rm -rf "$w"' EXIT
trap 'exit 130' HUP INT TERM
if [ -z "${KNOWN:-}" ]; then
	sh known.sh "$src" >"$w/known" && [ -s "$w/known" ] || { echo "mutant-diff: known.sh read no symbols"; exit 2; }
	KNOWN=$w/known
fi
export KNOWN
tab=$(printf '\t')

# every mutant: "g TAB name TAB file TAB op TAB a TAB b TAB c" for a generated
# one, "p TAB name TAB file TAB subst" for one by hand
SRC="$src" GEN=1 "$eng" ./*.rules >"$w/gen" || { echo "mutant-diff: mutant generation failed"; exit 2; }
{
	sed "s/^/g$tab/" "$w/gen"
	awk -v t="$tab" '
		FNR == 1 { name = ""; file = "" }
		/^mutant / { name = substr($0, 8) }
		/^file / { file = substr($0, 6) }
		/^perl / { print "p" t name t file t substr($0, 6) }' ./*.mutants
} >"$w/all"

# MDIFF_N of each kind (the op of a generated one, "perl" for one by hand),
# through a generator of its own (awks differ in theirs), in the order of the
# list; then MDIFF_N of the wraps of more than one line, which alone tell the
# line a wrap closes behind from the line it opens before (drawn last, so the
# draws of the kinds are what they are without them)
awk -F "$tab" -v per="$per" -v seed="$seed" '
	function rnd(m) {
		x = (48271 * x) % 2147483647
		return x % m
	}
	{ k = $1 == "p" ? "perl" : $4; n[k]++; at[k, n[k]] = NR }
	$1 == "g" && $4 == "wrap" && $5 != $6 { wide[++nwide] = NR }
	END {
		x = seed % 2147483646 + 1
		for (k in n)
			kinds[++nk] = k
		# the kinds in one order on every awk
		for (i = 2; i <= nk; i++)
			for (j = i; j > 1 && kinds[j - 1] > kinds[j]; j--) {
				t = kinds[j]; kinds[j] = kinds[j - 1]; kinds[j - 1] = t
			}
		for (i = 1; i <= nk; i++) {
			k = kinds[i]
			for (j = 1; j <= per && j <= n[k]; j++) {
				for (try = 0; try < 100; try++) {
					r = at[k, rnd(n[k]) + 1]
					if (!(r in pick))
						break
				}
				pick[r] = 1
			}
		}
		for (j = 1; j <= per && j <= nwide; j++) {
			for (try = 0; try < 100; try++) {
				r = wide[rnd(nwide) + 1]
				if (!(r in pick))
					break
			}
			pick[r] = 1
		}
		for (r in pick)
			print r
	}' "$w/all" | sort -n >"$w/picked"
awk -F "$tab" 'NR == FNR { want[$1] = 1; next } FNR in want' "$w/picked" "$w/all" >"$w/sel"
n=$(wc -l <"$w/sel" | tr -d ' ')
[ "$n" -gt 0 ] || { echo "mutant-diff: no mutant drawn"; exit 2; }

# the run, as mutants.sh makes it
mkdir "$w/hand" "$w/run" || exit 2
i=0
while IFS= read -r line; do
	i=$((i + 1))
	case $line in
	p"$tab"*)
		rest=${line#p"$tab"}
		name=${rest%%"$tab"*} rest=${rest#*"$tab"}
		file=${rest%%"$tab"*} subst=${rest#*"$tab"}
		printf '%s\n%s\n%s\n' "$name" "$file" "$subst" >"$w/hand/$i"
		echo p ;;
	*) printf '%s\n' "$line" ;;
	esac
done <"$w/sel" >"$w/list"
SRC="$src" MUTANT_LIST="$w/list" MUTANT_HAND="$w/hand" MUTANT_WORK="$w/run" MUTANT_TSV="$w/rows" \
	MUTANT_JOBS="$jobs" "$eng" ./*.rules >"$w/run.out" 2>&1 || {
	echo "FAIL mutant-diff: the mutant run ended with exit $?:"
	cat "$w/run.out"
	trap - EXIT
	exit 1
}

# one mutant on its own: its edit into an overlay, a plain pass; then the
# mutant run's row and log against it
cat >"$w/one.sh" <<'EOF'
set -u
w=$1 eng=$2 i=$3
tab=$(printf '\t')
line=$(sed -n "${i}p" "$w/sel")
row=$(sed -n "${i}p" "$w/rows")
o=$w/o$i
IFS=$tab read -r kind name file op a b c <<END
$line
END
mkdir -p "$o/$(dirname "$file")" || exit 2
if [ "$kind" = p ]; then
	cp "$SRC/$file" "$o/$file" && perl -0pi -e "$(sed -n 3p "$w/hand/$i")" "$o/$file" || exit 2
else
	awk -v op="$op" -v a="$a" -v b="$b" -v c="$c" -f edit.awk "$SRC/$file" >"$o/$file" || exit 2
fi
if cmp -s "$SRC/$file" "$o/$file"; then
	echo STALE >"$o/ref"
else
	OVERLAY=$o ONLY=$file "$eng" ./*.rules >"$o/ref" 2>&1
	echo "exit $?" >>"$o/ref"
fi
case $row in
*"$tab-abort${tab}STALE: "*) echo STALE >"$o/got" ;;
*"$tab-abort$tab"* | *"$tab-none") echo "$row" >"$o/got" ;;
*)
	rc=${row#"$name$tab"} rc=${rc%%"$tab"*}
	{ cat "${row##*"$tab"}"; echo "exit $rc"; } >"$o/got" 2>&1 ;;
esac
if cmp -s "$o/ref" "$o/got"; then
	echo "same $i"
	rm -rf "$o"
else
	echo "FAIL mutant-diff: $name ($file $op${a:+ $a}${b:+ $b}): the mutant run's pass is not the plain pass of its edit (kept: $o)"
fi
EOF
i=1
while [ "$i" -le "$n" ]; do
	echo "$i"
	i=$((i + 1))
done | SRC="$src" xargs -n 1 -P "$jobs" sh "$w/one.sh" "$w" "$eng" >"$w/results"
same=$(grep -c '^same ' "$w/results")
if [ "$same" != "$n" ]; then
	grep -v '^same ' "$w/results"
	trap - EXIT
	echo "FAIL mutant-diff: $same of $n mutants pass as their edits do (seed $seed; work kept in $w)"
	exit 1
fi
echo "mutant-diff: $n of $n mutants pass as their edits do, $(awk -F "$tab" '$2 == 1' "$w/rows" | wc -l | tr -d ' ') of them killed (seed $seed)"
