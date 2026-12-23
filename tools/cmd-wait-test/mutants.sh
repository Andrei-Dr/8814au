#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break a rule of rtw_cmd_rules.h one way at a
# time in a scratch copy, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the header is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
hdr=rtw_cmd_rules.h
# a kill counts only with the test's failure line (main.c:38 prints
# "cmd-wait-test: FAIL main.c:<line>: "), or a sanitizer report, which names
# the fault (the test is built with -fsanitize, Makefile:19 and :21); a model
# that outgrows its table (main.c:109) prints no failure line: ABORTED
MV_FAIL='^cmd-wait-test: FAIL main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. WARN=-w cmd_wait_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/cmd_wait_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c "$inc/$hdr" "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$hdr"
	if cmp -s "$inc/$hdr" "$tmp/$hdr"; then
		mv_abort "$name" "STALE: the pattern does not match $hdr"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/build.log" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a dropped command is reported as run and failed" \
	's/(\tcase RTW_CMD_WAIT_DROPPED:\n)\t\treturn RTW_CMD_NOT_RUN;/$1\t\treturn RTW_CMD_NOT_MADE;/'
mutant "a dropped command is waited for" \
	's/(\tcase RTW_CMD_WAIT_DROPPED:\n)\t\treturn RTW_CMD_NOT_RUN;/$1\t\treturn RTW_CMD_WAIT_MORE;/'
mutant "a late command taken back is reported as run and failed" \
	's/\t\treturn unqueued \? RTW_CMD_NOT_RUN : RTW_CMD_WAIT_MORE;/\t\treturn unqueued ? RTW_CMD_NOT_MADE : RTW_CMD_WAIT_MORE;/'
mutant "a late command in the thread's hand is given up on" \
	's/\t\treturn unqueued \? RTW_CMD_NOT_RUN : RTW_CMD_WAIT_MORE;/\t\treturn RTW_CMD_NOT_RUN;/'
mutant "a late command is waited for even when it was taken back" \
	's/\t\treturn unqueued \? RTW_CMD_NOT_RUN : RTW_CMD_WAIT_MORE;/\t\treturn RTW_CMD_WAIT_MORE;/'
mutant "a late command is reported as made" \
	's/\t\treturn unqueued \? RTW_CMD_NOT_RUN : RTW_CMD_WAIT_MORE;/\t\treturn unqueued ? RTW_CMD_NOT_RUN : RTW_CMD_MADE;/'
mutant "a refused command is reported as made" \
	's/(\tcase RTW_CMD_WAIT_REFUSED:\n\tdefault:\n)\t\treturn RTW_CMD_NOT_MADE;/$1\t\treturn RTW_CMD_MADE;/'
mutant "a refused command is asked for again" \
	's/(\tcase RTW_CMD_WAIT_REFUSED:\n\tdefault:\n)\t\treturn RTW_CMD_NOT_MADE;/$1\t\treturn RTW_CMD_NOT_RUN;/'
mutant "a made command is reported as not made" \
	's/(\tcase RTW_CMD_WAIT_DONE:\n)\t\treturn RTW_CMD_MADE;/$1\t\treturn RTW_CMD_NOT_MADE;/'

rm -rf "$tmp"
mv_summary
