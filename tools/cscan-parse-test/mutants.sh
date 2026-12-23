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
# a kill counts only with a failure line: the tests' (main.c:52 and pno.c:40
# print "<file>:<line>: <check>"), the source check's (Makefile:82), or a
# sanitizer report, which names the fault (the tests are built with
# -fsanitize, Makefile:23 and :25); the clock's line ("cscan_parse_test: a
# parse did not end", main.c:59) names no case, so a parse that hangs comes
# out ABORTED
MV_FAIL='^(main|pno)\.c:[0-9]+: |^sources: rtw_wx_set_scan\(\) prints the requested SSID without a bound'
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/os_dep/linux" "$tmp/src/include" "$tmp/src/core" || exit 2
	cp Makefile main.c pno.c "$tmp/t/" || exit 2
	cp "$drv"/os_dep/linux/ioctl_linux.c "$tmp/src/os_dep/linux/" || exit 2
	cp "$drv"/core/rtw_wlan_util.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/rtw_cmd.h "$drv"/include/wlan_bssdef.h "$drv"/include/wifi.h "$drv"/include/rtw_pwrctrl.h \
		"$tmp/src/include/" || exit 2
}
# warnings do not stop the scratch build (WARN=-w, as band-record-test and
# rx-rearm-test build theirs): a mutant has to meet a check, not -Werror
passes() {
	make -s -C "$tmp/t" INC=../src/include OSDEP=../src/os_dep/linux CORE=../src/core WARN=-w check >"$tmp/run.log" 2>&1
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
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

L=os_dep/linux/ioctl_linux.c

mutant "cscan: an SSID longer than 32 bytes is taken" $L \
	's/if \(width > len \|\| width > ssid_max\)/if (width > len)/'
mutant "cscan: an SSID that runs past the request is taken" $L \
	's/if \(width > len \|\| width > ssid_max\)/if (width > ssid_max)/'
mutant "cscan: a tenth SSID is taken" $L \
	's/\t\t\t\tif \(ssid_num >= RTW_SSID_SCAN_AMOUNT\)\n\t\t\t\t\tgoto out;\n//'
mutant "cscan: the count is bounded one past the array" $L \
	's/if \(ssid_num >= RTW_SSID_SCAN_AMOUNT\)/if (ssid_num > RTW_SSID_SCAN_AMOUNT)/'
mutant "cscan: the length byte is read as a char" $L \
	's/(static void rtw_wx_cscan_parse\(struct sitesurvey_parm \*parm, )const u8 \*pos/$1const char *pos/'
mutant "cscan: a zero length names an SSID" $L \
	's/\t\t\tif \(width\) \{\n(\t\t\t\tif \(ssid_num)/\t\t\tif (1) {\n$1/'
mutant "cscan: an unknown section is skipped" $L \
	's/(\t\t\twidth = 2;\n\t\t\tbreak;\n\t\tdefault:\n)\t\t\tgoto out;/$1\t\t\twidth = 0;\n\t\t\tbreak;/'
mutant "this_essid: the requested SSID is printed up to a NUL" $L \
	's/ssid=%\.\*s, len=%d\\n", len, req->essid/ssid=%s, len=%d\\n", req->essid/'
W=core/rtw_wlan_util.c

mutant "pno: one SSID more than the table holds is taken" $W \
	's/\t\tif \(idx >= max\) \{\n.*?\n\t\t\treturn -1;\n\t\t\}\n//s'
mutant "pno: the table is bounded one past its end" $W \
	's/if \(idx >= max\) \{/if (idx > max) {/'
mutant "pno: a letter with no length after it is read on" $W \
	's/\t\tif \(\*bytes_left < 2\) \{\n.*?\n\t\t\treturn -1;\n\t\t\}\n//s'
mutant "pno: an SSID longer than 32 bytes is taken" $W \
	's/if \(ssid_len > WLAN_SSID_MAXLEN \|\| ssid_len > \*bytes_left\)/if (ssid_len > *bytes_left)/'
mutant "pno: an SSID past the end of the command is taken" $W \
	's/if \(ssid_len > WLAN_SSID_MAXLEN \|\| ssid_len > \*bytes_left\)/if (ssid_len > WLAN_SSID_MAXLEN)/'
mutant "pno: the length byte is read as a char" $W \
	's/\t\tu8 ssid_len;\n/\t\tchar ssid_len;\n/; s/ssid_len = \(u8\)str\[1\];/ssid_len = str[1];/'

rm -rf "$tmp"
mv_summary
