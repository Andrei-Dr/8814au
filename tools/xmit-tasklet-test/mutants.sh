#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: change one step at a time in a scratch copy
# of the driver source the test is cut from, and require the source check
# (make tasklet-sites) or the test run to fail. A mutant that survives means
# that step is not tested; one that only fails to build proves nothing and
# counts as not killed; a pattern that no longer matches its file is an error
# too, so this list cannot silently rot.
#
# Each entry: name | file, relative to the driver tree | perl substitution
# applied to the whole file.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
root=${ROOT:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line: the test's (main.c:47 prints
# "<file>:<line>: <check>") or the source check's (every rule of "make
# tasklet-sites", Makefile:42-67, prints "tasklet-sites: <what>")
MV_FAIL='^main\.c:[0-9]+: |^tasklet-sites: '
. ../lib/mutant-verdict.sh
mv_init

FILES="include/rtw_xmit.h core/rtw_xmit.c hal/rtl8814a/usb/rtl8814au_xmit.c hal/rtl8814a/usb/usb_ops_linux.c"

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/include" "$tmp/core" "$tmp/hal/rtl8814a/usb" "$tmp/gen" || exit 2
	for f in $FILES; do
		cp "$root/$f" "$tmp/$f" || exit 2
	done
}

mk() {
	make -s INC="$tmp/include" CORE="$tmp/core" USB="$tmp/hal/rtl8814a/usb" GEN="$tmp/gen" OUT="$tmp/t" "$@"
}

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$root/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	mk tasklet-sites >"$tmp/sites.log" 2>&1
	rc=$?
	if [ "$rc" != 0 ]; then
		mv_judge "$name" "$rc" "$tmp/sites.log"
		return
	fi
	if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" >"$1" 2>&1' "$tmp/t" "$tmp/run.log" 2>/dev/null
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the baseline first: a scratch copy that fails without a mutation would "kill" every mutant
scratch
if ! mk tasklet-sites >"$tmp/sites.log" 2>&1 || ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 ||
   ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "BASELINE the scratch copy fails without a mutation (see $tmp/sites.log, $tmp/build.log, $tmp/run.log)"
	exit 2
fi

T=hal/rtl8814a/usb/usb_ops_linux.c
X=core/rtw_xmit.c
R=include/rtw_xmit.h
U=hal/rtl8814a/usb/rtl8814au_xmit.c

mutant "data loop entered with no frame queued" $T \
	's/\tif \(!pending\)\n\t\treturn;\n//'
mutant "left with frames queued" $T \
	's/\tif \(!pending\)\n\t\treturn;\n/\tif (pending)\n\t\treturn;\n/'
mutant "left always" $T \
	's/\tif \(!pending\)\n\t\treturn;\n/\treturn;\n/'
mutant "left ahead of the injected frames that wait" $T \
	's/(\trtw_mon_pend_drain\(padapter\);\n)(.*?)(\t_enter_critical_bh\(&pxmitpriv->lock, &irqL\);\n\tpending = rtw_txframes_pending\(padapter\);\n\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);\n\tif \(!pending\)\n\t\treturn;\n)/$3$1$2/s'
mutant "left ahead of the injected frames that collected" $T \
	's/(#ifdef CONFIG_USB_TX_AGGREGATION\n\trtl8814au_mgnt_agg_flush\(padapter\);\n#endif\n)(.*?)(\t_enter_critical_bh\(&pxmitpriv->lock, &irqL\);\n\tpending = rtw_txframes_pending\(padapter\);\n\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);\n\tif \(!pending\)\n\t\treturn;\n)/$3$1$2/s'
mutant "left with the mark set" $T \
	's/(\tif \(!pending\)\n\t\treturn;\n)(.*?)(\tWRITE_ONCE\(pxmitpriv->xmit_draining, 1\);\n)/$2$3$1/s'
mutant "data loop without the mark" $T \
	's/\tWRITE_ONCE\(pxmitpriv->xmit_draining, 1\);\n//'
mutant "mark left set behind the data loop" $T \
	's/\tsmp_store_release\(&pxmitpriv->xmit_draining, 0\);\n//'
mutant "frames sent while transmission is blocked" $T \
	's/\t\tif \(rtw_xmit_ac_blocked\(padapter\) == _TRUE\)\n\t\t\tbreak;\n//'
