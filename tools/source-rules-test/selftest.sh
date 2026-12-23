#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The tool's own tests: rules.awk on the small source in selftest/src, with
# the answer each pass must give. A pass that stops before its count line
# (an awk that dies on the way) fails here, whatever it printed before.
cd "$(dirname "$0")" || exit 2
fails=0
known=$(mktemp) || exit 2
echo CONFIG_SELFTEST > "$known"
out=$(mktemp) || exit 2
trap 'rm -f "$known" "$out"' EXIT

# selftest/order.rules: one FAIL line, for the record at line 11, saying its
# first statement is not there; then the count of all three records
SRC=selftest/src KNOWN="$known" awk -f rules.awk selftest/order.rules > "$out" 2>&1
rc=$?
want_fail='FAIL selftest/order.rules:11: an order whose first statement is missing fails: order.c order_first_missing(): no /^first\(\);$/'
if [ "$rc" = 0 ]; then
	echo "FAIL selftest order: the pass exited 0 with a failing record"; fails=$((fails + 1))
fi
if [ "$(grep -c '^FAIL ' "$out")" != 1 ] || [ "$(grep '^FAIL ' "$out")" != "$want_fail" ]; then
	echo "FAIL selftest order: want exactly the line: $want_fail"; fails=$((fails + 1))
fi
if [ "$(tail -n 1 "$out")" != "source rules: 1 of 3 failed" ]; then
	echo "FAIL selftest order: the pass does not end with \"source rules: 1 of 3 failed\""; fails=$((fails + 1))
fi
if [ "$fails" != 0 ]; then
	echo "selftest output:"; sed 's/^/  /' "$out"
	echo "rules.awk selftest: $fails of 3 checks failed"
	exit 1
fi
echo "rules.awk selftest: 3 of 3 checks passed"
