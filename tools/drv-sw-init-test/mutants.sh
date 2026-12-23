#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: take one line of a step's taking back, or of
# rtw_init_drv_sw()'s, out of a scratch copy of the sources at a time, cut
# the functions out of that copy, rebuild both tests, and require a run to
# fail. A mutant that survives means
# that line is not tested; a pattern that no longer matches the source is an
# error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep/linux}
hal=${HAL:-../../hal}
only=${MUTANT_ONLY:-}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# a kill counts only with a test's failure line (main.c:114 prints
# "FAIL main.c:<line>: ", step_unwind.c:102 and sta_pool.c:42 "FAIL: "), or a
# sanitizer report, which names the fault (the tests are built with
# -fsanitize, Makefile:40, :42, :59 and :71); a full table of allocations
# (step_unwind.c:136) prints no failure line and comes out ABORTED
MV_FAIL='^FAIL(: | main\.c:[0-9]+: )'
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the cut-out headers are made in this directory: the real ones are made again by the next "make check"
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"; rm -f steps_extract.h init_extract.h pool_extract.h' EXIT
trap 'exit 130' HUP INT TERM

src() {
	case $1 in
	hal_usb.c) echo "$hal/hal_hci/$1" ;;
	xmit_linux.c|recv_linux.c|os_intfs.c) echo "$osdep/$1" ;;
	*) echo "$core/$1" ;;
	esac
}
scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/hal_hci" &&
	cp "$core"/rtw_cmd.c "$core"/rtw_recv.c "$core"/rtw_xmit.c "$core"/rtw_sta_mgt.c "$core"/rtw_pwrctrl.c \
		"$osdep"/xmit_linux.c "$osdep"/recv_linux.c "$osdep"/os_intfs.c "$tmp"/ &&
	cp "$hal"/hal_hci/hal_usb.c "$tmp"/hal_hci/
}
passes() {
	rm -f steps_extract.h init_extract.h pool_extract.h
	make -s CORE="$tmp" OSDEP="$tmp" HAL="$tmp" STEPS="$tmp/t" OUT="$tmp/m" POOL="$tmp/p" "$tmp/t" "$tmp/m" "$tmp/p" \
		>"$tmp/build.log" 2>&1 || return 2
	"$tmp/t" >"$tmp/run.log" 2>&1 || return 1
	"$tmp/m" >>"$tmp/run.log" 2>&1 || return 1
	"$tmp/p" >>"$tmp/run.log" 2>&1 || return 1
	return 0
}

# The scratch copy must pass before any line is taken out: a harness that
# fails by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	t=$tmp/$file
	case $file in hal_usb.c) t=$tmp/hal_hci/$file ;; esac
	perl -0pi -e "$subst" "$t"
	if cmp -s "$(src "$file")" "$t"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	case $rc in
	2) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	*) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	esac
}

mutant "cmd: the command buffer kept when the response buffer cannot be had" rtw_cmd.c \
	's/\t\trtw_mfree\(pcmdpriv->cmd_allocated_buf, MAX_CMDSZ \+ CMDBUFF_ALIGN_SZ\);\n(\t\tpcmdpriv->cmd_allocated_buf = NULL;\n)/$1/'
mutant "cmd: the pointer left on the command buffer that went back" rtw_cmd.c \
	's/\t\tpcmdpriv->cmd_allocated_buf = NULL;\n//'
mutant "evt: the step goes on without the queue of C2H events" rtw_cmd.c \
	's/\tif \(!pevtpriv->c2h_queue\)\n\t\tres = _FAIL;\n//'

mutant "recv: the frame block kept when the bus side fails" rtw_recv.c \
	's/\t\trtw_vmfree\(precvpriv->pallocated_frame_buf, NR_RECVFRAME \* sizeof\(union recv_frame\) \+ RXFRAME_ALIGN_SZ\);\n//'
mutant "recv: the free queue left on the frames that went back" rtw_recv.c \
	's/\t\t_rtw_init_listhead\(&precvpriv->free_recv_queue\.queue\);\n//'
mutant "usb: the URBs kept when one cannot be had" hal_usb.c \
	's/\t\tfor \(; i >= 0; i--\)\n\t\t\trtw_os_recvbuf_resource_free\(padapter, &precvbuf\[i\]\);\n//'
mutant "usb: the recv_buf array kept when a URB cannot be had" hal_usb.c \
	's/\t\trtw_mfree\(precvpriv->pallocated_recv_buf, NR_RECVBUFF \* sizeof\(struct recv_buf\) \+ 4\);\n(\t\tprecvpriv->pallocated_recv_buf = NULL;\n)/$1/'
