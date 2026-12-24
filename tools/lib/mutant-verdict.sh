# SPDX-License-Identifier: GPL-2.0
#
# The verdict on a mutant, for every tools/*/mutants.sh (sourced, not run:
# . ../lib/mutant-verdict.sh from the tool's own directory). A mutant is
# - killed:   its run exited non-zero AND one of its logs holds a failure
#             line of the tool's own shape (MV_FAIL, an extended regular
#             expression the runner sets before mv_init), or the run's own
#             output holds a sanitizer's report (below); the first such
#             line is printed beside the name;
# - SURVIVED: its run exited 0;
# - ABORTED:  anything else: a non-zero exit with no failure line (a
#             harness that crashed, a clock that ended the run without
#             naming its case), or what the runner hands to mv_abort (a
#             build that failed, a pattern that no longer matches its file).
# The log of every judged mutant is kept, with its name and its exit (or why
# it aborted) on top, in a directory made beside the runner
# (mutant.logs.XXXXXX, which git ignores). mv_summary prints that directory
# and the count line "K of M mutants killed, S survived, A aborted", and
# returns non-zero when a mutant survived or aborted, or when there was none.
#
#   mv_init                         once, in the tool's directory, MV_FAIL set
#   mv_judge <name> <exit> <log>... [--run <log>...]
#                                   the run's exit code and its log files;
#                                   the logs after --run hold only the output
#                                   of the test program's own run
#   mv_abort <name> <why> [<log>...]
#   mv_summary [<suffix>]           the suffix goes at the end of the count line
#
# A sanitizer the test is built with (-fsanitize, or the C library's
# _FORTIFY_SOURCE checks) stops the run at the fault with a report of its own
# instead of the test's failure line. That report is a failure line too, but
# only in the logs after --run: a compiler message that quotes such a text is
# a failed build, never a kill. The reports taken: UndefinedBehaviorSanitizer
# ("<file>:<line>:<column>: runtime error: ..."), the C library's fortify
# check ("*** buffer overflow detected ***: terminated", exit 134), and
# AddressSanitizer and LeakSanitizer ("==<pid>==ERROR: AddressSanitizer: ...").
mv_san='^[^ ]+: runtime error: |^\*\*\* buffer overflow detected \*\*\*: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer: '

mv_init() {
	if [ -z "${MV_FAIL:-}" ]; then
		echo "mutant-verdict: the runner declares no failure-line shape (MV_FAIL)"
		exit 2
	fi
	mv_total=0 mv_killed=0 mv_survived=0 mv_aborted=0
	mv_logs=$(mktemp -d "$PWD/mutant.logs.XXXXXX") || exit 2
}

# mv_keep <name> <second header line> <log>...: the kept log's path in mv_kept
mv_keep() {
	mv_total=$((mv_total + 1))
	mv_kept=$mv_logs/$mv_total.log
	{
		echo "mutant $1"
		echo "$2"
		shift 2
		for mv_f in "$@"; do
			[ "$mv_f" != --run ] && [ -f "$mv_f" ] || continue
			echo "== $(basename "$mv_f")"
			cat "$mv_f"
		done
	} > "$mv_kept"
}

mv_judge() {
	mv_n=$1 mv_rc=$2
	shift 2
	mv_keep "$mv_n" "exit $mv_rc" "$@"
	if [ "$mv_rc" = 0 ]; then
		echo "SURVIVED $mv_n"
		mv_survived=$((mv_survived + 1))
		return
	fi
	mv_line= mv_run=
	for mv_f in "$@"; do
		[ "$mv_f" = --run ] && mv_run=1
		[ "$mv_f" != --run ] && [ -f "$mv_f" ] || continue
		# -a: a log with a stray non-text byte is still read line by line;
		# a linker's line ("<file>:<line>: undefined reference to ...") is
		# a failed build, whatever the tool's own shape
		mv_line=$(LC_ALL=C grep -a -v -E -- '^[^ ]+:[0-9]+: (undefined reference to|multiple definition of) ' "$mv_f" |
			LC_ALL=C grep -a -m 1 -E -- "$MV_FAIL" | cut -c1-200)
		[ -z "$mv_line" ] || break
	done
	# no line of the tool's own: a sanitizer's report in the run's output
	if [ -z "$mv_line" ] && [ -n "$mv_run" ]; then
		mv_in=
		for mv_f in "$@"; do
			[ "$mv_f" = --run ] && mv_in=1
			[ -n "$mv_in" ] && [ "$mv_f" != --run ] && [ -f "$mv_f" ] || continue
			mv_line=$(LC_ALL=C grep -a -m 1 -E -- "$mv_san" "$mv_f" | cut -c1-200)
			[ -z "$mv_line" ] || break
		done
	fi
	if [ -n "$mv_line" ]; then
		echo "killed   $mv_n :: $mv_line"
		mv_killed=$((mv_killed + 1))
	else
		echo "ABORTED  $mv_n (exit $mv_rc, no failure line; log: $mv_kept)"
		mv_aborted=$((mv_aborted + 1))
	fi
}

mv_abort() {
	mv_n=$1 mv_why=$2
	shift 2
	mv_keep "$mv_n" "aborted: $mv_why" "$@"
	echo "ABORTED  $mv_n ($mv_why; log: $mv_kept)"
	mv_aborted=$((mv_aborted + 1))
}

mv_summary() {
	echo "mutant logs: $mv_logs"
	echo "$mv_killed of $mv_total mutants killed, $mv_survived survived, $mv_aborted aborted${1:-}"
	[ "$mv_total" -gt 0 ] && [ "$mv_survived" -eq 0 ] && [ "$mv_aborted" -eq 0 ]
}
