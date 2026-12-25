#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The tool's own tests: rules.awk and the engine (rules-engine, which make
# builds first) on the small source in selftest/src, and mutants.sh on a small
# tree of its own, with the answer each must give. A pass that stops before
# its count line (one that dies on the way) fails here, whatever it printed
# before.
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
		printf 'FAIL selftest: %s\n' "$what"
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

# the same record through the engine: the same FAIL line, count and exit
engine=$PWD/rules-engine
[ -x "$engine" ] || { echo "no $engine (make rules-engine builds it)"; exit 2; }
SRC=selftest/src KNOWN="$known" "$engine" selftest/order.rules > "$out" 2>&1
rc=$?
expect "order, engine: the pass exited 0 with a failing record" [ "$rc" = 1 ]
expect "order, engine: want exactly the line: $want_fail" [ "$(grep '^FAIL ' "$out")" = "$want_fail" ]
expect "order, engine: the pass does not end with \"source rules: 1 of 3 failed\"" [ "$(tail -n 1 "$out")" = "source rules: 1 of 3 failed" ]
if [ "$show" = 1 ]; then echo "order output, engine:"; sed 's/^/  /' "$out"; show=0; fi

# a check holding an escape awk reads as a backspace or a plain character,
# where other dialects read an operator: refused at once with its file and
# line, by rules.awk and the engine alike; a doubled backslash before the
# letter is no such escape
esc=$fix/esc.rules
for e in b B d D s S w W y '<' '>'; do
	printf 'rule a check with an escape of its own is refused\nin order.c order_holds\nnever first\\%s\n' "$e" > "$esc"
	if [ "$e" = b ]; then what='a backspace'; else what="a plain \"$e\""; fi
	want="$esc:3: the check holds \\$e, which awk reads as $what where other dialects read an operator"
	SRC=selftest/src KNOWN="$known" awk -f rules.awk "$esc" > "$out" 2>&1
	rc=$?
	SRC=selftest/src KNOWN="$known" "$engine" "$esc" > "$out.c" 2>&1
	rc_c=$?
	expect "escape \\$e: the pass exited $rc, not 1" [ "$rc" = 1 ]
	expect "escape \\$e: want the line: $want" [ "$(head -n 1 "$out")" = "$want" ]
	expect "escape \\$e: the pass does not end with \"source rules: 2 of 2 failed\"" [ "$(tail -n 1 "$out")" = "source rules: 2 of 2 failed" ]
	expect "escape \\$e: the engine does not print and exit as rules.awk" sh -c '[ "$1" = "$2" ] && cmp -s "$3" "$3.c"' sh "$rc" "$rc_c" "$out"
	if [ "$show" = 1 ]; then echo "escape \\$e output:"; sed 's/^/  /' "$out" "$out.c"; show=0; fi
done
printf 'rule a doubled backslash before the letter is no escape\nin order.c order_holds\nnever first\\\\b\n' > "$esc"
SRC=selftest/src KNOWN="$known" awk -f rules.awk "$esc" > "$out" 2>&1
rc=$?
SRC=selftest/src KNOWN="$known" "$engine" "$esc" > "$out.c" 2>&1
rc_c=$?
expect "escape: a doubled backslash and b is refused" sh -c '[ "$1" = 0 ] && [ "$(tail -n 1 "$2")" = "source rules: 1 of 1 held" ]' sh "$rc" "$out"
expect "escape, a doubled backslash: the engine does not print and exit as rules.awk" sh -c '[ "$1" = "$2" ] && cmp -s "$3" "$3.c"' sh "$rc" "$rc_c" "$out"
rm -f "$out.c"

# a pattern the engine's translation refuses ends its pass at once (exit 2),
# naming the pattern
printf 'rule a backward range is refused\nin order.c order_holds\nneed first[z-a]\n' > "$esc"
SRC=selftest/src KNOWN="$known" "$engine" "$esc" > "$out" 2>&1
rc=$?
expect "a refused pattern: the engine exited $rc, not 2" [ "$rc" = 2 ]
expect "a refused pattern: want the line: rules: a range whose end comes before its start in /first[z-a]/" \
	grep -qx 'rules: a range whose end comes before its start in /first\[z-a\]/' "$out"
