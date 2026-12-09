#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the module's functions that hand work
# to the command thread one way at a time in a scratch copy, rebuild both
# builds, and require the cut or a test run to fail. A mutant that survives
# means that property is not tested; a pattern that no longer matches the
# source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep}
tmp=mutant.tmp
fail=0 total=0

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" CORE=. OSDEP=. WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/linux" && cp Makefile main.c shim.h "$core"/rtw_cmd.c "$tmp"/ &&
		cp "$osdep"/linux/ioctl_cfg80211.c "$tmp"/linux/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	case $file in rtw_cmd.c) orig=$core/$file ;; *) orig=$osdep/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if run; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

C=rtw_cmd.c
G=linux/ioctl_cfg80211.c
mutant "the update is queued as a command, which a failed allocation loses (the defect)" $G \
	's/\trtw_cmd_request\(padapter, RTW_CMD_REQ_MON_CRC_ERR\);/\trtw_run_in_thread_cmd(padapter, (void (*)(void *))rtw_hal_mon_crc_err_update, padapter);/'
mutant "the update runs in the caller's thread" $G \
	's/\trtw_cmd_request\(padapter, RTW_CMD_REQ_MON_CRC_ERR\);/\trtw_hal_mon_crc_err_update(padapter);/'
mutant "a request goes to the caller's own cmd_priv, which has no thread on a second adapter" $C \
	's/struct cmd_priv \*pcmdpriv = &GET_PRIMARY_ADAPTER\(adapter\)->cmdpriv;/struct cmd_priv *pcmdpriv = \&adapter->cmdpriv;/'
mutant "a request does not wake the thread" $C \
	's/(\trtw_set_bit\(req, &pcmdpriv->requests\);\n)\t_rtw_up_sema\(&pcmdpriv->cmd_queue_sema\);\n/$1/'
mutant "a request is never set" $C \
	's/\trtw_set_bit\(req, &pcmdpriv->requests\);\n//'
mutant "the thread runs a request without taking it" $C \
	's/if \(rtw_test_and_clear_bit\(RTW_CMD_REQ_MON_CRC_ERR, &pcmdpriv->requests\)\)/if (pcmdpriv->requests \& (1UL << RTW_CMD_REQ_MON_CRC_ERR))/'
mutant "the thread takes a request and does not run it" $C \
	's/(\tif \(rtw_test_and_clear_bit\(RTW_CMD_REQ_MON_CRC_ERR, &pcmdpriv->requests\)\)\n)\t\trtw_hal_mon_crc_err_update\(padapter\);\n/$1\t\t;\n/'
mutant "the direct mode set allocates its parameter again (the restore path's defect)" $C \
	's/\t\tstruct setopmode_parm direct = \{ \.mode = \(u8\)networktype \};\n\n/\t\tstruct setopmode_parm direct = { .mode = (u8)networktype };\n\n\t\tif (!rtw_zmalloc(1))\n\t\t\treturn _FAIL;\n/'
mutant "the direct mode set is queued instead" $C \
	's/\tif \(flags & RTW_CMDF_DIRECTLY\) \{\n(\t\t\/\*\n\t\t \* Run in place, with the parameter on the stack)/\tif (0) {\n$1/'
mutant "the direct mode set gives the handler another mode" $C \
	's/struct setopmode_parm direct = \{ \.mode = \(u8\)networktype \};/struct setopmode_parm direct = { .mode = 0 };/'
mutant "the direct mode set reports success when the handler fails" $C \
	's/(\t\tif \(H2C_SUCCESS != setopmode_hdl\(adapter, \(u8 \*\)&direct\)\)\n)\t\t\tres = _FAIL;/$1\t\t\t;/'

rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
