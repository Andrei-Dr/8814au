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
	cp "$core"/rtw_cmd.c "$core"/rtw_recv.c "$core"/rtw_xmit.c "$osdep"/xmit_linux.c "$osdep"/recv_linux.c "$tmp"/ &&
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

echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