if [ "$show" = 1 ]; then echo "refused pattern output, engine:"; sed 's/^/  /' "$out"; show=0; fi

# selftest/parse.rules: the corners of the parse (selftest/src/parse.c, and
# nonl.c, whose last line has no newline), of the build's symbols and of the
# shipped kernels' versions: rules.awk and the engine both print
# selftest/parse.expected and exit 1
mkdir "$fix/psrc" && cp selftest/src/parse.c "$fix/psrc/" || exit 2
printf 'int nonl_a;\nint nonl_b;' > "$fix/psrc/nonl.c"
printf 'CONFIG_SELFTEST\nCONFIG_SELFTEST2\nCONFIG_SELFTEST_K@6.12\n' > "$fix/pknown"
for e in rules.awk engine; do
	if [ "$e" = rules.awk ]; then
		SRC="$fix/psrc" KNOWN="$fix/pknown" KERNELS="6.1.0 6.12.0" awk -f rules.awk selftest/parse.rules > "$out" 2>&1
	else
		SRC="$fix/psrc" KNOWN="$fix/pknown" KERNELS="6.1.0 6.12.0" "$engine" selftest/parse.rules > "$out" 2>&1
	fi
	rc=$?
	expect "parse, $e: the pass exited $rc, not 1" [ "$rc" = 1 ]
	expect "parse, $e: the output is not selftest/parse.expected" cmp -s selftest/parse.expected "$out"
	if [ "$show" = 1 ]; then echo "parse output, $e:"; diff -u selftest/parse.expected "$out" | sed 's/^/  /'; show=0; fi
done

# mutants.sh on selftest/runner (a copy of the runner, the engine and the
# shared verdict ../lib/mutant-verdict.sh in a scratch tree): one mutant the
# rules catch, one they miss, and one whose pass dies. The engine runs perl
# for a record by hand; a stand-in perl ahead in PATH aborts the worker it
# runs under on abort_here (signal 6, as a crash of the engine's own would;
# the other words it acts on are named where a test below uses them).
# The first is killed, the second survives, the third is ABORTED; the run
# ends non-zero and says so.
mkdir "$fix/t" "$fix/lib" "$fix/bin" || exit 2
cp ../lib/mutant-verdict.sh "$fix/lib/" || exit 2
cp mutants.sh "$fix/t/" && cp "$engine" "$fix/t/rules-engine" || exit 2
cp selftest/runner/runner.rules selftest/runner/runner.mutants "$fix/t/" || exit 2
cp -R selftest/runner/src "$fix/src" || exit 2
printf '#!/bin/sh\necho CONFIG_SELFTEST\n' > "$fix/t/known.sh"
real_perl=$(command -v perl) || exit 2
printf '#!/bin/sh\ncase $3 in\n*abort_here*) kill -ABRT $PPID; exit 1 ;;\n*kill_worker_here*) kill -KILL $PPID; exit 1 ;;\n*term_worker_here*) kill -TERM $PPID; exit 1 ;;\n*kill_engine_here*) kill -KILL $(ps -o ppid= -p $PPID) $PPID; exit 1 ;;\n*hang_here*) sleep 60 ;;\n*exit_here*) rm -f "$4"; exit 1 ;;\n*cut_row_here*) k=${4#"$MUTANT_WORK"/w}; printf "1\\tcut" >> "$MUTANT_WORK/rows.${k%%%%/*}"; kill -ABRT $PPID; exit 1 ;;\nesac\nexec "%s" "$@"\n' "$real_perl" > "$fix/bin/perl"
chmod +x "$fix/bin/perl"
run() {
	t=$1 j=$2
	shift 2
	env PATH="$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- MUTANT_JOBS=$j "$@" sh "$fix/$t/mutants.sh" > "$out" 2>&1
}
# files the runner did not make, in SRC's root and beside the runner (one
# named as its scratch directory is): the run leaves them, and SRC, as they were
for f in "$fix/src/check.log" "$fix/src/mut-1.log" "$fix/t/mut-1.log" "$fix/t/mutant.mine"; do
	echo "not the runner's" > "$f" || exit 2
