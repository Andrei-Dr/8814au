#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The C engine against the awk one on edits of the source the mutants do not
# make: DIFF_N random single edits (default 500) of the statements of the
# functions the rules read (the statements DUMP lists): a statement deleted,
# two neighbor statements swapped, the body of a block emptied. For each, the
# edited file goes into an overlay and both engines run the rules of that
# file (ONLY): their output and exit must be the same bytes. The edits come
# from DIFF_SEED (default 1) through a generator of its own, so a seed gives
# the same edits on every box; DIFF_JOBS edits run at once (default 1).
#
#   sh engine-diff.sh <engine>
#
# The last line: "engine-diff: N of N edits print the same bytes (seed S)";
# each edit whose bytes differ is a FAIL line, with its overlay kept.
set -u
cd "$(dirname "$0")" || exit 2
eng=${1:?usage: engine-diff.sh <engine>}
case $eng in /*) ;; *) eng=$PWD/$eng ;; esac
src=${SRC:-../..}
n=${DIFF_N:-500}
seed=${DIFF_SEED:-1}
jobs=${DIFF_JOBS:-1}
for v in "$n" "$seed" "$jobs"; do
	case $v in '' | *[!0-9]*) echo "engine-diff: DIFF_N, DIFF_SEED and DIFF_JOBS are numbers"; exit 2 ;; esac
done
[ -x "$eng" ] || { echo "engine-diff: no engine $eng"; exit 2; }
w=$(mktemp -d "${TMPDIR:-/tmp}/engine-diff.XXXXXX") || exit 2
trap 'rm -rf "$w"' EXIT
export SRC="$src" LC_ALL=C
# the configuration symbols once for every pass, as mutants.sh reads them
if [ -z "${KNOWN:-}" ]; then
	sh known.sh "$src" >"$w/known" && [ -s "$w/known" ] || { echo "engine-diff: known.sh read no symbols"; exit 2; }
	KNOWN=$w/known
fi
export KNOWN

# the statements of the functions the rules name: "file first last depth text"
DUMP=1 "$eng" ./*.rules >"$w/dump" 2>&1
awk '{
	for (i = 2; i <= NF; i++)
		if ($i ~ /^[0-9]+-[0-9]+$/)
			break
	# a function a rule names: "file fn() a-b ..."
	if (i != 3 || $2 !~ /\(\)$/ || $(i + 1) !~ /^d[0-9]+$/)
		next
	split($i, r, "-")
	t = $0
	sub(/^[^]]*\]: /, "", t)
	k = $1 SUBSEP r[1]
	if (k in seen)
		next
	seen[k] = 1
	print $1 "\t" r[1] "\t" r[2] "\t" substr($(i + 1), 2) "\t" t
}' "$w/dump" >"$w/stmts"
[ -s "$w/stmts" ] || { echo "engine-diff: DUMP listed no statement"; exit 2; }

# the edits: "number TAB file TAB op TAB a TAB b TAB c TAB d" (lines a..b, and c..d for swap)
awk -F '\t' -v n="$n" -v seed="$seed" '
	function rnd(m) {	# a generator of its own (awks differ in theirs), exact in a double
		x = (48271 * x) % 2147483647
		return x % m
	}
	{ f[NR] = $1; a[NR] = $2; b[NR] = $3; d[NR] = $4; t[NR] = $5 }
	END {
		x = seed % 2147483646 + 1
		for (i = 1; i <= n; i++) {
			for (try = 0; try < 100; try++) {
				k = rnd(NR) + 1
				op = rnd(3)
				if (op == 0) {
					print i "\t" f[k] "\tdel\t" a[k] "\t" b[k] "\t\t"
					break
				}
				if (op == 1 && k < NR && f[k + 1] == f[k] && d[k + 1] == d[k] && a[k + 1] > b[k]) {
					print i "\t" f[k] "\tswap\t" a[k] "\t" b[k] "\t" a[k + 1] "\t" b[k + 1]
					break
				}
				if (op == 2 && t[k] ~ /\{$/) {
					# the body: to the line before the next statement back at its depth
					for (j = k + 1; j <= NR && f[j] == f[k] && d[j] > d[k]; j++)
						;
					if (j <= NR && f[j] == f[k] && j > k + 1 && a[j] > b[k] + 1) {
						print i "\t" f[k] "\tempty\t" b[k] + 1 "\t" a[j] - 1 "\t\t"
						break
					}
				}
			}
		}
	}' "$w/stmts" >"$w/edits"

# one edit: the overlay, both engines, their bytes
cat >"$w/one.sh" <<'EOF'
set -u
w=$1 eng=$2 line=$3
tab=$(printf '\t')
IFS=$tab read -r i file op a b c d <<END
$line
END
o=$w/o$i
mkdir -p "$o/$(dirname "$file")" || exit 2
awk -v op="$op" -v a="$a" -v b="$b" -v c="$c" -v d="$d" '
	{ l[NR] = $0 }
	END {
		for (i = 1; i <= NR; i++) {
			if (op == "del" && i >= a && i <= b) continue
			if (op == "empty" && i >= a && i <= b) continue
			if (op == "swap" && i >= a && i <= d) {
				if (i == a) {
					for (j = c; j <= d; j++) print l[j]
					for (j = b + 1; j < c; j++) print l[j]
					for (j = a; j <= b; j++) print l[j]
				}
				continue
			}
			print l[i]
		}
	}' "$SRC/$file" >"$o/$file" || exit 2
OVERLAY=$o ONLY=$file awk -f rules.awk ./*.rules >"$o/awk.out" 2>&1
echo "exit $?" >>"$o/awk.out"
OVERLAY=$o ONLY=$file "$eng" ./*.rules >"$o/c.out" 2>&1
echo "exit $?" >>"$o/c.out"
if cmp -s "$o/awk.out" "$o/c.out"; then
	tail -1 "$o/awk.out" | grep -qx "exit 0" && echo "same $i" || echo "same $i fails"
	rm -rf "$o"
else
	echo "FAIL engine-diff: edit $i, $file $op $a-$b${c:+ $c-$d}: the engine does not print what rules.awk prints (overlay kept: $o)"
fi
EOF
tr '\n' '\0' <"$w/edits" | xargs -0 -n 1 -P "$jobs" sh "$w/one.sh" "$w" "$eng" >"$w/results"
same=$(grep -c '^same ' "$w/results")
total=$(wc -l <"$w/edits" | tr -d ' ')
if [ "$same" != "$total" ] || [ "$total" != "$n" ]; then
	grep '^FAIL ' "$w/results"
	[ "$total" = "$n" ] || echo "FAIL engine-diff: $total edits made, not $n"
	trap - EXIT
	echo "engine-diff: $same of $n edits print the same bytes (seed $seed; $total made; work kept in $w)"
	exit 1
fi
echo "engine-diff: $same of $n edits print the same bytes, $(grep -c " fails\$" "$w/results") of them failing a rule (seed $seed)"
