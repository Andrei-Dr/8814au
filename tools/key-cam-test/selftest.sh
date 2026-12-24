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

# runner <name>: $fix/runners/<name>/t/mutants.sh, the runner with the list read from
# stdin, beside the shared verdict and the stand-in tool's files
runner() {
	mkdir -p "$fix/runners/$1/t" "$fix/runners/$1/lib" || exit 2
	cp ../lib/mutant-verdict.sh "$fix/runners/$1/lib/" || exit 2
	cat > "$fix/$1.list" || exit 2
	awk -v list="$fix/$1.list" '
		$0 ~ /^# the list / { print; while ((getline l < list) > 0) print l; skip = 1; b++; next }
		$0 == "# the end of the list" { skip = 0; e++ }
		!skip { print }
		END { exit !(b == 1 && e == 1) }' mutants.sh > "$fix/runners/$1/t/mutants.sh" || {
		echo "selftest: mutants.sh holds no list between \"# the list\" and \"# the end of the list\""
		exit 2
	}
	for f in cam_shim.h mi_test.c mi_shim.h wep_sites.awk cam_writers.awk; do
		: > "$fix/runners/$1/t/$f" || exit 2
	done
	printf 'check:\n\t@sh ./main.c\n' > "$fix/runners/$1/t/Makefile" || exit 2
	cat > "$fix/runners/$1/t/main.c" <<'EOF' || exit 2
src=../src/core/a.c
case $(cat "$src") in
*nobuild*)
	echo "a.c:1:9: error: expected ';' before 'nobuild'"
	exit 2 ;;
*hang*)
	: > "$HANGS/$$"
	sleep 30
	exit 0 ;;
*once*)
	# the first pass waits to be ended, the next goes on
	[ -e "$ONCE" ] || { : > "$ONCE"; sleep 30; } ;;
*meet*)
	# each pass waits (5 s at most) until three have begun
	: > "$MEET/$$"
	t=0
	while [ "$(ls "$MEET" | wc -l)" -lt 3 ] && [ "$t" -lt 50 ]; do
		sleep 0.1
		t=$((t + 1))
	done
	echo "FAIL main.c:3: $(ls "$MEET" | wc -l | tr -d ' ') passes at once"
	exit 1 ;;
esac
grep -qx 'second();' "$src" || { echo "FAIL main.c:2: second() is not called"; exit 1; }
exit 0
EOF
}
mkdir "$fix/met" "$fix/bin" "$fix/hung" || exit 2
# a stand-in perl ahead in PATH kills the pass it runs under on kill_here,
# as an out-of-memory kill would
real_perl=$(command -v perl) || exit 2
printf '#!/bin/sh\ncase $3 in\n*kill_here*) kill -KILL $PPID; exit 1 ;;\nesac\nexec "%s" "$@"\n' "$real_perl" > "$fix/bin/perl" || exit 2
chmod +x "$fix/bin/perl" || exit 2