done
tree() { (cd "$1" && find . -type f -exec cksum {} + | LC_ALL=C sort); }
tree "$fix/src" > "$fix/src.before"
run t 1
rc=$?
# the engine and its workers end without a sanitizer's report (a leak at its
# exit included, where the build has LeakSanitizer)
expect "runner: a sanitizer's report in the run" sh -c '! grep -q "Sanitizer" "$1"' sh "$out"
expect "runner: a file it did not make is gone or changed" sh -c '
	for f; do [ "$(cat "$f" 2>/dev/null)" = "not the runner'"'"'s" ] || exit 1; done' sh \
	"$fix/src/check.log" "$fix/src/mut-1.log" "$fix/t/mut-1.log" "$fix/t/mutant.mine"
expect "runner: SRC is not as it was before the run" sh -c '[ "$(cd "$1" && find . -type f -exec cksum {} + | LC_ALL=C sort)" = "$(cat "$2")" ]' sh "$fix/src" "$fix/src.before"
expect "runner: a scratch directory of its own is left beside it (other than its logs)" sh -c '
	cd "$1" && for d in mutant.*; do case $d in mutant.mine | mutant.logs.*) ;; *) exit 1 ;; esac; done' sh "$fix/t"
rm -f "$fix/src/check.log" "$fix/src/mut-1.log" "$fix/t/mut-1.log" "$fix/t/mutant.mine" "$fix/src.before"
expect "runner: the run exited 0 with an aborted mutant" [ "$rc" != 0 ]
expect "runner: no \"killed   selftest-kill\" line with its FAIL line" grep -q '^killed   selftest-kill: the call taken out :: FAIL ./runner.rules:[0-9]*: ' "$out"
expect "runner: no \"SURVIVED selftest-survive\" line" grep -qx 'SURVIVED selftest-survive: a statement the rule does not name changed' "$out"
expect "runner: the dying pass is not ABORTED" grep -q '^ABORTED  selftest-abort: the pass dies behind its failure line (signal 6: the rules pass did not finish; log: ' "$out"
expect "runner: no line for the worker that died" grep -qx 'worker 1 ended (signal 6) on mutant 3 (selftest-abort: the pass dies behind its failure line)' "$out"
expect "runner: want the count \"1 of 3 mutants killed, 1 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 3 mutants killed, 1 survived, 1 aborted" ]
log=$(sed -n 's/^ABORTED  selftest-abort: .*(signal 6: the rules pass did not finish; log: \(.*\))$/\1/p' "$out")
expect "runner: the aborted mutant's log is not kept with its pass's log" sh -c '
	[ "$(sed -n 1,2p "$1")" = "mutant selftest-abort: the pass dies behind its failure line
aborted: signal 6: the rules pass did not finish" ] && grep -qx "== t.log" "$1"' sh "${log:-/nonexistent}"
if [ "$show" = 1 ]; then echo "runner output:"; sed 's/^/  /' "$out"; show=0; fi
cp "$out" "$fix/first"

# MUTANT_ONLY by the name an ABORTED line gives: that mutant alone again
run t 1 MUTANT_ONLY="selftest-abort: the pass dies behind its failure line"
rc=$?
expect "runner, the aborted mutant alone: the run exited 0" [ "$rc" != 0 ]
expect "runner, the aborted mutant alone: other mutants ran" sh -c '[ "$(grep -cE "^(killed|SURVIVED|ABORTED|TIMEOUT|STALE) " "$1")" = 1 ] && grep -q "^ABORTED  selftest-abort: " "$1"' sh "$out"
expect "runner, the aborted mutant alone: want the count \"0 of 1 mutants killed, 0 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "0 of 1 mutants killed, 0 survived, 1 aborted" ]
cp "$fix/first" "$out"

# the report without the logs' places and the workers' numbers, which differ
# from run to run
report() {
	sed -e 's/; log: [^)]*)/)/' -e '/^mutant logs: /d' -e '/^worker [0-9]* ended /d' "$1"
}
report "$out" > "$fix/one"

# MUTANT_JOBS: two and three workers give the report of one, line for line
for j in 2 3; do
	run t $j
	rc=$?
	expect "runner, $j workers: the run exited 0 with an aborted mutant" [ "$rc" != 0 ]
	report "$out" > "$fix/many"
	expect "runner, $j workers: the report is not the one of one worker" cmp -s "$fix/one" "$fix/many"
	if [ "$show" = 1 ]; then echo "runner output, $j workers:"; sed 's/^/  /' "$out"; show=0; fi
done

# copy <name> <file> <record>: $fix/<name>, the runner's tree with one more
# file of records
copy() {
	cp -R "$fix/t" "$fix/$1" || exit 2
	printf "$3" > "$fix/$1/$2"
}

# a worker that crashes first: its mutant is ABORTED and a new worker takes
# the rest of its slice
copy t4 a.mutants 'mutant selftest-crash: its worker crashes first\nfile runner.c\nperl s/second\\(\\);/abort_here();/\n'
run t4 1
rc=$?
expect "runner, a crash first: the run exited 0" [ "$rc" != 0 ]
expect "runner, a crash first: it is not ABORTED" grep -q '^ABORTED  selftest-crash: its worker crashes first (signal 6: the rules pass did not finish; log: ' "$out"
expect "runner, a crash first: the rest of its slice is not judged" grep -q '^killed   selftest-kill: the call taken out :: FAIL ' "$out"
expect "runner, a crash first: want the count \"1 of 4 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 2 aborted" ]
expect "runner, a crash first: no line for the engine's exit 1 (a worker that ended)" grep -qx 'the engine ended with exit 1' "$out"
if [ "$show" = 1 ]; then echo "runner output, a crash first:"; sed 's/^/  /' "$out"; show=0; fi

