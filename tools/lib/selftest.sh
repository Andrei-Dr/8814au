#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The test of mutant-verdict.sh, the verdict every tools/*/mutants.sh takes
# on its mutants: made-up runs, each with the verdict it must get.
#   a check that fails, with its failure line       killed, the line beside it
#   a run that passes                                SURVIVED
#   a build that fails                               ABORTED
#   a crash with no failure line (exit 134)          ABORTED
#   a pattern that no longer matches its file        ABORTED
#   a clock that ends the run and names no case      ABORTED
#   a clock line the test itself prints, naming it   killed
#   a failure line on a run that exited 0            SURVIVED
#   a sanitizer's report in the run's output         killed, the report beside it
#   the same report in a build log                   ABORTED
#   a hang past the time limit, its line in the log  killed, the line beside it
#   a hang past the time limit with no line          TIMEOUT
# Then the count line, the exit of the run, and the kept logs; and the tree
# check (tree-check.sh) on made-up runners that go around the verdict.
cd "$(dirname "$0")" || exit 2
here=$PWD
lib=$here/mutant-verdict.sh
fails=0 checks=0
w=$(mktemp -d) || exit 2
trap 'rm -rf "$w"' EXIT

# expect <what> <test command...>
expect() {
	what=$1; shift
	checks=$((checks + 1))
	if ! "$@"; then
		echo "FAIL selftest: $what"
		fails=$((fails + 1))
	fi
}

mkdir "$w/tool" && cd "$w/tool" || exit 2
printf 'FAIL t.c:12: key_ok: want 1, got 0\nrest of the run\n' > kill.log
printf 'all 40 checks pass\n' > pass.log
printf 'cc: error: t.c:3: expected ;\n' > build.log
printf 'case 3\ncase 4\n' > crash.log
: > clock0.log
printf 'case 7\nFAIL clock: case join_retry ran past 5 s\n' > clock1.log
printf 'FAIL t.c:9: printed but the run passed\n' > zero.log

cat > run.sh <<EOF
set -u
MV_FAIL='^FAIL '
. "$lib"
mv_init
mv_judge "m1 a check fails" 1 kill.log
mv_judge "m2 the run passes" 0 pass.log
mv_abort "m3 the build fails" "the build failed" build.log
mv_judge "m4 a crash" 134 crash.log
mv_abort "m5 stale" "STALE: the pattern does not match t.c"
mv_judge "m6 the clock, no line" 142 clock0.log
mv_judge "m7 the clock names its case" 1 clock1.log
mv_judge "m8 a line on a pass" 0 zero.log
mv_summary
EOF
sh run.sh > out.txt 2>&1
rc=$?
expect "the run exits 0 with survivors and aborted mutants" [ "$rc" != 0 ]
expect "m1 is not killed with its failure line beside it" grep -qx 'killed   m1 a check fails :: FAIL t.c:12: key_ok: want 1, got 0' out.txt
expect "m2 is not SURVIVED" grep -qx 'SURVIVED m2 the run passes' out.txt
expect "m3 (build) is not ABORTED" grep -q '^ABORTED  m3 the build fails (the build failed; log: ' out.txt
expect "m4 (crash) is not ABORTED with its exit" grep -q '^ABORTED  m4 a crash (exit 134, no failure line; log: ' out.txt
expect "m5 (stale) is not ABORTED" grep -q '^ABORTED  m5 stale (STALE: the pattern does not match t.c; log: ' out.txt
expect "m6 (clock, no line) is not ABORTED" grep -q '^ABORTED  m6 the clock, no line (exit 142, no failure line; log: ' out.txt
expect "m7 (named clock) is not killed with its line" grep -qx 'killed   m7 the clock names its case :: FAIL clock: case join_retry ran past 5 s' out.txt
expect "m8 (line on a pass) is not SURVIVED" grep -qx 'SURVIVED m8 a line on a pass' out.txt
expect "no killed line for m3-m6" sh -c '! grep -qE "^killed   m[3-6] " "$1"' sh out.txt
expect "the last line is not \"2 of 8 mutants killed, 2 survived, 4 aborted\"" [ "$(tail -n 1 out.txt)" = "2 of 8 mutants killed, 2 survived, 4 aborted" ]
log=$(sed -n 's/^ABORTED  m4 a crash (exit 134, no failure line; log: \(.*\))$/\1/p' out.txt)
expect "the crash's log is not kept with its name and exit" sh -c 'grep -qx "mutant m4 a crash" "$1" && grep -qx "exit 134" "$1" && grep -qx "case 4" "$1"' sh "${log:-/nonexistent}"
klog=$(sed -n 's/^mutant logs: //p' out.txt)
expect "the logs directory is not named, or is not beside the runner" sh -c '[ -n "$1" ] && [ "$(dirname "$1")" = "$2" ]' sh "$klog" "$w/tool"
expect "not every judged mutant has its log kept" [ "$(ls "${klog:-/nonexistent}" 2>/dev/null | wc -l | tr -d ' ')" = 8 ]

