#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the model check can fail: break the RX walk hold in a scratch
# copy of os_dep/linux/usb_ops_linux.c, one way at a time, and require
# "make check" there to fail. A mutant that survives means that part is not
# checked; a pattern that no longer matches is an error too, so this list
# cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
osdep=${OSDEP:-../../os_dep/linux}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the model's failure line: a scenario that fails
# (model.c:655 and :684 print "FAIL <scenario> (timeouts <n>, wakes lost
# <n>): ...", model.c:770 "FAIL self-check: ...") or steps the model refuses
# (model.c:87 prints "model: <function>: <what> (step <step>)"); its other
# messages (model.c:79, steps not found; :94 and :715-725, the model's
# capacity) and its silent exit(3) on a state space that does not fit
# (model.c:351, :369, :637, :663) are not kills
MV_FAIL='^FAIL [^:]+ \(timeouts [0-9]+, wakes lost [0-9]+\): |^FAIL self-check: |^model: [^ ]+: .* \(step [^)]*\)$'
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" OSDEP=. STRIP=./strip-comments.awk check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile model.c extract.awk ../strip-comments.awk "$osdep"/usb_ops_linux.c "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	cp "$tmp/usb_ops_linux.c" "$tmp/usb_ops_linux.c.orig"
	LC_ALL=C perl -0pi -e "$subst" "$tmp/usb_ops_linux.c"
	if cmp -s "$tmp/usb_ops_linux.c.orig" "$tmp/usb_ops_linux.c"; then
		mv_abort "$name" "STALE: the pattern does not match usb_ops_linux.c"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

W='clear_bit_unlock\(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags\);\n'
Q='\tif \(waitqueue_active\(&precvpriv->rx_walk_wq\)\)\n\t\twake_up\(&precvpriv->rx_walk_wq\);\n'

# the end of a walk
mutant "a walk's end looks at the queue with no barrier after its clear" \
	"s/(\t$W)\tsmp_mb\(\);\n($Q)/\$1\$2/"
mutant "a walk's end has smp_mb__before_atomic() for its barrier" \
	"s/(\t$W)\tsmp_mb\(\);\n($Q)/\$1\tsmp_mb__before_atomic();\n\$2/"
mutant "a walk's end wakes nobody" \
	"s/(\t$W\tsmp_mb\(\);\n)$Q/\$1/"
mutant "a walk's end wakes before it gives up the walker bit" \
	"s/(\t$W)(\tsmp_mb\(\);\n)($Q)/\$2\$3\$1/"
mutant "a walk's end wakes only with the hold bit set (a release clears it under a sleeper)" \
	's/\tif \(waitqueue_active\(&precvpriv->rx_walk_wq\)\)\n/\tif (test_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags))\n/'
mutant "a walk's end never wakes a sleeper (it wakes only an empty queue)" \
	's/\tif \(waitqueue_active\(&precvpriv->rx_walk_wq\)\)\n/\tif (!waitqueue_active(&precvpriv->rx_walk_wq))\n/'
mutant "the poll ends its walk without the wake" \
	's/(\trtw_recv_poll_frame_flush\(precvpriv\);\n)\tusb_rx_walk_end\(precvpriv\);\n/$1\tclear_bit_unlock(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags);\n/'
mutant "the tasklet ends its walk without the wake" \
	's/(#endif\n\t\}\n\trtw_rcu_read_unlock\(\);\n)\tusb_rx_walk_end\(precvpriv\);\n\}/$1\tclear_bit_unlock(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags);\n}/'

# the holder
mutant "a release does not wake a holder that waits" \
	's/\twake_up\(&precvpriv->rx_walk_wq\);\n(\tif \(!RTW_CANNOT_RX\(padapter\) && !skb_queue_empty)/$1/'
mutant "a holder polls with a sleep again" \
	's/\t\twait_event_hrtimeout\(precvpriv->rx_walk_wq,\n[^\n]*\n[^\n]*RTW_RX_WALK_WAIT_NS\)\);\n/\t\trtw_msleep_os(1);\n/'
mutant "a holder waits for the hold bit clear" \
	's/(wait_event_hrtimeout\(precvpriv->rx_walk_wq,\n\t+ +)!test_bit\(RTW_RX_URB_WALKING,/$1!test_bit(RTW_RX_URB_HOLD,/'
mutant "a holder waits for the walker bit set" \
	's/(wait_event_hrtimeout\(precvpriv->rx_walk_wq,\n\t+ +)!test_bit\(RTW_RX_URB_WALKING,/$1test_bit(RTW_RX_URB_WALKING,/'

# the bound of the wait: in real time, at most what the sleep it replaced slept
mutant "a holder waits with no timeout at all" \
	's/wait_event_hrtimeout\(precvpriv->rx_walk_wq,/wait_event(precvpriv->rx_walk_wq,/'
mutant "the wait arms no timer (KTIME_MAX)" \
	's/ktime_set\(0, RTW_RX_WALK_WAIT_NS\)/KTIME_MAX/'
mutant "the wait's bound is MAX_SCHEDULE_TIMEOUT" \
	's/(#define RTW_RX_WALK_WAIT_NS\t+)\(2 \* NSEC_PER_MSEC\)/$1MAX_SCHEDULE_TIMEOUT/'
mutant "the wait is bounded in jiffies again" \
	's/wait_event_hrtimeout\((precvpriv->rx_walk_wq,\n[^\n]*\n\t+ +)ktime_set\(0, RTW_RX_WALK_WAIT_NS\)\)/wait_event_timeout($1msecs_to_jiffies(1) + 1)/'
mutant "the wait's bound is 20 ms" \
	's/(#define RTW_RX_WALK_WAIT_NS\t+)\(2 \* NSEC_PER_MSEC\)/$1(20 * NSEC_PER_MSEC)/'

mv_summary