# a worker killed from outside (an out-of-memory kill): no new worker; its
# mutant and the rest of its slice are ABORTED, every mutant counted
copy t2 kill.mutants 'mutant selftest-dies: its worker is killed\nfile runner.c\nperl s/second\\(\\);/kill_worker_here();/\n'
run t2 2
rc=$?
expect "runner, a worker killed: the run exited 0" [ "$rc" != 0 ]
expect "runner, a worker killed: no line for the worker" grep -qx 'worker 1 ended (signal 9) on mutant 1 (selftest-dies: its worker is killed)' "$out"
expect "runner, a worker killed: its mutant is not ABORTED" grep -q '^ABORTED  selftest-dies: its worker is killed (no result: its run ended before it; log: ' "$out"
expect "runner, a worker killed: the rest of its slice is not ABORTED" grep -q '^ABORTED  selftest-survive: a statement the rule does not name changed (no result: its run ended before it; log: ' "$out"
expect "runner, a worker killed: the other worker's mutants are not judged" grep -q '^killed   selftest-kill: the call taken out :: FAIL ' "$out"
expect "runner, a worker killed: want the count \"1 of 4 mutants killed, 0 survived, 3 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 0 survived, 3 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, a worker killed:"; sed 's/^/  /' "$out"; show=0; fi

# a worker ended by a TERM from outside (as the time limit sends): no new
# worker either, its mutant and the rest of its slice are ABORTED
copy t12 kterm.mutants 'mutant selftest-term: its worker gets a TERM\nfile runner.c\nperl s/second\\(\\);/term_worker_here();/\n'
run t12 2
rc=$?
expect "runner, a worker ended by TERM: the run exited 0" [ "$rc" != 0 ]
expect "runner, a worker ended by TERM: no line for the worker" grep -qx 'worker 1 ended (signal 15) on mutant 1 (selftest-term: its worker gets a TERM)' "$out"
expect "runner, a worker ended by TERM: its mutant is not ABORTED with no result" grep -q '^ABORTED  selftest-term: its worker gets a TERM (no result: its run ended before it; log: ' "$out"
expect "runner, a worker ended by TERM: the rest of its slice is not ABORTED" grep -q '^ABORTED  selftest-survive: a statement the rule does not name changed (no result: its run ended before it; log: ' "$out"
expect "runner, a worker ended by TERM: want the count \"1 of 4 mutants killed, 0 survived, 3 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 0 survived, 3 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, a worker ended by TERM:"; sed 's/^/  /' "$out"; show=0; fi