mutant "usb: receive skbs preallocated for an init that has failed" hal_usb.c \
	's/(\t\tprecvpriv->precv_buf = NULL;\n)\t\tgoto take_back_int_in;\n/$1/'
mutant "usb: the URB of the interrupt endpoint kept" hal_usb.c \
	's/\n\tusb_free_urb\(precvpriv->int_in_urb\);\n/\n/'
mutant "usb: the buffer of the interrupt endpoint kept" hal_usb.c \
	's/\tif \(precvpriv->int_in_buf\)\n\t\trtw_mfree\(precvpriv->int_in_buf, ini_in_buf_sz\);\n(\tprecvpriv->int_in_buf = NULL;\n)/$1/'
mutant "xmit buffer: the URBs before the one that failed kept" xmit_linux.c \
	's/\t\t\t\twhile \(i-- > 0\) \{\n[^\n]*\n[^\n]*\n\t\t\t\t\}\n//'
mutant "xmit buffer: its memory kept when a URB cannot be had" xmit_linux.c \
	's/\t\t\t\t\trtw_os_xmit_resource_free\(padapter, pxmitbuf, alloc_sz, _FALSE\);\n//'
mutant "xmit: a block of the primary taken for the step's own" rtw_xmit.c \
	's/\n\tpxmitpriv->pallocated_xmitbuf = NULL;\n/\n/'
mutant "xmit: the data buffers that are whole not counted" rtw_xmit.c \
	's/\t\tnbuf\+\+;\n//'
mutant "xmit: the management buffers that are whole not counted" rtw_xmit.c \
	's/\t\tnext\+\+;\n//'
mutant "xmit: the command buffers that are whole not counted" rtw_xmit.c \
	's/\t\t\tncmd\+\+;\n//'
mutant "xmit: the command buffers kept" rtw_xmit.c \
	's/\t\tfor \(i = 0; i < ncmd; i\+\+\)\n[^\n]*\n//'
mutant "xmit: the frame block kept" rtw_xmit.c \
	's/\t\t\trtw_vmfree\(pxmitpriv->pallocated_frame_buf, [^\n]*\n//'
mutant "xmit: the array of data buffers kept" rtw_xmit.c \
	's/\t\t\trtw_vmfree\(pxmitpriv->pallocated_xmitbuf, [^\n]*\n//'
mutant "xmit: the block of management frames kept" rtw_xmit.c \
	's/\t\t\trtw_vmfree\(pxmitpriv->xframe_ext_alloc_addr, [^\n]*\n//'
mutant "xmit: the array of management buffers kept" rtw_xmit.c \
	's/\t\t\trtw_vmfree\(pxmitpriv->pallocated_xmit_extbuf, [^\n]*\n//'
mutant "xmit: the free queue left on the frames that went back" rtw_xmit.c \
	's/\t\t\t_rtw_init_listhead\(&pxmitpriv->free_xmit_queue\.queue\);\n//'
mutant "xmit: no table for the hardware queues goes unnoticed" rtw_xmit.c \
	's/\tif \(pxmitpriv->hwxmits == NULL\) \{\n\t\tres = _FAIL;\n\t\tgoto exit;\n\t\}\n//'

mutant "sta: the primary's stainfo block left in the copy" rtw_sta_mgt.c \
	's/\n\tpstapriv->pstainfo_buf = NULL;\n/\n/'
mutant "sta: the primary's AID table taken for the step's own" rtw_sta_mgt.c \
	's/\n\tpstapriv->sta_aid = NULL;\n/\n/'
mutant "sta: the primary's power-save bitmap taken for the step's own" rtw_sta_mgt.c \
	's/\n\tpstapriv->sta_dz_bitmap = NULL;\n/\n/'
mutant "sta: the primary's TIM bitmap left in the copy" rtw_sta_mgt.c \
	's/\n\tpstapriv->tim_bitmap = NULL;\n/\n/'
mutant "sta: the stainfo block kept" rtw_sta_mgt.c \
	's/\t\t\trtw_vmfree\(pstapriv->pallocated_stainfo_buf,\n[^\n]*\n//'
mutant "sta: the pointer left on the stainfo block that went back" rtw_sta_mgt.c \
	's/\t\t\tpstapriv->pallocated_stainfo_buf = NULL;\n//'
mutant "sta: the aligned pointer left on the stainfo block that went back" rtw_sta_mgt.c \
	's/\t\t\tpstapriv->pstainfo_buf = NULL;\n//'
mutant "sta: the free queue left on the stations that went back" rtw_sta_mgt.c \
	's/\t\t\t_rtw_init_queue\(&pstapriv->free_sta_queue\);\n//'
mutant "sta: the AID table kept" rtw_sta_mgt.c \
	's/\t\t\trtw_mfree\(pstapriv->sta_aid, [^\n]*\n//'