mutant "frames sent while transmission is off" $T \
	's/\t\tif \(RTW_CANNOT_TX\(padapter\)\) \{\n(.*?)\t\t\tbreak;\n\t\t\}\n//s'
mutant "data loop ends behind the first transfer" $T \
	's/\t\tif \(ret == _FALSE\)\n\t\t\tbreak;\n/\t\tbreak;\n/'
mutant "injected frames that wait not placed" $T \
	's/\trtw_mon_pend_drain\(padapter\);\n//'

mutant "queues tested without the xmit lock" $T \
	's/\t_enter_critical_bh\(&pxmitpriv->lock, &irqL\);\n(\tpending = rtw_txframes_pending\(padapter\);\n)\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);\n/$1/'
mutant "queues tested after the xmit lock is given back" $T \
	's/(\tpending = rtw_txframes_pending\(padapter\);\n)(\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);\n)/$2$1/'
mutant "queues tested before the xmit lock is taken" $T \
	's/(\t_enter_critical_bh\(&pxmitpriv->lock, &irqL\);\n)(\tpending = rtw_txframes_pending\(padapter\);\n)/$2$1/'
mutant "left with the xmit lock held" $T \
	's/(\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);\n)(\tif \(!pending\)\n\t\treturn;\n)/$2$1/'
mutant "data loop entered with the xmit lock held" $T \
	's/\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);\n\tif \(!pending\)\n\t\treturn;\n/\tif (!pending) {\n\t\t_exit_critical_bh(\&pxmitpriv->lock, \&irqL);\n\t\treturn;\n\t}\n/'
mutant "xmit tasklet set up to run another function" $U \
	's/(tasklet_init\(&pxmitpriv->xmit_tasklet,\n[ \t]+)rtl8814au_xmit_tasklet,/$1rtl8814au_xmit_tasklet_nolock,/'
# what the exit rests on
mutant "queue test misses the background queue" $X \
	's/\t\t\(_rtw_queue_empty\(&pxmitpriv->bk_pending\) == _FALSE\) \|\|\n//'
mutant "five hwxmits" $R \
	's/#define HWXMIT_ENTRY\t4/#define HWXMIT_ENTRY\t5/'
mutant "a hwxmit on a queue the test does not read" $X \
	's/hwxmits\[3\] \.sta_queue = &pxmitpriv->bk_pending;\n\t\} else \{/hwxmits[3] .sta_queue = \&pxmitpriv->bm_pending;\n\t} else {/'
mutant "data loop takes frames from another set of queues" $U \
	's/\t\tpxmitframe = rtw_dequeue_xframe\(pxmitpriv, pxmitpriv->hwxmits, pxmitpriv->hwxmit_entry\);/\t\tpxmitframe = rtw_dequeue_xframe(pxmitpriv, pxmitpriv->hwxmits, 5);/'
mutant "data loop takes frames from a second source" $U \
	's/(\t\tpxmitframe = rtw_dequeue_xframe\(pxmitpriv, pxmitpriv->hwxmits, pxmitpriv->hwxmit_entry\);\n)/$1\t\tif (pxmitframe == NULL)\n\t\t\tpxmitframe = rtw_dequeue_xframe(pxmitpriv, pxmitpriv->hwxmits, 1);\n/'
mutant "data loop takes frames from another set of queues, the call wrapped" $U \
	's/\t\tpxmitframe = rtw_dequeue_xframe\(pxmitpriv, pxmitpriv->hwxmits, pxmitpriv->hwxmit_entry\);/\t\tpxmitframe = rtw_dequeue_xframe(pxmitpriv,\n\t\t\t\t\t\t pxmitpriv->hwxmits, 5);/'

# the read section a free's grace period waits for
mutant "data loop outside the read section" $T \
	's/\trtw_rcu_read_lock\(\);\n\twhile \(1\) \{\n/\twhile (1) {\n/'
mutant "read section left open" $T \
	's/(\t\tif \(ret == _FALSE\)\n\t\t\tbreak;\n\n\t\}\n)\trtw_rcu_read_unlock\(\);\n/$1/'
mutant "read section closed before the data loop" $T \
	's/\trtw_rcu_read_lock\(\);\n\twhile \(1\) \{\n/\trtw_rcu_read_lock();\n\trtw_rcu_read_unlock();\n\twhile (1) {\n/'

mv_summary