# a pass that never ends (the stand-in sleeps on hang_here): the time limit
# (MV_LIMIT, 3 s here) ends the engine and its workers; the mutants with no
# result are TIMEOUT, the results that came in are judged, every mutant counted
copy t3 hang.mutants 'mutant selftest-hangs: its pass never ends\nfile runner.c\nperl s/second\\(\\);/hang_here();/\n'
run t3 2 MV_LIMIT=3
rc=$?
expect "runner, a pass that hangs: the run exited 0" [ "$rc" != 0 ]
expect "runner, a pass that hangs: it is not TIMEOUT" grep -q '^TIMEOUT  selftest-hangs: its pass never ends (no result when the limit of 3 s ended the run; log: ' "$out"
expect "runner, a pass that hangs: the rest of its slice is not TIMEOUT" grep -q '^TIMEOUT  selftest-survive: a statement the rule does not name changed (no result when the limit of 3 s ended the run; log: ' "$out"
expect "runner, a pass that hangs: the results that came in are not judged" grep -q '^killed   selftest-kill: the call taken out :: FAIL ' "$out"
expect "runner, a pass that hangs: want the count \"1 of 4 mutants killed, 0 survived, 1 aborted, 2 timed out\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 0 survived, 1 aborted, 2 timed out" ]
if [ "$show" = 1 ]; then echo "runner output, a pass that hangs:"; sed 's/^/  /' "$out"; show=0; fi

# a table short of its last row (a stand-in engine drops it) is no short count:
# that mutant is ABORTED
mkdir "$fix/t5" || exit 2
cp -R "$fix/t/." "$fix/t5/" || exit 2
mv "$fix/t5/rules-engine" "$fix/t5/real-engine" || exit 2
printf '#!/bin/sh\n"$(dirname "$0")/real-engine" "$@" || exit\n[ -n "${MUTANT_TSV:-}" ] || exit 0\nawk '"'"'NR > 1 { print p } { p = $0 }'"'"' "$MUTANT_TSV" > "$MUTANT_TSV.x" && mv "$MUTANT_TSV.x" "$MUTANT_TSV"\n' > "$fix/t5/rules-engine"
chmod +x "$fix/t5/rules-engine"
run t5 1 MUTANT_ONLY=selftest-k
rc=$?
expect "runner, a short table: the run exited 0" [ "$rc" != 0 ]
expect "runner, a short table: no line for it" grep -qx "the engine's table holds 0 results for 1 mutants" "$out"
expect "runner, a short table: its last mutant is not ABORTED" grep -q '^ABORTED  selftest-kill: the call taken out (no result: its run ended before it; log: ' "$out"
expect "runner, a short table: want the count \"0 of 1 mutants killed, 0 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "0 of 1 mutants killed, 0 survived, 1 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, a short table:"; sed 's/^/  /' "$out"; show=0; fi

# the engine killed mid-run (the stand-in perl kills its worker and the
# worker's parent on the last mutant, as a kill of the whole run): what the
# workers wrote is judged, every other mutant is ABORTED with no result, and
# the run fails
copy t6 z.mutants 'mutant selftest-engine-dies: the engine is killed\nfile runner.c\nperl s/second\\(\\);/kill_engine_here();/\n'
run t6 1
rc=$?
expect "runner, the engine killed: the run exited 0" [ "$rc" != 0 ]
expect "runner, the engine killed: no line for its end" grep -qx 'the engine ended with exit 137' "$out"
expect "runner, the engine killed: what came in is not judged" sh -c 'grep -q "^killed   selftest-kill: the call taken out :: FAIL " "$1" && grep -qx "SURVIVED selftest-survive: a statement the rule does not name changed" "$1" && grep -q "^ABORTED  selftest-abort: the pass dies behind its failure line (signal 6: " "$1"' sh "$out"
expect "runner, the engine killed: its last mutant is not ABORTED" grep -q '^ABORTED  selftest-engine-dies: the engine is killed (no result: its run ended before it; log: ' "$out"
expect "runner, the engine killed: want the count \"1 of 4 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 2 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, the engine killed:"; sed 's/^/  /' "$out"; show=0; fi

