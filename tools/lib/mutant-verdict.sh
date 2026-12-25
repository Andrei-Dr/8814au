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
#             build that failed, a pattern that no longer matches its file);
# - TIMEOUT:  a run the time limit ended with no failure line (below).
# The log of every judged mutant is kept, with its name and its exit (or why
# it aborted) on top, in a directory made beside the runner
# (mutant.logs.XXXXXX, which git ignores). mv_summary prints that directory
# and the count line "K of M mutants killed, S survived, A aborted" (with
# ", T timed out" when a run timed out), and returns non-zero when a mutant
# survived, aborted or timed out, or when there was none.
#
#   mv_init                         once, in the tool's directory, MV_FAIL set
#   mv_judge <name> <exit> <log>... [--run <log>...]
#                                   the run's exit code and its log files;
#                                   the logs after --run hold only the output
#                                   of the test program's own run
#   mv_abort <name> <why> [<log>...]
#   mv_judge_all <rows> [<names>]   many verdicts at once (below)
#   mv_summary [<suffix>]           the suffix goes at the end of the count line
#
# mv_judge_all is for a runner whose one process runs every mutant and
# writes their results (one per mutant, in order) to the file <rows>, a line
# each of three fields parted by a tab:
#   <name> <exit> <log>      the run's exit code and its one log (text lines)
#   <name> -abort <why> [<log>]  what mv_abort <name> <why> [<log>] takes
#   <name> -none             no result (as a mutant past the last line, below)
# Each line gets the verdict, the line printed and the log kept that
# mv_judge <name> <exit> <log> (or mv_abort) gives it, in one awk for all of
# them instead of a few processes each. <names>: the names of every mutant
# of the run, one a line, in the same order; a mutant past the last line of
# <rows> has no result: ABORTED ("no result: its run ended before it"), or
# TIMEOUT when the time limit ended that run. The lines of <rows> are results
# that came before the limit, so none of them is taken as after it. Such a
# runner has its one process write the time (date +%s) into the file
# $mv_mark after each mutant, so that the limit counts from the last result.
# The failure-line shape is read as awk reads an extended regular expression.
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
#
# The time limit. The runner runs each mutant itself, then asks for the
# verdict; a test that never exits (a sanitizer's report printed, then
# threads left waiting on each other) would hold the run with no verdict.
# mv_init starts one watchdog beside the runner: when no verdict has come for
# MV_LIMIT seconds (600 unless the environment or the runner sets it before
# mv_init; the time from mv_init to the first verdict counts too), it ends
# every process under the runner's shell (TERM, then KILL 2 s later), not the
# runner itself and not by process group: under "make mutants" the runner
# shares its group with make and whatever ran make. The run the runner was in
# then returns non-zero, and the next verdict is taken as after the limit:
# - a failure line already in its logs (as above): killed on that line,
#   "(after the time limit)" beside it;
# - none: TIMEOUT, never a kill; the count line adds ", T timed out" and
#   mv_summary returns non-zero.
# The watchdog ends when the runner's shell is gone or at mv_summary.

# mv_watch <runner's pid> <logs directory> <limit>: the watchdog's loop
mv_watch() {
	set +eu
	while kill -0 "$1" 2>/dev/null; do
		sleep 1
		mv_last=$(cat "$2/.mark" 2>/dev/null)
		[ -n "$mv_last" ] && [ $(($(date +%s) - mv_last)) -ge "$3" ] || continue
		# every process whose line of parents reaches the runner's shell
		# without passing through this watchdog
		mv_self=$(cat "$2/.watchdog" 2>/dev/null)
		mv_pids=$(ps -A -o pid= -o ppid= | awk -v top="$1" -v self="$mv_self" '
			{ parent[$1] = $2 }
			END {
				for (p in parent) {
					q = p
					for (n = 0; n < 4096 && q != self && (q in parent) && parent[q] != q; n++) {
						q = parent[q]
						if (q == top) { print p; break }
					}
				}
			}')
		: > "$2/.timedout"
		if [ -n "$mv_pids" ]; then
			kill -s TERM $mv_pids 2>/dev/null
			sleep 2
			kill -s KILL $mv_pids 2>/dev/null
		fi
		date +%s > "$2/.mark"
	done
}

mv_init() {
	if [ -z "${MV_FAIL:-}" ]; then
		printf '%s\n' "mutant-verdict: the runner declares no failure-line shape (MV_FAIL)"
		exit 2
	fi
	mv_limit=${MV_LIMIT:-600}
	case $mv_limit in
	'' | 0* | *[!0-9]*)
		printf '%s\n' "mutant-verdict: MV_LIMIT is not a positive number of seconds: $mv_limit"
		exit 2
		;;
	esac
	mv_total=0 mv_killed=0 mv_survived=0 mv_aborted=0 mv_timedout=0
	mv_logs=$(mktemp -d "$PWD/mutant.logs.XXXXXX") || exit 2
	mv_mark=$mv_logs/.mark
	date +%s > "$mv_logs/.mark"
	# started from a subshell, so that it is no job of the runner's shell:
	# its end at mv_summary prints no job notice behind the count line
	(mv_watch "$$" "$mv_logs" "$mv_limit" </dev/null >/dev/null 2>&1 & echo "$!" > "$mv_logs/.watchdog")
	mv_wd=$(cat "$mv_logs/.watchdog")
}

# mv_late: whether the watchdog ended the run this verdict is on (and the
# note taken)
mv_late() {
	[ -f "$mv_logs/.timedout" ] || return 1
	rm -f "$mv_logs/.timedout"
}

