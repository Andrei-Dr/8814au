#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail (a failed check or
# a sanitizer report). A mutant that survives means that rule is not tested;
# a pattern that no longer matches the header is an error too, so this list
# cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
iters=${MUTANT_ITERS:-20000}
H=rtw_mgnt_agg.h
# a kill counts only with a failure line the harness prints: main.c:46
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc/$H" "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$H"
	if cmp -s "$inc/$H" "$tmp/$H"; then
		mv_abort "$name" "STALE: the pattern does not match $H"
		return
	fi
	# a changed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# A change to the model instead of the header: one of the things the model
# takes from the driver (see the source checks in the Makefile) is left out,
# and the run must fail. Each entry: name | the macro that leaves it out.
mutant_model() {
	name=$1 def=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	if ! make -s OUT="$tmp/t" WARN="-w -D$def" "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

mutant "offsets not rounded to 8 bytes" \
	's/return \(v \+ 7\) & ~\(u32\)7;/return v;/'
mutant "second frame counted without its descriptor" \
	's/rtw_mgnt_agg_rnd8\(first_off \+ len\) \+ desc \+ len\) <= size/rtw_mgnt_agg_rnd8(first_off + len) + len) <= size/'
mutant "first packet end taken from the unrounded tail" \
	's/l->bulk_end = \(rtw_mgnt_agg_rnd8\(l->tail\) \/ bulk \+ 1\) \* bulk;/l->bulk_end = (l->tail \/ bulk + 1) * bulk;/'
mutant "first descriptor counted in its packet" \
	's/l->tail = first_off \+ len;\n\tl->desc_cnt = 0;/l->tail = first_off + len;\n\tl->desc_cnt = 1;/'
mutant "first packet ends where it starts" \
	's/l->bulk_end = \(rtw_mgnt_agg_rnd8\(l->tail\) \/ bulk \+ 1\) \* bulk;/l->bulk_end = (rtw_mgnt_agg_rnd8(l->tail) \/ bulk) * bulk;/'
mutant "further frame fits without its descriptor" \
	's/rtw_mgnt_agg_layout_next\(l\) \+ desc \+ len\) <= size/rtw_mgnt_agg_layout_next(l) + len) <= size/'
mutant "frame added without its descriptor" \
	's/l->tail = rtw_mgnt_agg_layout_next\(l\) \+ desc \+ len;/l->tail = rtw_mgnt_agg_layout_next(l) + len;/'
mutant "one frame more than the transfer may carry" \
	's/if \(frames >= max_frames\)/if (frames > max_frames)/'
mutant "descriptor at the packet end counted in the packet before" \
	's/if \(next < l->bulk_end\) \{/if (next <= l->bulk_end) {/'
mutant "one descriptor more than a packet may start" \
	's/if \(\+\+l->desc_cnt == desc_per_pkt\)/if (++l->desc_cnt > desc_per_pkt)/'
mutant "descriptor count kept across packets" \
	's/\} else \{\n\t\tl->desc_cnt = 0;/} else {/'
mutant "later packet ends where it starts" \
	's/l->bulk_end = \(next \/ bulk \+ 1\) \* bulk;/l->bulk_end = (next \/ bulk) * bulk;/'
mutant "transfer within one frame's room counted as backlog" \
	's/return tail > one \? tail - one : 0;/return tail - one;/'
mutant "shared transfers add nothing to the backlog" \
	's/return tail > one \? tail - one : 0;/return 0;/'
mutant "backlog one byte past its bound" \
	's/return over >= free \* one;/return over > free * one;/'
mutant "waiting frames taken one buffer early" \
	's/return free >= wake && over <= \(free - wake\) \* one;/return free + 1 >= wake \&\& over <= (free - wake) * one;/'
mutant "waiting frames taken at the bound" \
	's/over <= \(free - wake\) \* one;/over <= free * one;/'
mutant "waiting frames taken one byte late" \
	's/over <= \(free - wake\) \* one;/over < (free - wake) * one;/'
mutant "frame passes the frames that wait" \
	's/static inline bool rtw_mgnt_agg_pend\(bool active, bool full\)\n\{\n\treturn active \|\| full;/static inline bool rtw_mgnt_agg_pend(bool active, bool full)\n{\n\treturn full;/'
mutant "frame placed in a full backlog" \
	's/static inline bool rtw_mgnt_agg_pend\(bool active, bool full\)\n\{\n\treturn active \|\| full;/static inline bool rtw_mgnt_agg_pend(bool active, bool full)\n{\n\treturn active;/'
mutant "frame waits for a netdev that is closing" \
	's/static inline bool rtw_mgnt_agg_pend_wait\(bool running\)\n\{\n\treturn running;/static inline bool rtw_mgnt_agg_pend_wait(bool running)\n{\n\treturn true;/'
mutant_model "frames of a closing netdev dropped while the tasklet holds one" M_MUTANT_PURGE_NOWAIT
mutant "frames that wait are never taken" \
	's/return active && !draining && \(take \|\| !can_tx\);/return false;/'
mutant "frames wait for a device that stopped" \
	's/return active && !draining && \(take \|\| !can_tx\);/return active \&\& !draining \&\& take;/'
mutant "frames that wait taken one buffer at a time" \
	's/return active && !draining && \(take \|\| !can_tx\);/return active \&\& !draining;/'
mutant "tasklet started for the frames it is placing" \
	's/return active && !draining && \(take \|\| !can_tx\);/return active \&\& (take || !can_tx);/'
mutant_model "tasklet returns without a last look at the frames that wait" M_MUTANT_NO_LAST_LOOK
mutant "frames wait past their bound" \
	's/return len >= max \|\| \(len && bytes \+ add > max_bytes\);/return len > max || (len \&\& bytes + add > max_bytes);/'
mutant "frames that wait hold any amount of memory" \
	's/return len >= max \|\| \(len && bytes \+ add > max_bytes\);/return len >= max;/'
mutant "frames wait one byte past their bound in memory" \
	's/return len >= max \|\| \(len && bytes \+ add > max_bytes\);/return len >= max || (len \&\& bytes + add > max_bytes + 1);/'
mutant "frame that arrives alone is counted as too many" \
	's/return len >= max \|\| \(len && bytes \+ add > max_bytes\);/return len >= max || bytes + add > max_bytes;/'
mutant "netdev queue stopped at the bound never runs again" \
	's/return len <= max \/ 2 && bytes <= max_bytes \/ 2;/return false;/'
mutant "netdev queue runs again at the bound" \
	's/return len <= max \/ 2 && bytes <= max_bytes \/ 2;/return len <= max \&\& bytes <= max_bytes \/ 2;/'
mutant "netdev queue runs again at the bound in memory" \
	's/return len <= max \/ 2 && bytes <= max_bytes \/ 2;/return len <= max \/ 2;/'
mutant "frame kept at a gap of exactly the hold" \
	's/return hold_ns && gap_ns < hold_ns;/return hold_ns \&\& gap_ns <= hold_ns;/'
mutant "second transfer opened while one collects" \
	's/if \(open != RTW_MON_AGG_CLOSED\)\n\t\treturn RTW_MON_AGG_CLOSED;\n\tif \(out > inflight\)/if (out > inflight)/'
mutant "collects behind one transfer too few" \
	's/if \(out > inflight\)/if (out >= inflight)/'
mutant "kept for company unasked" \
	's/return hold \? RTW_MON_AGG_HELD : RTW_MON_AGG_CLOSED;/return RTW_MON_AGG_HELD;/'
mutant "never kept for company" \
	's/return hold \? RTW_MON_AGG_HELD : RTW_MON_AGG_CLOSED;/return RTW_MON_AGG_CLOSED;/'
mutant "kept for company although transfers are in flight" \
	's/if \(out > inflight\)\n\t\treturn RTW_MON_AGG_INFLIGHT;\n\treturn hold \? RTW_MON_AGG_HELD : RTW_MON_AGG_CLOSED;/if (hold)\n\t\treturn RTW_MON_AGG_HELD;\n\treturn out > inflight ? RTW_MON_AGG_INFLIGHT : RTW_MON_AGG_CLOSED;/'
mutant "stranded transfer never sent" \
	's/return open == RTW_MON_AGG_INFLIGHT && !inflight;/return false;/'
mutant "kept transfer sent at once as stranded" \
	's/return open == RTW_MON_AGG_INFLIGHT && !inflight;/return !inflight;/'
mutant "transfer behind transfers in flight sent at once" \
	's/return open == RTW_MON_AGG_INFLIGHT && !inflight;/return open == RTW_MON_AGG_INFLIGHT;/'
mutant "waiting frames wait for room with nothing in flight" \
	's/return room \|\| \(!inflight && !full\);/return room;/'
mutant "waiting frames taken at every buffer that comes back" \
	's/return room \|\| \(!inflight && !full\);/return room || !full;/'
mutant "full backlog taken for room with nothing in flight" \
	's/return room \|\| \(!inflight && !full\);/return room || !inflight;/'
mutant "returned buffer ends a hold" \
	's/static inline bool rtw_mgnt_agg_return_sends\(u32 open\)\n\{\n\treturn open == RTW_MON_AGG_INFLIGHT;/static inline bool rtw_mgnt_agg_return_sends(u32 open)\n{\n\treturn open != RTW_MON_AGG_CLOSED;/'
mutant "returned buffer sends nothing" \
	's/static inline bool rtw_mgnt_agg_return_sends\(u32 open\)\n\{\n\treturn open == RTW_MON_AGG_INFLIGHT;/static inline bool rtw_mgnt_agg_return_sends(u32 open)\n{\n\treturn false;/'
mutant "timer sends a transfer that is not its own" \
	's/if \(open != RTW_MON_AGG_HELD\)\n\t\treturn RTW_MGNT_AGG_TIMEOUT_NONE;/if (open == RTW_MON_AGG_CLOSED)\n\t\treturn RTW_MGNT_AGG_TIMEOUT_NONE;/'
mutant "timer sends with transmission off" \
	's/return can_tx \? RTW_MGNT_AGG_TIMEOUT_SEND : RTW_MGNT_AGG_TIMEOUT_DROP;/return RTW_MGNT_AGG_TIMEOUT_SEND;/'
mutant "timer drops with transmission on" \
	's/return can_tx \? RTW_MGNT_AGG_TIMEOUT_SEND : RTW_MGNT_AGG_TIMEOUT_DROP;/return RTW_MGNT_AGG_TIMEOUT_DROP;/'
mutant "timer does nothing" \
	's/return can_tx \? RTW_MGNT_AGG_TIMEOUT_SEND : RTW_MGNT_AGG_TIMEOUT_DROP;/return RTW_MGNT_AGG_TIMEOUT_NONE;/'

mv_summary
