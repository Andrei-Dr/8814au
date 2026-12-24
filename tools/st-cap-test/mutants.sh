#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of the driver's source, and require "make check" on that copy to fail.
# A mutant that survives means the rule is not held by anything; a pattern
# that no longer matches the source is an error too.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:47 prints
# "FAIL <function>:<line>: <check>"); the cut's "st_cap_types.h: no struct
# ..." and "st_cap_hdl.h: no session_tracker_cmd_hdl() body" (Makefile:40,
# :41 and :45) and a compiler error are a build that failed. The test is
# built with -fsanitize (Makefile:23), but the cap is held by the test's own
# count of the trackers (main.c:137), not by a sanitizer, so a sanitizer
# report alone is no kill
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_cmd.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/sta_info.h "$tmp/src/include/" || exit 2
}
# a removed rule may leave a variable set and unused: warnings are not the point here
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core WARN=-w check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# one make builds and runs: a build that fails has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

C=core/rtw_cmd.c
H=include/sta_info.h
# the tail of the cap's branch: what follows the session's fields there
TAIL='(\t\t\tst->status = ST_STATUS_CHECK;\n\t\t\trtw_list_insert_tail\(&st->list, phead\);\n\t\t\}\n)'

mutant "the cap is not tested: every unseen tuple allocates" $C \
	's/\t\t\tif \(n < SESSION_TRACKER_MAX_PER_STA\) \{\n/\t\t\tif (1) {\n/'
mutant "the cap lets one more in" $C \
	's/\t\t\tif \(n < SESSION_TRACKER_MAX_PER_STA\) \{\n/\t\t\tif (n <= SESSION_TRACKER_MAX_PER_STA) {\n/'
mutant "the walk does not count the trackers it passes" $C \
	's/\n\t\t\tn\+\+;\n\t\t\tplist = get_next\(plist\);\n/\n\t\t\tplist = get_next(plist);\n/'
mutant "a held tuple goes on to the cap's test" $C \
	's/\t\tcase ST_CMD_ADD:\n\t\t\tif \(st\)\n\t\t\t\tbreak;\n/\t\tcase ST_CMD_ADD:\n/'
mutant "at the cap the newest tracker is taken, not the oldest" $C \
	's/st = LIST_CONTAINOR\(get_next\(phead\), struct session_tracker, list\);/st = LIST_CONTAINOR(phead->prev, struct session_tracker, list);/'
mutant "the taken tracker stays where it was in the queue" $C \
	's/\t\t\trtw_list_delete\(&st->list\);\n(\t\t\tst->local_naddr = local_naddr;\n(?:[^\n]*\n){5})\t\t\trtw_list_insert_tail\(&st->list, phead\);\n\t\t\}\n/$1\t\t}\n/'
mutant "the taken tracker keeps the old session's local address" $C \
	's/(\t\t\trtw_list_delete\(&st->list\);\n)\t\t\tst->local_naddr = local_naddr;\n/$1/'
mutant "the taken tracker keeps the old session's local port" $C \
	's/(\t\t\trtw_list_delete\(&st->list\);\n\t\t\tst->local_naddr = local_naddr;\n)\t\t\tst->local_port = local_port;\n/$1/'
mutant "the taken tracker keeps the old session's remote address" $C \
	's/(\t\t\trtw_list_delete\(&st->list\);\n(?:[^\n]*\n){2})\t\t\tst->remote_naddr = remote_naddr;\n/$1/'
mutant "the taken tracker keeps the old session's remote port" $C \
	"s/\\t\\t\\tst->remote_port = remote_port;\\n(\\t\\t\\tst->set_time = rtw_get_current_time\\(\\);\\n)${TAIL}/\$1\$2/"
mutant "the taken tracker keeps the old session's time" $C \
	"s/\\t\\t\\tst->set_time = rtw_get_current_time\\(\\);\\n${TAIL}/\$1/"
mutant "the taken tracker keeps the old session's status" $C \
	's/\t\t\tst->status = ST_STATUS_CHECK;\n(\t\t\trtw_list_insert_tail\(&st->list, phead\);\n\t\t\}\n)/$1/'
mutant "an ADD or a DEL made for a session that is over acts on the entry" $C \
	's/if \(!rtw_sta_cmd_due\(sta, parm->session\) \|\| !\(sta->state & _FW_LINKED\)\)/if (!(sta->state & _FW_LINKED))/'
mutant "the cap is 5" $H \
	's/^#define SESSION_TRACKER_MAX_PER_STA 4$/#define SESSION_TRACKER_MAX_PER_STA 5/m'

rm -rf "$tmp"
mv_summary
