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
fail=0 total=0
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_cmd.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/sta_info.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core check >"$tmp/run.log" 2>&1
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
	total=$((total + 1))
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if passes; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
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
mutant "the cap is 5" $H \
	's/^#define SESSION_TRACKER_MAX_PER_STA 4$/#define SESSION_TRACKER_MAX_PER_STA 5/m'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