# a worker that exits (the stand-in takes away the copy perl was to change,
# and the worker cannot go on) ends of its own fault, as a crash does: its
# mutant is ABORTED and a new worker takes the rest of its slice
copy t7 e.mutants 'mutant selftest-exits: its worker exits\nfile runner.c\nperl s/second\\(\\);/exit_here();/\n'
run t7 1
rc=$?
expect "runner, a worker exits: the run exited 0" [ "$rc" != 0 ]
expect "runner, a worker exits: no line for the worker" grep -qx 'worker 1 ended (exit 1) on mutant 1 (selftest-exits: its worker exits)' "$out"
expect "runner, a worker exits: it is not ABORTED" grep -q '^ABORTED  selftest-exits: its worker exits (exit 1: the rules pass did not finish; log: ' "$out"
expect "runner, a worker exits: the rest of its slice is not judged" grep -q '^killed   selftest-kill: the call taken out :: FAIL ' "$out"
expect "runner, a worker exits: want the count \"1 of 4 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 2 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, a worker exits:"; sed 's/^/  /' "$out"; show=0; fi

# a worker that ends inside a row (the stand-in leaves a row with no newline
# in the worker's file, then aborts it): the row cut short is taken out, and
# the mutant is ABORTED with its own row
copy t8 c.mutants 'mutant selftest-cut: its worker ends inside a row\nfile runner.c\nperl s/second\\(\\);/cut_row_here();/\n'
run t8 1
rc=$?
expect "runner, a row cut short: the run exited 0" [ "$rc" != 0 ]
expect "runner, a row cut short: the mutant is not ABORTED with its own row" grep -q '^ABORTED  selftest-cut: its worker ends inside a row (signal 6: the rules pass did not finish; log: ' "$out"
expect "runner, a row cut short: want the count \"1 of 4 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 4 mutants killed, 1 survived, 2 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, a row cut short:"; sed 's/^/  /' "$out"; show=0; fi

# a record by hand that changes nothing is STALE, not run
copy t9 s.mutants 'mutant selftest-stale: its record changes nothing\nfile runner.c\nperl s/second\\(\\);/second();/\n'
run t9 1 MUTANT_ONLY=selftest-stale
rc=$?
expect "runner, a stale record: the run exited 0" [ "$rc" != 0 ]
expect "runner, a stale record: it is not STALE" grep -q '^ABORTED  selftest-stale: its record changes nothing (STALE: the pattern does not match runner.c' "$out"
if [ "$show" = 1 ]; then echo "runner output, a stale record:"; sed 's/^/  /' "$out"; show=0; fi

# a generated edit that changes nothing (an ordered statement moved past the
# next, which is the same line) is STALE, not run
cp -R "$fix/src" "$fix/src10" && cp -R "$fix/t" "$fix/t10" || exit 2
printf '\nvoid runner_twins(void)\n{\n\ttwin();\n\ttwin();\n}\n' >> "$fix/src10/runner.c"
printf 'rule two calls of the same function, one after the other\nin runner.c runner_twins\norder twin\\(\\); => twin\\(\\);\n' > "$fix/t10/twin.rules"
run t10 1 SRC="$fix/src10" MUTANT_ONLY="moved past the next"
rc=$?
expect "runner, a stale edit: the run exited 0" [ "$rc" != 0 ]
expect "runner, a stale edit: it is not STALE" grep -q '^ABORTED  ./twin.rules:3: ordered statement moved past the next (STALE: the edit changes nothing in runner.c' "$out"
if [ "$show" = 1 ]; then echo "runner output, a stale edit:"; sed 's/^/  /' "$out"; show=0; fi

