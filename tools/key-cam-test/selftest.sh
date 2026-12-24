#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The runner's own tests: mutants.sh with a list of its own in place of the
# real one (between "# the list" and "# the end of the list"), on a small tree
# of its own, with the answer each run must give. The tree's "make check" is
# a stand-in (main.c here is a shell script: the runner copies main.c into
# each scratch copy): it fails with a FAIL line when second() is gone, fails
# to build on "nobuild", and passes on anything else. A run that stops before
# its count line (one that dies on the way) fails here, whatever it printed
# before.
set -u
cd "$(dirname "$0")" || exit 2
fails=0 checks=0
fix=$(mktemp -d) || exit 2
trap 'rm -rf "$fix"' EXIT
out=$fix/out

# expect <what> <test command...>: one check
expect() {
	what=$1; shift
	checks=$((checks + 1))
	if ! "$@"; then
		echo "FAIL selftest: $what"
		fails=$((fails + 1))
		show=1
	fi
}
show=0

# the tree: the five directories the runner copies, one file with three calls
for d in core hal os_dep platform include; do
	mkdir -p "$fix/drv/$d" || exit 2
done
printf 'first();\nsecond();\nthird();\n' > "$fix/drv/core/a.c" || exit 2

# runner <name>: $fix/<name>/t/mutants.sh, the runner with the list read from
# stdin, beside the shared verdict and the stand-in tool's files
runner() {
	mkdir -p "$fix/$1/t" "$fix/$1/lib" || exit 2
	cp ../lib/mutant-verdict.sh "$fix/$1/lib/" || exit 2
	cat > "$fix/$1.list" || exit 2
	awk -v list="$fix/$1.list" '
		$0 ~ /^# the list / { print; while ((getline l < list) > 0) print l; skip = 1; b++; next }
		$0 == "# the end of the list" { skip = 0; e++ }
		!skip { print }
		END { exit !(b == 1 && e == 1) }' mutants.sh > "$fix/$1/t/mutants.sh" || {
		echo "selftest: mutants.sh holds no list between \"# the list\" and \"# the end of the list\""
		exit 2
	}
	for f in cam_shim.h mi_test.c mi_shim.h wep_sites.awk cam_writers.awk; do
		: > "$fix/$1/t/$f" || exit 2
	done
	printf 'check:\n\t@sh ./main.c\n' > "$fix/$1/t/Makefile" || exit 2
	cat > "$fix/$1/t/main.c" <<'EOF' || exit 2
src=../src/core/a.c
case $(cat "$src") in
*nobuild*)
	echo "a.c:1:9: error: expected ';' before 'nobuild'"
	exit 2 ;;
esac
grep -qx 'second();' "$src" || { echo "FAIL main.c:2: second() is not called"; exit 1; }
exit 0
EOF
}

# run <name> <jobs> [<VAR=value>...]: the runner <name>, its output in $out
run() {
	t=$1 j=$2
	shift 2
	env DRV="$fix/drv" MUTANT_JOBS="$j" "$@" sh "$fix/$t/t/mutants.sh" > "$out" 2>&1
}
tree() { (cd "$1" && find . -type f -exec cksum {} + | LC_ALL=C sort); }

# one mutant killed, one that survives, one whose pattern matches nothing,
# one that does not build: each its verdict, in the order of the list
runner t <<'EOF'
mutant "selftest-kill: second() taken out" core/a.c 's/second\(\);\n//'
mutant "selftest-survive: third() changed" core/a.c 's/third\(\);/third(1);/'
mutant "selftest-stale: a pattern that matches nothing" core/a.c 's/fourth\(\);//'
mutant "selftest-nobuild: the file does not build" core/a.c 's/first\(\);/first() nobuild;/'
EOF
tree "$fix/drv" > "$fix/drv.before"
run t 1
rc=$?
expect "runner: the tree is not as it was before the run" sh -c '[ "$(cd "$1" && find . -type f -exec cksum {} + | LC_ALL=C sort)" = "$(cat "$2")" ]' sh "$fix/drv" "$fix/drv.before"
expect "runner: the run exited 0 with a survivor and two aborted mutants" [ "$rc" != 0 ]
expect "runner: the verdicts are not, in the order of the list, killed, SURVIVED, ABORTED, ABORTED" \
	sh -c '[ "$(grep -E "^(killed|SURVIVED|ABORTED|TIMEOUT) " "$1" | cut -c1-8 | tr -d " " | tr "\n" " ")" = "killed SURVIVED ABORTED ABORTED " ]' sh "$out"
expect "runner: no \"killed   selftest-kill\" line with its FAIL line" grep -qx 'killed   selftest-kill: second() taken out :: FAIL main.c:2: second() is not called' "$out"
expect "runner: no \"SURVIVED selftest-survive\" line" grep -qx 'SURVIVED selftest-survive: third() changed' "$out"
expect "runner: the pattern that matches nothing is not ABORTED as STALE" grep -q '^ABORTED  selftest-stale: a pattern that matches nothing (STALE: the pattern does not match core/a.c; log: ' "$out"
expect "runner: the mutant that does not build is not ABORTED" grep -q '^ABORTED  selftest-nobuild: the file does not build (exit 2, no failure line; log: ' "$out"
expect "runner: want the count \"1 of 4 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 2 aborted" ]
if [ "$show" = 1 ]; then echo "runner output:"; sed 's/^/  /' "$out"; show=0; fi

# MUTANT_ONLY by the name an ABORTED line gives: that mutant alone again
run t 1 MUTANT_ONLY="selftest-stale: a pattern that matches nothing"
rc=$?
expect "runner, the stale mutant alone: the run exited 0" [ "$rc" != 0 ]
expect "runner, the stale mutant alone: other mutants ran" sh -c '[ "$(grep -cE "^(killed|SURVIVED|ABORTED|TIMEOUT) " "$1")" = 1 ] && grep -q "^ABORTED  selftest-stale: " "$1"' sh "$out"
expect "runner, the stale mutant alone: want the count \"0 of 1 mutants killed, 0 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "0 of 1 mutants killed, 0 survived, 1 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, the stale mutant alone:"; sed 's/^/  /' "$out"; show=0; fi

if [ "$fails" != 0 ]; then
	echo "mutants.sh selftest: $fails of $checks checks failed"
	exit 1
fi
echo "mutants.sh selftest: $checks of $checks checks passed"
