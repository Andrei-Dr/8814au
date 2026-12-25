#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: change one step at a time in a scratch copy
# of the driver source the test is cut from, and require the test run to
# fail. A mutant that survives means that step is not tested; one that only
# fails to build proves nothing and counts as not killed; a pattern that no
# longer matches its file is an error too, so this list cannot silently rot.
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
# a kill counts only with the test's failure line (main.c's CHECK prints
# "main.c:<line>: <check>"), or a sanitizer report, which names the fault
MV_FAIL='^main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

FILES="core/rtw_mlme_ext.c core/rtw_xmit.c include/rtw_xmit.h include/rtw_mlme_ext.h os_dep/linux/usb_ops_linux.c"

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" "$tmp/include" "$tmp/os_dep/linux" "$tmp/gen" || exit 2
	for f in $FILES; do
		cp "$root/$f" "$tmp/$f" || exit 2
	done
}

mk() {
	make -s CORE="$tmp/core" OSDEP="$tmp/os_dep/linux" INC="$tmp/include" GEN="$tmp/gen" OUT="$tmp/t" "$@"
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
	if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" >"$1" 2>&1' "$tmp/t" "$tmp/run.log" 2>/dev/null
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the baseline first: a scratch copy that fails without a mutation would "kill" every mutant
scratch
if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "BASELINE the scratch copy fails without a mutation (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

M=core/rtw_mlme_ext.c
E='\tcase RTW_SCTX_DONE_WRITE_COMPLETE_ERR:\n\t\treturn RTW_MGNT_TX_WRITE_ERR;'

mutant "a write that completed with an error is not sent" $M \
	"s/$E/\\tcase RTW_SCTX_DONE_WRITE_COMPLETE_ERR:\\n\\t\\treturn RTW_MGNT_TX_NOT_SENT;/"
mutant "a write that completed with an error is sent" $M \
	"s/$E/\\tcase RTW_SCTX_DONE_WRITE_COMPLETE_ERR:\\n\\t\\treturn RTW_MGNT_TX_SENT;/"
mutant "a write that completed with an error has no outcome of its own" $M \
	"s/$E\\n//"
mutant "a status that is no completion is not sent" $M \
	's/\tdefault:\n\t\treturn RTW_MGNT_TX_UNKNOWN;/\tdefault:\n\t\treturn RTW_MGNT_TX_NOT_SENT;/'
mutant "a status that is no completion is sent" $M \
	's/\tdefault:\n\t\treturn RTW_MGNT_TX_UNKNOWN;/\tdefault:\n\t\treturn RTW_MGNT_TX_SENT;/'
mutant "a write the submit refused is not known to have stayed" $M \
	's/\tcase RTW_SCTX_DONE_WRITE_PORT_ERR:\n//'
mutant "a write the device's state refused is not known to have stayed" $M \
	's/\tcase RTW_SCTX_DONE_TX_DENY:\n//'
mutant "a frame refused before the write is judged by its buffer's status" $M \
	's/\tif \(!sent\)\n\t\treturn RTW_MGNT_TX_NOT_SENT;\n//'
mutant "a completed write is not sent" $M \
	's/\tcase RTW_SCTX_DONE_SUCCESS:\n\t\treturn RTW_MGNT_TX_SENT;\n//'
mutant "the write wait clears a context that is not its own" $M \
	's/\tif \(pxmitbuf->sctx == &sctx\)\n(\t\tpxmitbuf->sctx = NULL;\n\tstatus = sctx\.status;)/$1/'
mutant "the write wait leaves its context on the buffer" $M \
	's/\tif \(pxmitbuf->sctx == &sctx\)\n\t\tpxmitbuf->sctx = NULL;\n(\tstatus = sctx\.status;)/$1/'
mutant "the frame is handed over without a context" $M \
	's/(\trtw_sctx_init\(&sctx, timeout_ms\);\n)\tpxmitbuf->sctx = &sctx;\n(\n\tsent = )/$1$2/'
mutant "an interface that cannot run is handed the frame" $M \
	's/(u8 dump_mgntframe_and_wait_write\(.*?)\tif \(RTW_CANNOT_RUN\(padapter\)\) \{/$1\tif (0) {/s'
mutant "the older wait clears a context that is not its own" $M \
	's/\tif \(pxmitbuf->sctx == &sctx\)\n(\t\tpxmitbuf->sctx = NULL;\n\t_exit_critical)/$1/'
mutant "the older wait leaves its context on the buffer" $M \
	's/\tif \(pxmitbuf->sctx == &sctx\)\n\t\tpxmitbuf->sctx = NULL;\n(\t_exit_critical)/$1/'

U=os_dep/linux/usb_ops_linux.c

mutant "the completion gives a write error the refused submit's status" $U \
	's/purb->status \? RTW_SCTX_DONE_WRITE_COMPLETE_ERR : RTW_SCTX_DONE_SUCCESS/purb->status ? RTW_SCTX_DONE_WRITE_PORT_ERR : RTW_SCTX_DONE_SUCCESS/'
mutant "the completion calls every write a success" $U \
	's/purb->status \? RTW_SCTX_DONE_WRITE_COMPLETE_ERR : RTW_SCTX_DONE_SUCCESS/RTW_SCTX_DONE_SUCCESS/'
# the status a refused submit gets is held by tools/source-rules-test
# (mgmt-tx-status.rules): the cut finds that line by its status

mv_summary