# a clean run: every mutant killed with its line; exit 0
mkdir "$w/clean" && cd "$w/clean" || exit 2
printf 'FAIL a.c:1: x\n' > k.log
cat > run.sh <<EOF
MV_FAIL='^FAIL '
. "$lib"
mv_init
mv_judge one 1 k.log
mv_judge two 2 k.log
mv_summary
EOF
sh run.sh > out.txt 2>&1
rc=$?
expect "a clean run does not exit 0" [ "$rc" = 0 ]
expect "a clean run's last line is not \"2 of 2 mutants killed, 0 survived, 0 aborted\"" [ "$(tail -n 1 out.txt)" = "2 of 2 mutants killed, 0 survived, 0 aborted" ]

# no mutant at all: the run fails; no MV_FAIL: the runner is refused
mkdir "$w/none" && cd "$w/none" || exit 2
printf 'MV_FAIL=x\n. "%s"\nmv_init\nmv_summary\n' "$lib" > run.sh
sh run.sh > out.txt 2>&1
expect "a run of no mutant exits 0" [ "$?" != 0 ]
printf '. "%s"\nmv_init\necho reached\n' "$lib" > run2.sh
sh run2.sh > out2.txt 2>&1
expect "mv_init without MV_FAIL does not stop the run" sh -c '[ "$1" != 0 ] && ! grep -q reached "$2"' sh "$?" out2.txt

# a suffix for the count line (a runner's own extra count)
mkdir "$w/suffix" && cd "$w/suffix" || exit 2
printf 'FAIL a\n' > k.log
printf 'MV_FAIL="^FAIL "\n. "%s"\nmv_init\nmv_judge one 1 k.log\nmv_summary ", 3 skipped (Python < 3.11)"\n' "$lib" > run.sh
sh run.sh > out.txt 2>&1
expect "the suffix is not on the count line" [ "$(tail -n 1 out.txt)" = "1 of 1 mutants killed, 0 survived, 0 aborted, 3 skipped (Python < 3.11)" ]

# a name and a failure line with backslashes in them are printed and kept as
# they are, one by one and in a batch (the echo of some shells reads "\t",
# "\0" and "\c" in its text: "\c" ends the output there, newline and all,
# and the verdict line after it is no longer at the start of a line)
mkdir "$w/bs" && cd "$w/bs" || exit 2
printf '%s\n' 'FAIL t.c:1: /a\0\b\c/ x' > bs.log
printf 'all 2 checks pass\n' > p.log
printf '%s\t1\tbs.log\n%s\t0\tp.log\n' 'e1 \t and \c' 'e2 passes' > rows.tsv
cut -f1 rows.tsv > names.txt
cat > one.sh <<'EOF'
MV_FAIL='^FAIL '
. "$LIB"
mv_init
mv_judge 'e1 \t and \c' 1 bs.log
mv_judge 'e2 passes' 0 p.log
mv_summary
EOF
cat > all.sh <<'EOF'
MV_FAIL='^FAIL '
. "$LIB"
mv_init
mv_judge_all rows.tsv names.txt
mv_summary
EOF
LIB=$lib sh one.sh > one.txt 2>&1
LIB=$lib sh all.sh > all.txt 2>&1
for f in one all; do
	expect "backslashes, $f: the verdicts are not printed as they are" sh -c '
		grep -qxF "killed   e1 \\t and \\c :: FAIL t.c:1: /a\\0\\b\\c/ x" "$1" && grep -qx "SURVIVED e2 passes" "$1"' sh $f.txt
	d=$(sed -n 's/^mutant logs: //p' $f.txt)
	expect "backslashes, $f: the kept log does not name the mutant as it is" grep -qxF 'mutant e1 \t and \c' "${d:-/nonexistent}/1.log"
