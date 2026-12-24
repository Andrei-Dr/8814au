#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The tool's own tests: rules.awk on the small source in selftest/src, and
# mutants.sh on a small tree of its own, with the answer each must give. A
# pass that stops before its count line (an awk that dies on the way) fails
# here, whatever it printed before.
cd "$(dirname "$0")" || exit 2
fails=0 checks=0
known=$(mktemp) || exit 2
out=$(mktemp) || exit 2
fix=$(mktemp -d) || exit 2
trap 'rm -rf "$known" "$out" "$fix"' EXIT
echo CONFIG_SELFTEST > "$known"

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

# selftest/order.rules: one FAIL line, for the record at line 11, saying its
# first statement is not there; then the count of all three records
SRC=selftest/src KNOWN="$known" awk -f rules.awk selftest/order.rules > "$out" 2>&1
rc=$?
want_fail='FAIL selftest/order.rules:11: an order whose first statement is missing fails: order.c order_first_missing(): no /^first\(\);$/'
expect "order: the pass exited 0 with a failing record" [ "$rc" != 0 ]
expect "order: want exactly the line: $want_fail" [ "$(grep '^FAIL ' "$out")" = "$want_fail" ]
expect "order: the pass does not end with \"source rules: 1 of 3 failed\"" [ "$(tail -n 1 "$out")" = "source rules: 1 of 3 failed" ]
if [ "$show" = 1 ]; then echo "order output:"; sed 's/^/  /' "$out"; show=0; fi

# mutants.sh on selftest/runner (a copy of the runner, the tool and the shared
# verdict ../lib/mutant-verdict.sh in a scratch tree): one mutant the rules catch, one they miss, and one whose
# rules pass dies after its first FAIL line (a stand-in awk ahead in PATH,
# exit 134). The first is killed, the second survives, the third is
# ABORTED with its log kept; the run ends non-zero and says so.
mkdir "$fix/t" "$fix/lib" || exit 2
cp ../lib/mutant-verdict.sh "$fix/lib/" || exit 2
cp mutants.sh rules.awk edit.awk "$fix/t/" || exit 2
cp selftest/runner/runner.rules selftest/runner/runner.mutants "$fix/t/" || exit 2
cp -R selftest/runner/src "$fix/src" || exit 2
printf '#!/bin/sh\necho CONFIG_SELFTEST\n' > "$fix/t/known.sh"
mkdir "$fix/bin" || exit 2
real_awk=$(command -v awk) || exit 2
printf '#!/bin/sh\nif [ -n "${OVERLAY:-}" ] && grep -q abort_here "$OVERLAY/runner.c" 2>/dev/null; then\n\techo "FAIL ./runner.rules:1: stand-in: the pass dies behind its first failure line"\n\texit 134\nfi\nexec "%s" "$@"\n' "$real_awk" > "$fix/bin/awk"
chmod +x "$fix/bin/awk"
PATH="$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=1 sh "$fix/t/mutants.sh" > "$out" 2>&1
rc=$?
expect "runner: the run exited 0 with an aborted mutant" [ "$rc" != 0 ]
expect "runner: no \"killed   selftest-kill\" line with its FAIL line" grep -q '^killed   selftest-kill: the call taken out :: FAIL ./runner.rules:[0-9]*: ' "$out"
expect "runner: no \"SURVIVED selftest-survive\" line" grep -qx 'SURVIVED selftest-survive: a statement the rule does not name changed' "$out"
expect "runner: the dying pass is not ABORTED" grep -q '^ABORTED  selftest-abort: the pass dies behind its failure line (exit 134: the rules pass did not finish; log: ' "$out"
expect "runner: the dying pass is counted as killed" sh -c '! grep -q "^killed   selftest-abort" "$1"' sh "$out"
expect "runner: want the count \"1 of 3 mutants killed, 1 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 3 mutants killed, 1 survived, 1 aborted" ]
log=$(sed -n 's/^ABORTED  selftest-abort: .*(exit 134: the rules pass did not finish; log: \(.*\))$/\1/p' "$out")
expect "runner: the aborted mutant's log is not kept" grep -qs '^FAIL ./runner.rules:1: stand-in' "${log:-/nonexistent}"
if [ "$show" = 1 ]; then echo "runner output:"; sed 's/^/  /' "$out"; show=0; fi

# the report without the logs' places, which differ from run to run
report() {
	sed -e 's/; log: [^)]*)/)/' -e '/^mutant logs: /d' "$1"
}
report "$out" > "$fix/one"

# MUTANT_JOBS: two and three workers give the report of one, line for line
for j in 2 3; do
	PATH="$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=$j sh "$fix/t/mutants.sh" > "$out" 2>&1
	rc=$?
	expect "runner, $j workers: the run exited 0 with an aborted mutant" [ "$rc" != 0 ]
	report "$out" > "$fix/many"
	expect "runner, $j workers: the report is not the one of one worker" cmp -s "$fix/one" "$fix/many"
	if [ "$show" = 1 ]; then echo "runner output, $j workers:"; sed 's/^/  /' "$out"; show=0; fi
done