# mv_keep <name> <second header line> <log>...: the kept log's path in mv_kept
mv_keep() {
	date +%s > "$mv_logs/.mark"
	mv_total=$((mv_total + 1))
	mv_kept=$mv_logs/$mv_total.log
	{
		printf '%s\n' "mutant $1"
		printf '%s\n' "$2"
		shift 2
		for mv_f in "$@"; do
			[ "$mv_f" != --run ] && [ -f "$mv_f" ] || continue
			printf '%s\n' "== $(basename "$mv_f")"
			cat "$mv_f"
		done
	} > "$mv_kept"
}

mv_judge() {
	mv_n=$1 mv_rc=$2
	shift 2
	mv_to=
	mv_late && mv_to=" (after the time limit)"
	mv_keep "$mv_n" "exit $mv_rc$mv_to" "$@"
	if [ -z "$mv_to" ] && [ "$mv_rc" = 0 ]; then
		printf '%s\n' "SURVIVED $mv_n"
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
		printf '%s\n' "killed   $mv_n :: $mv_line$mv_to"
		mv_killed=$((mv_killed + 1))
	elif [ -n "$mv_to" ]; then
		printf '%s\n' "TIMEOUT  $mv_n (no failure line when the limit of $mv_limit s ended the run; log: $mv_kept)"
		mv_timedout=$((mv_timedout + 1))
	else
		printf '%s\n' "ABORTED  $mv_n (exit $mv_rc, no failure line; log: $mv_kept)"
		mv_aborted=$((mv_aborted + 1))
	fi
}

mv_abort() {
	mv_n=$1 mv_why=$2
	shift 2
	if mv_late; then
		mv_keep "$mv_n" "aborted: $mv_why (after the time limit)" "$@"
		printf '%s\n' "TIMEOUT  $mv_n ($mv_why when the limit of $mv_limit s ended the run; log: $mv_kept)"
		mv_timedout=$((mv_timedout + 1))
		return
	fi
	mv_keep "$mv_n" "aborted: $mv_why" "$@"
	printf '%s\n' "ABORTED  $mv_n ($mv_why; log: $mv_kept)"
	mv_aborted=$((mv_aborted + 1))
}

mv_judge_all() {
	mv_late && mv_to=1 || mv_to=
	date +%s > "$mv_logs/.mark"
	# the verdict lines on stdout, the counters into .counts
	LC_ALL=C MV_FAIL_RE="$MV_FAIL" awk -F '\t' -v logs="$mv_logs" -v n0="$mv_total" \
		-v late="$mv_to" -v limit="$mv_limit" -v names="${2:-}" '
		# the log kept, read once: its first failure line (for judge()) in first
		function keep(name, head, lf,    line, base, r) {
			total++
			first = ""
			kept = logs "/" (n0 + total) ".log"
			print "mutant " name > kept
			print head > kept
			if (lf != "" && (r = (getline line < lf)) >= 0) {
				base = lf
				sub(/.*\//, "", base)
				print "== " base > kept
				for (; r > 0; r = (getline line < lf)) {
					print line > kept
					if (first == "" && line !~ /^[^ ]+:[0-9]+: (undefined reference to|multiple definition of) / && line ~ ENVIRON["MV_FAIL_RE"])
						first = substr(line, 1, 200)
				}
				close(lf)
			}
			close(kept)
		}
		function abort(name, why, lf) {
			keep(name, "aborted: " why, lf)
			print "ABORTED  " name " (" why "; log: " kept ")"
			aborted++
		}
		function judge(name, rc, lf) {
			keep(name, "exit " rc, lf)
			if (rc == "0") {
				print "SURVIVED " name
				survived++
				return
			}
			if (first != "") {
				print "killed   " name " :: " first
				killed++
			} else {
				print "ABORTED  " name " (exit " rc ", no failure line; log: " kept ")"
				aborted++
			}
		}
		function none(name) {
			if (late) {
				keep(name, "aborted: no result (after the time limit)", "")
				print "TIMEOUT  " name " (no result when the limit of " limit " s ended the run; log: " kept ")"
				timedout++
			} else
				abort(name, "no result: its run ended before it", "")
		}
		{
			rows++
			if ($2 == "-abort")
				abort($1, $3, $4)
			else if ($2 == "-none")
				none($1)
			else
				judge($1, $2, $3)
		}
		END {
			if (names != "") {
				i = 0
				while ((getline name < names) > 0)
					if (++i > rows)
						none(name)
				close(names)
			}
			printf "%d %d %d %d %d\n", total, killed, survived, aborted, timedout > (logs "/.counts")
		}' "$1" || return 2
	read -r mv_c1 mv_c2 mv_c3 mv_c4 mv_c5 < "$mv_logs/.counts" || return 2
	rm -f "$mv_logs/.counts"
	set -- "$mv_c1" "$mv_c2" "$mv_c3" "$mv_c4" "$mv_c5"
	mv_total=$((mv_total + $1)) mv_killed=$((mv_killed + $2)) mv_survived=$((mv_survived + $3))
	mv_aborted=$((mv_aborted + $4)) mv_timedout=$((mv_timedout + $5))
	date +%s > "$mv_logs/.mark"
}

mv_summary() {
	kill "$mv_wd" 2>/dev/null || :
	rm -f "$mv_logs/.mark" "$mv_logs/.watchdog" "$mv_logs/.timedout"
	mv_tail=
	[ "$mv_timedout" -eq 0 ] || mv_tail=", $mv_timedout timed out"
	printf '%s\n' "mutant logs: $mv_logs"
	printf '%s\n' "$mv_killed of $mv_total mutants killed, $mv_survived survived, $mv_aborted aborted$mv_tail${1:-}"
	[ "$mv_total" -gt 0 ] && [ "$mv_survived" -eq 0 ] && [ "$mv_aborted" -eq 0 ] && [ "$mv_timedout" -eq 0 ]
}