done

# a link that fails: GNU ld names the source line of a debug build in the
# shape "<file>:<line>: ", the shape of some tests' own failure line
mkdir "$w/link" && cd "$w/link" || exit 2
printf '/usr/bin/ld: /tmp/ccx.o: in function `main'"'"':\nmain.c:12: undefined reference to `rtw_x'"'"'\nmain.c:14: multiple definition of `rtw_y'"'"'; /tmp/ccy.o:main.c:3: first defined here\ncollect2: error: ld returned 1 exit status\n' > l.log
printf 'MV_FAIL="^main\\\\.c:[0-9]+: "\n. "%s"\nmv_init\nmv_judge link 2 l.log\nmv_summary\n' "$lib" > run.sh
sh run.sh > out.txt 2>&1
expect "a failed link is not ABORTED" grep -q '^ABORTED  link (exit 2, no failure line; log: ' out.txt

# a sanitizer's report ends the run before the test's own line: it kills only
# from the logs after --run (the run's output), never from a build log
mkdir "$w/san" && cd "$w/san" || exit 2
printf 'case 3\nmain.c:241:2: runtime error: index -1 out of bounds for type '"'"'ev [512]'"'"'\n' > ub.log
printf '*** buffer overflow detected ***: terminated\n' > fort.log
printf '==3222337==ERROR: LeakSanitizer: detected memory leaks\n' > leak.log
printf 'cc -o t main.c\n' > b.log
cat > run.sh <<EOF
MV_FAIL='^FAIL '
. "$lib"
mv_init
mv_judge "s1 UBSan in the run" 1 b.log --run ub.log
mv_judge "s2 fortify in the run" 134 --run fort.log
mv_judge "s3 LSan in the run" 1 --run b.log leak.log
mv_judge "s4 UBSan in a build log" 2 ub.log --run b.log
mv_judge "s5 fortify, no run log named" 134 fort.log
mv_judge "s6 UBSan in a run that passed" 0 --run ub.log
mv_summary
EOF
sh run.sh > out.txt 2>&1
expect "s1 (UBSan in the run) is not killed with its report" grep -qx "killed   s1 UBSan in the run :: main.c:241:2: runtime error: index -1 out of bounds for type 'ev \\[512\\]'" out.txt
expect "s2 (fortify in the run, exit 134) is not killed with its report" grep -qx 'killed   s2 fortify in the run :: \*\*\* buffer overflow detected \*\*\*: terminated' out.txt
expect "s3 (LSan in the second run log) is not killed with its report" grep -qx 'killed   s3 LSan in the run :: ==3222337==ERROR: LeakSanitizer: detected memory leaks' out.txt
expect "s4 (UBSan in a build log) is not ABORTED" grep -q '^ABORTED  s4 UBSan in a build log (exit 2, no failure line; log: ' out.txt
expect "s5 (fortify, no run log) is not ABORTED" grep -q '^ABORTED  s5 fortify, no run log named (exit 134, no failure line; log: ' out.txt
expect "s6 (a report on a pass) is not SURVIVED" grep -qx 'SURVIVED s6 UBSan in a run that passed' out.txt
expect "the last line is not \"3 of 6 mutants killed, 1 survived, 2 aborted\"" [ "$(tail -n 1 out.txt)" = "3 of 6 mutants killed, 1 survived, 2 aborted" ]
klog=$(sed -n 's/^mutant logs: //p' out.txt)
expect "the kept log of s1 does not hold both logs, without --run" sh -c 'grep -qx "== b.log" "$1" && grep -qx "== ub.log" "$1" && ! grep -q -- "--run" "$1"' sh "${klog:-/nonexistent}/1.log"