mutant "sta: the pointer left on the AID table that went back" rtw_sta_mgt.c \
	's/\t\t\tpstapriv->sta_aid = NULL;\n//'
mutant "sta: the power-save bitmap kept" rtw_sta_mgt.c \
	's/\t\t\trtw_mfree\(pstapriv->sta_dz_bitmap, [^\n]*\n//'
mutant "sta: the pointer left on the power-save bitmap that went back" rtw_sta_mgt.c \
	's/\t\t\tpstapriv->sta_dz_bitmap = NULL;\n//'

mutant "pool: an empty table lets go of sta_hash_lock twice" rtw_sta_mgt.c \
	's/(\t\t\/\* sta_hash_lock is let go once, at exit \*\/\n)/$1\t\t_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL2);\n/'

mutant "reserve: no entry kept for the broadcast station" rtw_sta_mgt.c \
	's/\tif \(!bcmc && !pstapriv->bcmc_entry && get_next\(get_next\(phead\)\) == phead\)\n\t\treturn NULL;\n//'
mutant "reserve: the broadcast station refused its own entry" rtw_sta_mgt.c \
	's/\tif \(!bcmc && (!pstapriv->bcmc_entry && get_next)/\tif ($1/'
mutant "reserve: the last entry kept while the broadcast station is there" rtw_sta_mgt.c \
	's/\tif \(!bcmc && !pstapriv->bcmc_entry && (get_next)/\tif (!bcmc && $1/'
mutant "reserve: the broadcast station's entry not on record" rtw_sta_mgt.c \
	's/\tif \(bcmc\)\n\t\tpstapriv->bcmc_entry = psta;\n//'
mutant "reserve: the broadcast station's entry kept on record when it goes back" rtw_sta_mgt.c \
	's/\tif \(psta == pstapriv->bcmc_entry\)\n\t\tpstapriv->bcmc_entry = NULL;\n//'
mutant "reserve: a virtual copy keeps the primary's broadcast station on record" rtw_sta_mgt.c \
	's/\n\tpstapriv->bcmc_entry = NULL;\n/\n/'
mutant "reserve: the broadcast station allocated as any other" rtw_sta_mgt.c \
	's/rtw_alloc_stainfo_entry\(pstapriv, bcast_addr, true\)/rtw_alloc_stainfo_entry(pstapriv, bcast_addr, false)/'

mutant "bcmc: no station from the table goes unnoticed" rtw_sta_mgt.c \
	's/(\tpsta = rtw_alloc_stainfo_entry\(pstapriv, bcast_addr, true\);\n\n\tif \(psta == NULL\) \{\n)\t\tres = _FAIL;\n/$1/'
mutant "bcmc: the step succeeds whatever it got" rtw_sta_mgt.c \
	's/(\t\*\/\n\nexit:\n\treturn )res;(\n\n\}\n\n\nstruct sta_info \*rtw_get_bcmc_stainfo)/$1_SUCCESS;$2/'
mutant "pwrctrl: the step goes on without its workqueue" rtw_pwrctrl.c \
	's/\tif \(!pwrctrlpriv->rtw_workqueue\)\n\t\treturn _FAIL;\n//'
mutant "pwrctrl: the step of a second interface fails" rtw_pwrctrl.c \
	's/(\tif \(!is_primary_adapter\(padapter\)\)\n\t\treturn )_SUCCESS;(\n#endif\n\n\t_init_pwrlock\(&pwrctrlpriv->lock\);)/$1_FAIL;$2/'
mutant "pwrctrl: the step fails when it got through" rtw_pwrctrl.c \
	's/(\tpwrctrlpriv->lps_ack_status = -1;\n#endif \/\* CONFIG_LPS_ACK \*\/\n\n\treturn )_SUCCESS;/$1_FAIL;/'

mutant "init: a failed broadcast station goes unnoticed" os_intfs.c \
	's/\tif \(rtw_init_bcmc_stainfo\(padapter\) == _FAIL\) \{\n[^\n]*\n\t\tgoto free_sta;\n\t\}\n/\trtw_init_bcmc_stainfo(padapter);\n/'
mutant "init: a failed power control goes unnoticed" os_intfs.c \
	's/\tif \(rtw_init_pwrctrl_priv\(padapter\) == _FAIL\) \{\n[^\n]*\n\t\tgoto free_sta;\n\t\}\n/\trtw_init_pwrctrl_priv(padapter);\n/'
mutant "init: the station table kept when a later step fails" os_intfs.c \
	's/\n\t_rtw_free_sta_priv\(&padapter->stapriv\);\nfree_recv:/\nfree_recv:/'

mv_summary