# run <name> <jobs> [<VAR=value>...]: the runner <name>, its output in $out
run() {
	t=$1 j=$2
	shift 2
	env DRV="$fix/drv" MEET="$fix/met" ONCE="$fix/once" HANGS="$fix/hung" MUTANT_JOBS="$j" "$@" sh "$fix/runners/$t/t/mutants.sh" > "$out" 2>&1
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
cp "$out" "$fix/first" || exit 2

# MUTANT_ONLY by the name an ABORTED line gives: that mutant alone again
run t 1 MUTANT_ONLY="selftest-stale: a pattern that matches nothing"
rc=$?
expect "runner, the stale mutant alone: the run exited 0" [ "$rc" != 0 ]
expect "runner, the stale mutant alone: other mutants ran" sh -c '[ "$(grep -cE "^(killed|SURVIVED|ABORTED|TIMEOUT) " "$1")" = 1 ] && grep -q "^ABORTED  selftest-stale: " "$1"' sh "$out"
expect "runner, the stale mutant alone: want the count \"0 of 1 mutants killed, 0 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "0 of 1 mutants killed, 0 survived, 1 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, the stale mutant alone:"; sed 's/^/  /' "$out"; show=0; fi

# the report without the logs' places, which differ from run to run
report() {
	sed -e 's/; log: [^)]*)/)/' -e '/^mutant logs: /d' "$1"
}
report "$fix/first" > "$fix/one"

# MUTANT_JOBS: two and three passes at once give the report of one, line for line
for j in 2 3; do
	run t $j
	rc=$?
	expect "runner, $j at once: the run exited 0 with a survivor and two aborted mutants" [ "$rc" != 0 ]
	report "$out" > "$fix/many"
	expect "runner, $j at once: the report is not the one of one pass at a time" cmp -s "$fix/one" "$fix/many"
	if [ "$show" = 1 ]; then echo "runner output, $j at once:"; sed 's/^/  /' "$out"; show=0; fi
done

# MUTANT_JOBS=3: three passes run at once (each waits for the other two)
runner meet <<'EOF'
mutant "selftest-meet-1: the first of three" core/a.c 's/second\(\);/meet(1);/'
mutant "selftest-meet-2: the second of three" core/a.c 's/second\(\);/meet(2);/'
mutant "selftest-meet-3: the third of three" core/a.c 's/second\(\);/meet(3);/'
EOF
run meet 3
rc=$?
expect "runner, three at once: the run did not exit 0" [ "$rc" = 0 ]
for k in 1 2 3; do
	expect "runner, three at once: pass $k did not run beside the other two" grep -q "^killed   selftest-meet-$k: .* :: FAIL main.c:3: 3 passes at once\$" "$out"
done
expect "runner, three at once: want the count \"3 of 3 mutants killed, 0 survived, 0 aborted\"" [ "$(tail -n 1 "$out")" = "3 of 3 mutants killed, 0 survived, 0 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, three at once:"; sed 's/^/  /' "$out"; show=0; fi

# a pass killed from outside (the stand-in perl kills it): that mutant alone
# is ABORTED by its name, every other one judged
runner dies <<'EOF'
mutant "selftest-dies: its pass is killed" core/a.c 's/second\(\);/kill_here();/'
mutant "selftest-kill: second() taken out" core/a.c 's/second\(\);\n//'
mutant "selftest-survive: third() changed" core/a.c 's/third\(\);/third(1);/'
EOF
for j in 1 2; do
	run dies $j PATH="$fix/bin:$PATH"
	rc=$?
	expect "runner, a pass killed, $j at once: the run exited 0" [ "$rc" != 0 ]
	expect "runner, a pass killed, $j at once: it is not ABORTED with no result" grep -q '^ABORTED  selftest-dies: its pass is killed (no result: its pass ended with exit 137; log: ' "$out"
	expect "runner, a pass killed, $j at once: the next mutants are not judged" sh -c 'grep -qx "killed   selftest-kill: second() taken out :: FAIL main.c:2: second() is not called" "$1" && grep -qx "SURVIVED selftest-survive: third() changed" "$1"' sh "$out"
	expect "runner, a pass killed, $j at once: want the count \"1 of 3 mutants killed, 1 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 3 mutants killed, 1 survived, 1 aborted" ]
	if [ "$show" = 1 ]; then echo "runner output, a pass killed, $j at once:"; sed 's/^/  /' "$out"; show=0; fi
done

# a pass that never ends: the time limit (MV_LIMIT, 3 s here) ends it and the
# pass beside it; that one runs again (its second pass goes on), so only the
# one that hangs is TIMEOUT, and every mutant is counted
runner hangs <<'EOF'
mutant "selftest-hangs: its pass never ends" core/a.c 's/first\(\);/hang();/'
mutant "selftest-once: its first pass is ended beside the one that hangs" core/a.c 's/second\(\);/once();/'
mutant "selftest-kill: second() taken out" core/a.c 's/second\(\);\n//'
EOF
run hangs 2 MV_LIMIT=3
rc=$?
expect "runner, a pass that hangs: the run exited 0" [ "$rc" != 0 ]
expect "runner, a pass that hangs: it is not TIMEOUT" grep -q '^TIMEOUT  selftest-hangs: its pass never ends (no failure line when the limit of 3 s ended the run; log: ' "$out"
expect "runner, a pass that hangs: the pass beside it did not begin before the limit" [ -e "$fix/once" ]
expect "runner, a pass that hangs: the pass ended beside it is not judged on its next pass" grep -qx 'killed   selftest-once: its first pass is ended beside the one that hangs :: FAIL main.c:2: second() is not called' "$out"
expect "runner, a pass that hangs: the mutant after them is not judged" grep -qx 'killed   selftest-kill: second() taken out :: FAIL main.c:2: second() is not called' "$out"
expect "runner, a pass that hangs: want the count \"2 of 3 mutants killed, 0 survived, 0 aborted, 1 timed out\"" [ "$(tail -n 1 "$out")" = "2 of 3 mutants killed, 0 survived, 0 aborted, 1 timed out" ]
if [ "$show" = 1 ]; then echo "runner output, a pass that hangs:"; sed 's/^/  /' "$out"; show=0; fi

# TERM to the runner: every pass it runs ends with it (no process of theirs
# is left), and it exits 130
runner term <<'EOF'
mutant "selftest-term-1: the first of two that hang" core/a.c 's/first\(\);/hang(1);/'
mutant "selftest-term-2: the second of two that hang" core/a.c 's/first\(\);/hang(2);/'
EOF
for f in "$fix/hung"/*; do
	[ -e "$f" ] && rm -f "$f"
done
# not through run(): $! is then env's pid, which env hands to the runner
env DRV="$fix/drv" HANGS="$fix/hung" MUTANT_JOBS=2 sh "$fix/runners/term/t/mutants.sh" > "$out" 2>&1 &
rp=$!
k=0
while [ "$(ls "$fix/hung" | wc -l)" -lt 2 ] && [ "$k" -lt 100 ]; do
	sleep 0.1
	k=$((k + 1))
done
expect "runner, TERM: the two passes did not begin" [ "$(ls "$fix/hung" | wc -l)" -eq 2 ]
kill -s TERM "$rp"
wait "$rp"
rc=$?
expect "runner, TERM: the run did not exit 130 (exit $rc)" [ "$rc" = 130 ]
left=
for f in "$fix/hung"/*; do
	[ -e "$f" ] || continue
	kill -0 "${f##*/}" 2>/dev/null && left="$left ${f##*/}"
done
expect "runner, TERM: a pass is still running:$left" [ -z "$left" ]
[ -z "$left" ] || kill -s KILL $left 2>/dev/null
if [ "$show" = 1 ]; then echo "runner output, TERM:"; sed 's/^/  /' "$out"; show=0; fi

# MUTANT_JOBS that is not a positive number is refused before anything runs
for bad in 0 01 x; do
	run t "$bad"
	rc=$?
	expect "MUTANT_JOBS=$bad: not refused with exit 2" [ "$rc" = 2 ]
	expect "MUTANT_JOBS=$bad: no line for it" grep -qx "MUTANT_JOBS is not a positive number: $bad" "$out"
done

# no run leaves a scratch directory beside the runner (its logs only)
for t in t meet dies hangs term; do
	expect "$t: a scratch directory is left beside the runner" sh -c '
		cd "$1" && for d in mutant.*; do [ -e "$d" ] || continue; case $d in mutant.logs.*) ;; *) exit 1 ;; esac; done' sh "$fix/runners/$t/t"
done

if [ "$fails" != 0 ]; then
	echo "mutants.sh selftest: $fails of $checks checks failed"
	exit 1
fi
echo "mutants.sh selftest: $checks of $checks checks passed"