# a run that hangs: the time limit (MV_LIMIT, 5 s here) ends it with every
# process under the runner; a failure line already in its log still kills, a
# hang with none is TIMEOUT, never a kill; a run under the limit is not touched
mkdir "$w/hang" && cd "$w/hang" || exit 2
cat > hang.sh <<EOF
MV_FAIL='^FAIL '
MV_LIMIT=5
. "$lib"
mv_init
sh -c 'echo "FAIL t.c:5: before the hang"; exec sleep 311.$$' > h1.log 2>&1
mv_judge "h1 a hang after its line" "\$?" h1.log
sh -c 'echo "case 3"; exec sleep 312.$$' > h2.log 2>&1
mv_judge "h2 a hang with no line" "\$?" h2.log
sh -c 'sleep 317.$$ & sleep 318.$$; echo "FAIL t.c:7: after the sleeps"; exit 1' > h3.log 2>&1
mv_judge "h3 a hang with a child of its own" "\$?" h3.log
sh -c 'sleep 1; echo "FAIL t.c:9: in time"; exit 1' > h4.log 2>&1
mv_judge "h4 a run under the limit" "\$?" h4.log
mv_summary
EOF
sh "$w/hang/hang.sh" > out.txt 2>&1 &
hp=$!
n=0
while kill -0 "$hp" 2>/dev/null && [ "$n" -lt 90 ]; do sleep 1; n=$((n + 1)); done
expect "the run with hangs does not end within 90 s" sh -c '! kill -0 "$1" 2>/dev/null' sh "$hp"
kill "$hp" 2>/dev/null
wait "$hp"
rc=$?
expect "a run with a hang exits 0" [ "$rc" != 0 ]
expect "h1 (a hang after its line) is not killed on its line" grep -q '^killed   h1 a hang after its line :: FAIL t.c:5: before the hang' out.txt
expect "h2 (a hang with no line) is not TIMEOUT" grep -q '^TIMEOUT  h2 a hang with no line (' out.txt
expect "h3 (a hang with a child) is not TIMEOUT" grep -q '^TIMEOUT  h3 a hang with a child of its own (' out.txt
expect "h4 (under the limit) is not killed on its line as it is" grep -qx 'killed   h4 a run under the limit :: FAIL t.c:9: in time' out.txt
expect "no killed line for h2 or h3" sh -c '! grep -qE "^killed   h[23] " "$1"' sh out.txt
expect "the last line is not \"2 of 4 mutants killed, 0 survived, 0 aborted, 2 timed out\"" \
	[ "$(tail -n 1 out.txt)" = "2 of 4 mutants killed, 0 survived, 0 aborted, 2 timed out" ]
# (the processes of this test only: its sleeps end in its own pid, its
# runners are named by their path, so that copies of it can run at once)
expect "a process of a hung run outlived the limit" sh -c '! ps -A -o args= | grep -qE "^sleep 31[1278]\\.$1$"' sh "$$"
# the watchdog ends with its runner, with or without mv_summary
printf 'MV_FAIL=x\nMV_LIMIT=3\n. "%s"\nmv_init\nexit 3\n' "$lib" > wdexit.sh
sh "$w/hang/wdexit.sh" > out2.txt 2>&1
n=0
while ps -A -o args= | grep -v grep | grep -qF "$w/hang/wdexit.sh" && [ "$n" -lt 4 ]; do sleep 1; n=$((n + 1)); done
expect "the watchdog outlives a runner that exits without mv_summary" sh -c '! ps -A -o args= | grep -v grep | grep -qF "$1"' sh "$w/hang/wdexit.sh"
expect "the watchdog outlives a runner that ends with mv_summary" sh -c '! ps -A -o args= | grep -v grep | grep -qF "$1"' sh "$w/hang/hang.sh"
printf 'MV_FAIL=x\nMV_LIMIT=0\n. "%s"\nmv_init\necho reached\n' "$lib" > badlimit.sh
sh badlimit.sh > out3.txt 2>&1
expect "a limit that is not a positive number of seconds does not stop the run" sh -c '[ "$1" != 0 ] && ! grep -q reached "$2"' sh "$?" out3.txt

