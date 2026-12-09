#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that step_unwind.c can fail: take one line of a step's taking back
# out of a scratch copy of the sources at a time, cut the steps out of that
# copy, rebuild, and require the run to fail. A mutant that survives means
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
tmp=mutant.tmp
fail=0 total=0

# the cut-out header is made in this directory: the real one is made again by the next "make check"
trap 'rm -rf "$tmp" steps_extract.h' EXIT

src() {
	case $1 in
	hal_usb.c) echo "$hal/hal_hci/$1" ;;
	xmit_linux.c|recv_linux.c) echo "$osdep/$1" ;;
	*) echo "$core/$1" ;;
	esac
}
scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/hal_hci" &&
	cp "$core"/rtw_cmd.c "$core"/rtw_recv.c "$core"/rtw_xmit.c "$core"/rtw_sta_mgt.c "$osdep"/xmit_linux.c "$osdep"/recv_linux.c "$tmp"/ &&
	cp "$hal"/hal_hci/hal_usb.c "$tmp"/hal_hci/
}
passes() {
	rm -f steps_extract.h
	make -s CORE="$tmp" OSDEP="$tmp" HAL="$tmp" STEPS="$tmp/t" "$tmp/t" >"$tmp/build.log" 2>&1 || return 2
	"$tmp/t" >"$tmp/run.log" 2>&1 || return 1
	return 0
}

# The scratch copy must pass before any line is taken out: a harness that
# fails by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/build.log, $tmp/run.log)"
	trap - EXIT
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	total=$((total + 1))
	scratch
	t=$tmp/$file
	case $file in hal_usb.c) t=$tmp/hal_hci/$file ;; esac
	perl -0pi -e "$subst" "$t"
	if cmp -s "$(src "$file")" "$t"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	passes
	case $? in
	0) echo "SURVIVED $name"; fail=$((fail + 1)) ;;
	2) echo "NOBUILD  $name (see $tmp/build.log)"; fail=$((fail + 1)) ;;
	*) echo "killed   $name" ;;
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

echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
