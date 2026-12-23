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
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:222 prints
# "FAIL <function>:<line>: "), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:21 and :23); the Makefile's
# lines on where the test cuts the source are a failed build, not a kill
MV_FAIL='^FAIL [A-Za-z_0-9]+:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" CORE=. OSDEP=. WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/linux" && cp Makefile main.c shim.h "$core"/rtw_cmd.c "$tmp"/ &&
		cp "$osdep"/linux/ioctl_cfg80211.c "$osdep"/linux/ioctl_linux.c "$tmp"/linux/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	case $file in rtw_cmd.c) orig=$core/$file ;; *) orig=$osdep/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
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
mutant "the thread never runs the station table's reap" $C \
	's/\tif \(rtw_test_and_clear_bit\(RTW_CMD_REQ_STA_REAP, &pcmdpriv->requests\)\)\n\t\trtw_sta_reap_ripe\(padapter\);\n//'
mutant "the thread runs the station table's reap without taking its request" $C \
	's/if \(rtw_test_and_clear_bit\(RTW_CMD_REQ_STA_REAP, &pcmdpriv->requests\)\)/if (pcmdpriv->requests \& (1UL << RTW_CMD_REQ_STA_REAP))/'
mutant "the direct mode set allocates its parameter again (the restore path's defect)" $C \
	's/\t\tstruct setopmode_parm direct = \{ \.mode = \(u8\)networktype \};\n\n/\t\tstruct setopmode_parm direct = { .mode = (u8)networktype };\n\n\t\tif (!rtw_zmalloc(1))\n\t\t\treturn _FAIL;\n/'
mutant "the direct mode set is queued instead" $C \
	's/\tif \(flags & RTW_CMDF_DIRECTLY\) \{\n(\t\t\/\*\n\t\t \* Run in place, with the parameter on the stack)/\tif (0) {\n$1/'
mutant "the direct mode set gives the handler another mode" $C \
	's/struct setopmode_parm direct = \{ \.mode = \(u8\)networktype \};/struct setopmode_parm direct = { .mode = 0 };/'
mutant "the direct mode set reports success when the handler fails" $C \
	's/(\t\tif \(H2C_SUCCESS != setopmode_hdl\(adapter, \(u8 \*\)&direct\)\)\n)\t\t\tres = _FAIL;/$1\t\t\t;/'
W=linux/ioctl_linux.c
mutant "a cfg80211 connect clears RCR_AM in the caller's thread (R-4's race)" $G \
	's/\t\tif \(rtw_rcr_am_off_cmd\(padapter\) != _SUCCESS\)\n\t\t\tret = -ENOMEM;/\t\trtw_hal_set_hwreg(padapter, HW_VAR_OFF_RCR_AM, NULL);/'
mutant "a wext WPA IE clears RCR_AM in the caller's thread" $W \
	's/\t\tif \(rtw_rcr_am_off_cmd\(padapter\) != _SUCCESS\)\n\t\t\tret = -ENOMEM;/\t\trtw_hal_set_hwreg(padapter, HW_VAR_OFF_RCR_AM, NULL);/'
mutant "a cfg80211 connect goes on when the clear could not be queued" $G \
	's/\t\tif \(rtw_rcr_am_off_cmd\(padapter\) != _SUCCESS\)\n\t\t\tret = -ENOMEM;/\t\trtw_rcr_am_off_cmd(padapter);/'
mutant "a wext WPA IE goes on when the clear could not be queued" $W \
	's/\t\tif \(rtw_rcr_am_off_cmd\(padapter\) != _SUCCESS\)\n\t\t\tret = -ENOMEM;/\t\trtw_rcr_am_off_cmd(padapter);/'
mutant "a cfg80211 connect clears RCR_AM for every cipher" $G \
	's/\tif \(padapter->securitypriv\.dot11PrivacyAlgrthm == _TKIP_\n\t\t\|\| padapter->securitypriv\.dot11PrivacyAlgrthm == _TKIP_WTMIC_\n\t\t\|\| padapter->securitypriv\.dot11PrivacyAlgrthm == _AES_\) \{/\tif (1) {/'
mutant "the queued clear does nothing" $C \
	's/\trtw_hal_set_hwreg\(ctx, HW_VAR_OFF_RCR_AM, NULL\);/\t(void)ctx;/'
mutant "the clear runs in the caller's thread after all" $C \
	's/\tif \(rtw_run_in_thread_cmd\(adapter, rtw_rcr_am_off_hdl, adapter\) == _SUCCESS\)/\trtw_rcr_am_off_hdl(adapter);\n\tif (1)/'
mutant "a refused clear fails the request with the hardware down" $C \
	's/\treturn rtw_is_hw_init_completed\(adapter\) \? _FAIL : _SUCCESS;/\treturn _FAIL;/'
mutant "a refused clear passes with the hardware up" $C \
	's/\treturn rtw_is_hw_init_completed\(adapter\) \? _FAIL : _SUCCESS;/\treturn _SUCCESS;/'
mutant "a second adapter's command is not handed to the primary's thread" $C \
	's/\tif \(!is_primary_adapter\(padapter\)\)\n\t\tpcmdpriv = &\(GET_PRIMARY_ADAPTER\(padapter\)->cmdpriv\);\n//'

rm -rf "$tmp"
mv_summary