# many verdicts at once (mv_judge_all): the same lines, kept logs and counts as
# one mv_judge (or mv_abort) a mutant, on every verdict: killed, SURVIVED, a
# crash, a link line the shape would take, a link line then the test's own
# line, a failure line over 200 bytes, STALE; then a mutant with no result:
# ABORTED, or TIMEOUT when the time limit ended the run (as mv_abort after it)
mkdir "$w/batch" && cd "$w/batch" || exit 2
printf 'FAIL t.c:12: key_ok: want 1, got 0\nrest of the run\n' > kill.log
printf 'all 40 checks pass\n' > pass.log
printf 'case 3\ncase 4\n' > crash.log
printf 'main.c:12: undefined reference to `rtw_x'"'"'\ncollect2: error: ld returned 1 exit status\n' > link.log
printf 'main.c:12: undefined reference to `rtw_x'"'"'\nmain.c:40: want 2, got 3\n' > link2.log
long=$(awk 'BEGIN { for (i = 0; i < 25; i++) s = s "0123456789"; print s }')
printf 'case 1\nFAIL t.c:3: %s\n' "$long" > long.log
tab=$(printf '\t')
cat > rows.tsv <<EOF
b1 a check fails${tab}1${tab}kill.log
b2 the run passes${tab}0${tab}pass.log
b3 a crash${tab}134${tab}crash.log
b4 a failed link${tab}2${tab}link.log
b5 a link line, then its own${tab}1${tab}link2.log
b6 a long line${tab}1${tab}long.log
b7 stale${tab}-abort${tab}STALE: the edit changes nothing in t.c
EOF
cut -f1 rows.tsv > names.txt
printf 'm8 no result\nm9 no result either\n' > more.txt
cat names.txt more.txt > names2.txt
B="MV_FAIL='^(FAIL |[a-z]+\\\\.c:[0-9]+: )'\n. \"$lib\"\nmv_init\n"
printf "${B}%s\nmv_summary\n" "mv_judge 'b1 a check fails' 1 kill.log
mv_judge 'b2 the run passes' 0 pass.log
mv_judge 'b3 a crash' 134 crash.log
mv_judge 'b4 a failed link' 2 link.log
mv_judge 'b5 a link line, then its own' 1 link2.log
mv_judge 'b6 a long line' 1 long.log
mv_abort 'b7 stale' 'STALE: the edit changes nothing in t.c'" > one.sh
printf "${B}mv_judge_all rows.tsv names.txt\nmv_summary\n" > all.sh
sh one.sh > one.txt 2>&1
rc1=$?
sh all.sh > all.txt 2>&1
rc2=$?
expect "mv_judge_all does not exit as the calls one by one" [ "$rc1" = "$rc2" ]
expect "mv_judge_all does not print the lines of the calls one by one" \
	sh -c 'for f in one all; do
			grep -E "^(killed|SURVIVED|ABORTED|TIMEOUT) |^mutant logs: |mutants killed" $f.txt |
				sed -e "s|$1/mutant\.logs\.[^/]*/|LOGS/|" -e "s|^mutant logs: .*|mutant logs|" > $f.n || exit 1
		done
		[ "$(wc -l < one.n | tr -d " ")" = 9 ] && cmp -s one.n all.n' sh "$w/batch"