# the shortcuts of a mutant's pass (rules.c: mutant_pass(), same_lines(),
# differ_range()) give the verdict of a fresh process's pass:
# - a change of the first line a group reads (a whole file's line 1) runs it;
# - a definition renamed among the changed lines (the count of lines changed
#   too) is a second definition of the function a group reads, which runs it;
# - a guard whose braceless header is the last statement loaded reads the
#   slot behind it, what the function loaded before left there (as awk's
#   arrays keep it): such a group is never left out, and a change of what
#   the earlier function left there fails it;
# - a pass whose groups read such a slot when the group that fills it was
#   left out is made again in full (that mutant survives, as in a fresh pass)
cp -R "$fix/src" "$fix/src11" && cp -R "$fix/t" "$fix/t11" || exit 2
printf '// the source of the test of the shortcuts\nvoid short_calls(void)\n{\n\tfirst();\n}\n\nvoid other(void)\n{\n\tbad();\n}\n' > "$fix/src11/short.c"
printf 'void slots_a(void)\n{\n\tif (x)\n\t\treturn;\n}\n\nvoid slots_b(void)\n{\n\tif (x)\n' > "$fix/src11/slots.c"
cat > "$fix/t11/short.rules" <<'EOF'
rule the file calls no worse()
in short.c
never ^worse\(\);$

rule short_calls() calls no bad()
in short.c short_calls
never ^bad\(\);$

rule slots_a() tests x
in slots.c slots_a
need ^if \(x\)$

rule the test of x in slots_b() returns (in the slot slots_a() left)
in slots.c slots_b
guard if \(x\) => return;
EOF
cat > "$fix/t11/short.mutants" <<'EOF'
mutant selftest-short-first: the first line of the file changed
file short.c
perl s/\A[^\n]*/worse();/

mutant selftest-short-def: a definition renamed among the lines changed
file short.c
perl s/\n\nvoid other\(void\)/\nvoid short_calls(void)/

mutant selftest-short-slot: what slots_a() leaves behind its test changed
file slots.c
perl s/\t\treturn;/\t\treturn 1;/

mutant selftest-short-redo: a comment in slots_b(), whose guard reads the slot
file slots.c
perl s/(void slots_b\(void\)\n\{\n)/$1\t\/\* a comment \*\/\n/
EOF
run t11 2 SRC="$fix/src11" MUTANT_ONLY=selftest-short
rc=$?
expect "runner, shortcuts: the run exited 0 with a surviving mutant" [ "$rc" != 0 ]
for m in 'first: the first line of the file changed :: FAIL ./short.rules:1: ' \
	'def: a definition renamed among the lines changed :: FAIL ./short.rules:5: ' \
	'slot: what slots_a() leaves behind its test changed :: FAIL ./short.rules:13: '; do
	expect "runner, shortcuts: no line \"killed   selftest-short-$m\"" grep -qF "killed   selftest-short-$m" "$out"
done
expect "runner, shortcuts: no line \"SURVIVED selftest-short-redo\"" grep -qx 'SURVIVED selftest-short-redo: a comment in slots_b(), whose guard reads the slot' "$out"
expect "runner, shortcuts: want the count \"3 of 4 mutants killed, 1 survived, 0 aborted\"" [ "$(tail -n 1 "$out")" = "3 of 4 mutants killed, 1 survived, 0 aborted" ]
if [ "$show" = 1 ]; then echo "runner output, shortcuts:"; sed 's/^/  /' "$out"; show=0; fi

# a mutant left out of the list (a fault put into a copy of the runner) fails
# the count check
cp -R "$fix/t" "$fix/dropped" || exit 2
perl -0pi -e 's/(\t\t\tn=\$\(\(n \+ 1\)\)\n)(\t\t\tprintf )/$1\t\t\t[ "\$n" = 2 ] \&\& continue\n$2/' "$fix/dropped/mutants.sh"
expect "runner, dropped: the fault does not apply to mutants.sh" sh -c '! cmp -s "$1" "$2"' sh "$fix/t/mutants.sh" "$fix/dropped/mutants.sh"
run dropped 2
rc=$?
expect "runner, dropped: the run exited 0" [ "$rc" != 0 ]
expect "runner, dropped: no line for the count" grep -qx '2 verdicts for 3 mutants' "$out"
if [ "$show" = 1 ]; then echo "runner output, dropped:"; sed 's/^/  /' "$out"; show=0; fi

if [ "$fails" != 0 ]; then
	echo "rules.awk selftest: $fails of $checks checks failed"
	exit 1
fi
echo "rules.awk selftest: $checks of $checks checks passed"