# lost work fails the run, with every mutant counted: the worker of a mutant
# killed under it (the stand-in awk ends its parent on kill_worker_here); a
# mutant left out of a worker's slice; two workers on one overlay. The last
# two on a copy of the runner with that fault put in.
cp -R "$fix/t" "$fix/t2" || exit 2
printf 'mutant selftest-dies: its worker is killed\nfile runner.c\nperl s/second\\(\\);/kill_worker_here();/\n' > "$fix/t2/kill.mutants"
printf '#!/bin/sh\nif [ -n "${OVERLAY:-}" ] && grep -q kill_worker_here "$OVERLAY/runner.c" 2>/dev/null; then\n\tkill -9 $PPID\n\texit 137\nfi\nexec "%s" "$@"\n' "$fix/bin/awk" > "$fix/bin/awk2"
chmod +x "$fix/bin/awk2"
mkdir "$fix/bin2" && mv "$fix/bin/awk2" "$fix/bin2/awk" || exit 2
for j in 1 2; do
	PATH="$fix/bin2:$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=$j sh "$fix/t2/mutants.sh" > "$out" 2>&1
	rc=$?
	expect "runner, a worker killed ($j workers): the run exited 0" [ "$rc" != 0 ]
	expect "runner, a worker killed ($j workers): no line for the worker" grep -q '^worker 1 ended (exit 137) before mutant 1 (selftest-dies: its worker is killed) had a result$' "$out"
	expect "runner, a worker killed ($j workers): its mutant is not ABORTED" grep -q '^ABORTED  selftest-dies: its worker is killed (no result: its worker ended before it; log: ' "$out"
	expect "runner, a worker killed ($j workers): the others are not judged" grep -q '^killed   selftest-kill: the call taken out :: FAIL ' "$out"
	expect "runner, a worker killed ($j workers): want the count \"1 of 4 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 2 aborted" ]
	if [ "$show" = 1 ]; then echo "runner output, a worker killed ($j workers):"; sed 's/^/  /' "$out"; show=0; fi
done
# a rules pass that never ends (the stand-in sleeps on hang_here): the time
# limit (MV_LIMIT, 3 s here) ends every worker; that mutant is TIMEOUT, new
# workers take the rest, and the run ends non-zero with every mutant counted
cp -R "$fix/t" "$fix/t3" || exit 2
printf 'mutant selftest-hangs: its rules pass never ends\nfile runner.c\nperl s/second\\(\\);/hang_here();/\n' > "$fix/t3/hang.mutants"
mkdir "$fix/bin3" || exit 2
printf '#!/bin/sh\nif [ -n "${OVERLAY:-}" ] && grep -q hang_here "$OVERLAY/runner.c" 2>/dev/null; then\n\tsleep 60\nfi\nexec "%s" "$@"\n' "$fix/bin/awk" > "$fix/bin3/awk"
chmod +x "$fix/bin3/awk"
PATH="$fix/bin3:$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=2 MV_LIMIT=3 sh "$fix/t3/mutants.sh" > "$out" 2>&1
rc=$?
expect "runner, a pass that hangs: the run exited 0" [ "$rc" != 0 ]
expect "runner, a pass that hangs: it is not TIMEOUT" grep -q '^TIMEOUT  selftest-hangs: its rules pass never ends (no result: its worker ended before it when the limit of 3 s ended the run; log: ' "$out"
expect "runner, a pass that hangs: the rest is not judged" grep -q '^killed   selftest-kill: the call taken out :: FAIL ' "$out"
expect "runner, a pass that hangs: want the count \"1 of 4 mutants killed, 1 survived, 1 aborted, 1 timed out\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 1 aborted, 1 timed out" ]
if [ "$show" = 1 ]; then echo "runner output, a pass that hangs:"; sed 's/^/  /' "$out"; show=0; fi

# fault <name> <perl substitution>: $fix/<name>, a copy of the runner with the fault in
fault() {
	cp -R "$fix/t" "$fix/$1" || exit 2
	perl -0pi -e "$2" "$fix/$1/mutants.sh"
	expect "runner, $1: the fault does not apply to mutants.sh" sh -c '! cmp -s "$1" "$2"' sh "$fix/t/mutants.sh" "$fix/$1/mutants.sh"
}
fault dropped 's/NR > after \{/NR > after && NR != 2 {/'
fault shared 's/ov=\$work\/w\$1/ov=\$work\/w1/'
PATH="$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=2 sh "$fix/dropped/mutants.sh" > "$out" 2>&1
rc=$?
expect "runner, dropped: the run exited 0" [ "$rc" != 0 ]
expect "runner, dropped: no line for worker 2" grep -q '^worker 2 ended (exit 0) before mutant 2 (selftest-survive: a statement the rule does not name changed) had a result$' "$out"
expect "runner, dropped: mutant 2 is not ABORTED" grep -q '^ABORTED  selftest-survive: a statement the rule does not name changed (no result: its worker ended before it; log: ' "$out"
expect "runner, dropped: want the count \"1 of 3 mutants killed, 0 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 3 mutants killed, 0 survived, 2 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, dropped:"; sed 's/^/  /' "$out"; show=0; fi
# which of the two takes the overlay first is the system's choice: the other stops
PATH="$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=2 sh "$fix/shared/mutants.sh" > "$out" 2>&1
rc=$?
expect "runner, shared: the run exited 0" [ "$rc" != 0 ]
expect "runner, shared: no line for the worker that stopped" grep -q '^worker [12] ended (exit 2) before mutant [12] (selftest-[a-z]*: .*) had a result$' "$out"
expect "runner, shared: want a count of 3 mutants" sh -c 'tail -n 1 "$1" | grep -q "^[0-9] of 3 mutants killed, "' sh "$out"
if [ "$show" = 1 ]; then echo "runner output, shared:"; sed 's/^/  /' "$out"; show=0; fi

if [ "$fails" != 0 ]; then
	echo "rules.awk selftest: $fails of $checks checks failed"
	exit 1
fi
echo "rules.awk selftest: $checks of $checks checks passed"