expect "mv_judge_all does not print \"3 of 7 mutants killed, 1 survived, 3 aborted\" last" \
	[ "$(tail -n 1 all.txt)" = "3 of 7 mutants killed, 1 survived, 3 aborted" ]
expect "b5 (a link line, then its own) is not killed on its own line" grep -qx 'killed   b5 a link line, then its own :: main.c:40: want 2, got 3' all.txt
expect "b6 (a long line) is not killed on its first 200 bytes" grep -qx "killed   b6 a long line :: $(printf 'FAIL t.c:3: %s' "$long" | cut -c1-200)" all.txt
d1=$(sed -n 's/^mutant logs: //p' one.txt)
d2=$(sed -n 's/^mutant logs: //p' all.txt)
expect "mv_judge_all does not keep the logs the calls one by one keep" sh -c '
	[ -n "$1" ] && [ -n "$2" ] && [ "$(ls "$1" | wc -l | tr -d " ")" = 7 ] && [ "$(ls "$2" | wc -l | tr -d " ")" = 7 ] || exit 1
	for f in "$1"/*.log; do cmp -s "$f" "$2/${f##*/}" || exit 1; done' sh "$d1" "$d2"
# a mutant with no result: ABORTED, and the run fails
printf "${B}mv_judge_all rows.tsv names2.txt\nmv_summary\n" > lost.sh
sh lost.sh > lost.txt 2>&1
expect "a batch with mutants of no result exits 0" [ "$?" != 0 ]
expect "m8 (no result) is not ABORTED" grep -q '^ABORTED  m8 no result (no result: its run ended before it; log: ' lost.txt
expect "the batch with no results does not count 9" [ "$(tail -n 1 lost.txt)" = "3 of 9 mutants killed, 1 survived, 5 aborted" ]
# the time limit ended the run: every mutant with no result is TIMEOUT, as
# mv_abort after the limit has it; the results before it are taken as they are
printf "${B}: > \"\$mv_logs/.timedout\"\nmv_judge_all rows.tsv names2.txt\nmv_summary\n" > late.sh
printf "${B}: > \"\$mv_logs/.timedout\"\nmv_abort 'm8 no result' 'no result'\nmv_summary\n" > late1.sh
sh late.sh > late.txt 2>&1
expect "a batch the limit ended exits 0" [ "$?" != 0 ]
sh late1.sh > late1.txt 2>&1
expect "m8 and m9 (no result after the limit) are not TIMEOUT" sh -c '
	grep -q "^TIMEOUT  m8 no result (no result when the limit of 600 s ended the run; log: " "$1" &&
	grep -q "^TIMEOUT  m9 no result either (no result when the limit of 600 s ended the run; log: " "$1"' sh late.txt
expect "a TIMEOUT of the batch is not the line mv_abort prints after the limit" sh -c '
	a=$(grep "^TIMEOUT  m8" "$1" | sed "s/; log: .*//") && b=$(grep "^TIMEOUT  m8" "$2" | sed "s/; log: .*//") && [ -n "$a" ] && [ "$a" = "$b" ]' sh late.txt late1.txt
