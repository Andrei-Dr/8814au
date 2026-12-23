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
PATH="$fix/bin:$PATH" SRC="$fix/src" MUTANT_ONLY=selftest- sh "$fix/t/mutants.sh" > "$out" 2>&1
rc=$?
expect "runner: the run exited 0 with an aborted mutant" [ "$rc" != 0 ]
expect "runner: no \"killed   selftest-kill\" line with its FAIL line" grep -q '^killed   selftest-kill: the call taken out :: FAIL ./runner.rules:[0-9]*: ' "$out"
expect "runner: no \"SURVIVED selftest-survive\" line" grep -qx 'SURVIVED selftest-survive: a statement the rule does not name changed' "$out"
expect "runner: the dying pass is not ABORTED" grep -q '^ABORTED  selftest-abort: the pass dies behind its failure line (exit 134: the rules pass did not finish; log: ' "$out"
expect "runner: the dying pass is counted as killed" sh -c '! grep -q "^killed   selftest-abort" "$1"' sh "$out"
expect "runner: want the count \"1 of 3 mutants killed, 1 survived, 1 aborted\"" [ "$(tail -n 1 "$out")" = "1 of 3 mutants killed, 1 survived, 1 aborted" ]
log=$(sed -n 's/^ABORTED  selftest-abort: .*(exit 134: the rules pass did not finish; log: \(.*\))$/\1/p' "$out")
expect "runner: the aborted mutant's log is not kept" grep -qs '^FAIL ./runner.rules:1: stand-in' "${log:-/nonexistent}"
if [ "$show" = 1 ]; then echo "runner output:"; sed 's/^/  /' "$out"; fi

if [ "$fails" != 0 ]; then
	echo "rules.awk selftest: $fails of $checks checks failed"
	exit 1
fi
echo "rules.awk selftest: $checks of $checks checks passed"
