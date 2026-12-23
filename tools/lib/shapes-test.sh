#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The failure-line shapes (MV_FAIL) of the runners against lines their
# harnesses print, or might print, as written in shapes.txt:
#   <tool><TAB>kill<TAB><line>   the shape must take the line (a failure line)
#   <tool><TAB>none<TAB><line>   the shape must not take it (a passing line, a
#                                count line, a cut-out not found, a clock that
#                                names no case, a compiler error that is no check)
# and every runner's shape against the lines a build or a make prints when it
# fails (a failed build is ABORTED, never a kill). A shape is the runner's own
# MV_FAIL= lines at the start of a line, read as the runner sets it; a runner
# that builds its shape from other variables (per mutant) is listed, not read.
cd "$(dirname "$0")" || exit 2
fails=0 n=0 runners=0 skipped=

# the shape of a runner, or nothing when it is built from other variables
shape() {
	f=../$1/mutants.sh
	[ -f "$f" ] || { echo "no runner $1" >&2; return 1; }
	lines=$(grep -E '^MV_FAIL=' "$f")
	if printf '%s\n' "$lines" | sed 's/\$MV_FAIL//g' | grep -Eq '\$[A-Za-z_{(]'; then
		return 2
	fi
	(MV_FAIL=; eval "$lines"; printf '%s' "$MV_FAIL")
}

# judge <tool> <kill|none> <line> <shape>
judge() {
	n=$((n + 1))
	if printf '%s\n' "$3" | LC_ALL=C grep -a -q -E -- "$4"; then got=kill; else got=none; fi
	if [ "$got" != "$2" ]; then
		echo "FAIL shapes: $1 takes as $got, wants $2: $3"
		fails=$((fails + 1))
	fi
}

tab=$(printf '\t')
while IFS="$tab" read -r tool want line; do
	case $tool in ''|'#'*) continue ;; esac
	s=$(shape "$tool"); rc=$?
	[ "$rc" = 0 ] || { echo "FAIL shapes: no shape read for $tool"; fails=$((fails + 1)); continue; }
	judge "$tool" "$want" "$line" "$s"
done < shapes.txt

# what a failed build or make prints, for every runner
for f in ../*/mutants.sh; do
	t=${f#../}; t=${t%/mutants.sh}
	s=$(shape "$t"); rc=$?
	if [ "$rc" = 2 ]; then
		skipped="$skipped $t"
		continue
	fi
	if [ "$rc" != 0 ] || [ -z "$s" ]; then
		echo "FAIL shapes: no shape read for $t"; fails=$((fails + 1))
		continue
	fi
	runners=$((runners + 1))
	while IFS= read -r line; do
		judge "$t" none "$line" "$s"
	done <<'EOF'
main.c:12:5: error: expected ';' after expression
main.c:12:5: warning: unused variable 'x' [-Wunused-variable]
./extract.h:10:12: error: unused variable 'len' [-Werror,-Wunused-variable]
In file included from main.c:43:
1 error generated.
cc1: all warnings being treated as errors
collect2: error: ld returned 1 exit status
Undefined symbols for architecture arm64:
make: *** [Makefile:12: check] Error 1
make[1]: *** [check] Error 2
EOF
done
# every runner is read or named
all=$(ls ../*/mutants.sh | wc -l)
nskip=$(echo $skipped | wc -w)
if [ $((runners + nskip)) -ne "$all" ]; then
	echo "FAIL shapes: $runners runners read and $nskip named, of $all"; fails=$((fails + 1))
fi
echo "shapes: $((n - fails)) of $n lines judged as written, $runners runners against a failed build;${skipped:+ shape built per mutant, not read:$skipped}"
[ "$fails" -eq 0 ]