expect "a result before the limit is taken as after it" sh -c '! grep -q "after the time limit" "$1" && grep -qx "killed   b1 a check fails :: FAIL t.c:12: key_ok: want 1, got 0" "$1"' sh late.txt
expect "the batch the limit ended does not count 2 timed out" [ "$(tail -n 1 late.txt)" = "3 of 9 mutants killed, 1 survived, 3 aborted, 2 timed out" ]
# a row "<name> -abort <why> <log>": the line and the kept log of mv_abort
# <name> <why> <log>, an empty log too
printf 'FAIL t.c:9: first\n' > died.log
: > empty.log
printf 'c1 died\t-abort\tsignal 6: the run did not finish\tdied.log\nc2 died early\t-abort\tsignal 6: the run did not finish\tempty.log\n' > ab.tsv
cut -f1 ab.tsv > abnames.txt
printf "${B}mv_abort 'c1 died' 'signal 6: the run did not finish' died.log\nmv_abort 'c2 died early' 'signal 6: the run did not finish' empty.log\nmv_summary\n" > ab1.sh
printf "${B}mv_judge_all ab.tsv abnames.txt\nmv_summary\n" > aball.sh
sh ab1.sh > ab1.txt 2>&1
sh aball.sh > aball.txt 2>&1
expect "an -abort row with its log does not print or keep what mv_abort with that log does" sh -c '
	for f in ab1 aball; do sed -e "s|$1/mutant\.logs\.[^/]*/|LOGS/|" -e "s|^mutant logs: .*|mutant logs|" $f.txt > $f.n || exit 1; done
	cmp -s ab1.n aball.n && [ "$(grep -c "^ABORTED  c[12] died" aball.n)" = 2 ] || exit 1
	d1=$(sed -n "s/^mutant logs: //p" ab1.txt) d2=$(sed -n "s/^mutant logs: //p" aball.txt)
	[ -n "$d1" ] && [ -n "$d2" ] && grep -qx "FAIL t.c:9: first" "$d2/1.log" && grep -qx "== empty.log" "$d2/2.log" || exit 1
	for f in "$d1"/*.log; do cmp -s "$f" "$d2/${f##*/}" || exit 1; done' sh "$w/batch"
# a row "<name> -none" amid the others: that mutant has no result (ABORTED, or
# TIMEOUT after the limit), the rows after it are judged as they are
{ sed -n 1,2p rows.tsv; printf 'm8 no result\t-none\n'; sed -n '3,$p' rows.tsv; } > gap.tsv
cut -f1 gap.tsv > gapnames.txt
printf "${B}mv_judge_all gap.tsv gapnames.txt\nmv_summary\n" > gap.sh
printf "${B}: > \"\$mv_logs/.timedout\"\nmv_judge_all gap.tsv gapnames.txt\nmv_summary\n" > gaplate.sh
sh gap.sh > gap.txt 2>&1
expect "a batch with a row of no result exits 0" [ "$?" != 0 ]
sh gaplate.sh > gaplate.txt 2>&1
expect "a row of no result is not ABORTED, or the rows after it not judged" sh -c '
	grep -q "^ABORTED  m8 no result (no result: its run ended before it; log: " "$1" &&
	grep -q "^killed   b6 a long line :: " "$1" && [ "$(tail -n 1 "$1")" = "3 of 8 mutants killed, 1 survived, 4 aborted" ]' sh gap.txt
expect "a row of no result after the limit is not TIMEOUT, or the rows after it not judged" sh -c '
	grep -q "^TIMEOUT  m8 no result (no result when the limit of 600 s ended the run; log: " "$1" &&
	grep -q "^killed   b6 a long line :: " "$1" && [ "$(tail -n 1 "$1")" = "3 of 8 mutants killed, 1 survived, 3 aborted, 1 timed out" ]' sh gaplate.txt
# a batch behind a mutant judged on its own: its logs are kept after that
# one's, and the count holds all of them
printf "${B}mv_judge 'a0 judged on its own' 1 kill.log\nmv_judge_all ab.tsv abnames.txt\nmv_summary\n" > mixed.sh
sh mixed.sh > mixed.txt 2>&1
dm=$(sed -n 's/^mutant logs: //p' mixed.txt)
expect "a batch behind one mv_judge does not keep its logs after that one's" sh -c '
	[ -n "$1" ] && [ "$(ls "$1" | wc -l | tr -d " ")" = 3 ] && grep -qx "mutant a0 judged on its own" "$1/1.log" &&
	grep -qx "mutant c1 died" "$1/2.log" && grep -qx "mutant c2 died early" "$1/3.log"' sh "$dm"
expect "a batch behind one mv_judge does not count \"1 of 3 mutants killed, 0 survived, 2 aborted\"" \
	[ "$(tail -n 1 mixed.txt)" = "1 of 3 mutants killed, 0 survived, 2 aborted" ]
cd "$w" || exit 2

# the tree check on made-up runners: the good ones pass, every way around the
# verdict fails
t=$w/tree
mkr() { mkdir -p "$t/$1" && printf '%b' "$2" > "$t/$1/mutants.sh"; }
H='. ../lib/mutant-verdict.sh\n'
mkr good "MV_FAIL='^FAIL '\n${H}mv_init\nmv_judge a 1 x.log\nmv_summary\n"
mkr suffix "MV_FAIL='^FAIL '\n${H}mv_init\nmv_summary \"\$(echo , 1 skipped)\"\n"
mkr and "MV_FAIL='^FAIL '\n${H}mv_init\nmv_summary && [ \"\$bad\" = 0 ]\n"
mkr batch "MV_FAIL='^FAIL '\n${H}mv_init\nmv_judge_all \"\$rows\" \"\$names\"\nmv_summary\n"
for bad in "nosource:MV_FAIL='^FAIL '\nmv_init\nmv_summary\n" \
	"nofail:${H}mv_init\nmv_summary\n" \
	"dot:MV_FAIL='.'\n${H}mv_init\nmv_summary\n" \
	"dotstar:MV_FAIL='.*'\n${H}mv_init\nmv_summary\n" \
	"empty:MV_FAIL=''\n${H}mv_init\nmv_summary\n" \
	"noinit:MV_FAIL='^FAIL '\n${H}mv_summary\n" \
	"exit0:MV_FAIL='^FAIL '\n${H}mv_init\nmv_summary; exit 0\n" \
	"ortrue:MV_FAIL='^FAIL '\n${H}mv_init\nmv_summary || true\n" \
	"later:MV_FAIL='^FAIL '\n${H}mv_init\nmv_summary\nexit 0\n" \
	"echo:MV_FAIL='^FAIL '\n${H}mv_init\necho \"killed   a\"\nmv_summary\n" \
	"printf:MV_FAIL='^FAIL '\n${H}mv_init\nprintf 'SURVIVED %s\\\\n' a\nmv_summary\n" \
	"aborted:MV_FAIL='^FAIL '\n${H}mv_init\necho \"ABORTED  a\"\nmv_summary\n" \
	"batchshort:MV_FAIL='^FAIL '\n${H}mv_init\nmv_judge_all rows.tsv\nmv_summary\n"; do
	mkr "${bad%%:*}" "${bad#*:}"
done
sh "$here/tree-check.sh" "$t" > "$w/tree.txt" 2>&1
expect "the tree check passes made-up runners that go around the verdict" [ "$?" != 0 ]
expect "the made-up printf runner is not one line" grep -qx "printf 'SURVIVED %s\\\\n' a" "$t/printf/mutants.sh"
# each refused for its own reason
for dw in "nosource:does not source" "nofail:declares no failure-line shape" \
	"dot:declares a failure-line shape that matches any line" \
	"dotstar:declares a failure-line shape that matches any line" \
	"empty:declares a failure-line shape that matches any line" "noinit:does not call mv_init" \
	"exit0:does not end with mv_summary" "ortrue:does not end with mv_summary" \
	"later:does not end with mv_summary" "echo:prints a verdict of its own" \
	"printf:prints a verdict of its own" "aborted:prints a verdict of its own" \
	"batchshort:calls mv_judge_all without the names of its mutants"; do
	d=${dw%%:*}
	expect "the tree check does not refuse the made-up runner \"$d\" because it ${dw#*:}" \
		grep -q "^FAIL $d/mutants.sh: ${dw#*:}" "$w/tree.txt"
done
expect "the tree check refuses a good made-up runner" sh -c '! grep -qE "^FAIL (good|suffix|and|batch)/" "$1"' sh "$w/tree.txt"
expect "the tree check's count is not \"4 of 17\"" grep -qx '4 of 17 mutants.sh take their verdicts from lib/mutant-verdict.sh' "$w/tree.txt"

if [ "$fails" != 0 ]; then
	echo "mutant-verdict selftest: $fails of $checks checks failed"
	exit 1
fi
echo "mutant-verdict selftest: $checks of $checks checks passed"
