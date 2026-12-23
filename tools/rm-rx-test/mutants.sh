#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one bound or rule at a time out of a
# scratch copy of the driver's source, and require "make check" on that copy
# to fail. A mutant that survives means the bound is not held by anything; a
# pattern that no longer matches the source is an error too, so this list
# cannot silently rot.
#
# The scratch copy is a small tree of its own (the test directory and the
# files it reads), so that nothing a run cuts out of a mutated source is left
# behind in this directory.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: rm_rx_test.c:306,
# rm_clock_test.c:81, rm_rx.awk:83 (pass line rm_rx.awk:90 excluded);
# Makefile:22
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^rm_rx: an RM Enabled Capabilities element is copied without '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/include" || exit 2
	cp Makefile rm_rx_test.c rm_clock_test.c rm_rx.awk "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_rm.c "$drv"/core/rtw_rm_fsm.c "$drv"/core/rtw_mlme_ext.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/rtw_rm.h "$drv"/include/rtw_rm_fsm.h "$tmp/src/include/" || exit 2
}
# a removed bound may leave a variable unused: warnings are not the point here
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core WARN=-w check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it: a copy that
# fails by itself would count every mutant as killed.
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
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

H=include/rtw_rm.h
mutant "copy_field: the whole field copied" $H \
	's/u32 n = len < size \? len : size;/u32 n = len;/'
mutant "copy_field: the rest of the destination left as it was" $H \
	's/\tmemset\(\(u8 \*\)dst \+ n, 0, size - n\);\n//'

M=core/rtw_rm.c
X=core/rtw_mlme_ext.c
mutant "en_cap: a station's element copied by its own length" $M \
	's/rtw_rm_copy_field\(psta->rm_en_cap, sizeof\(psta->rm_en_cap\),/rtw_rm_copy_field(psta->rm_en_cap, elem->rm_en_cap_len,/'
mutant "en_cap: a station's element copied with memcpy" $M \
	's/rtw_rm_copy_field\(psta->rm_en_cap, sizeof\(psta->rm_en_cap\),\n\t\t\telem->rm_en_cap, elem->rm_en_cap_len\);/_rtw_memcpy(psta->rm_en_cap, elem->rm_en_cap, elem->rm_en_cap_len);/'
mutant "en_cap: the AP's element copied by its own length" $M \
	's/\t\tsizeof\(padapter->rmpriv\.rm_en_cap_assoc\), pIE->data, pIE->Length\);/\t\tpIE->Length, pIE->data, pIE->Length);/'
mutant "en_cap: the AP's element copied with memcpy" $M \
	's/rtw_rm_copy_field\(padapter->rmpriv\.rm_en_cap_assoc,\n\t\tsizeof\(padapter->rmpriv\.rm_en_cap_assoc\), pIE->data, pIE->Length\);/_rtw_memcpy(padapter->rmpriv.rm_en_cap_assoc, pIE->data, pIE->Length);/'
mutant "en_cap: a scanned BSS's element copied by its own length" $X \
	's/rtw_rm_copy_field\(bssid->PhyInfo\.rm_en_cap, sizeof\(bssid->PhyInfo\.rm_en_cap\), p \+ 2, len\);/rtw_rm_copy_field(bssid->PhyInfo.rm_en_cap, len, p + 2, len);/'
mutant "en_cap: a scanned BSS's element copied with memcpy" $X \
	's/rtw_rm_copy_field\(bssid->PhyInfo\.rm_en_cap, sizeof\(bssid->PhyInfo\.rm_en_cap\), p \+ 2, len\);/_rtw_memcpy(bssid->PhyInfo.rm_en_cap, (p + 2), *(p + 1));/'

mutant "request: an element outside the frame taken" $M \
	's/if \(\(u32\)\(pmeas_body - pdiag_body\) \+ 2 \+ pmeas_body\[1\] > body_len\n\t\t\|\| /if (/'
mutant "request: another element taken for a measurement request" $M \
	's/\n\t\t\|\| pmeas_body\[0\] != _MEAS_REQ_IE_//'
mutant "request: an element without its token, mode and type taken" $M \
	's/\n\t\t\|\| pmeas_body\[1\] < 3//'
mutant "request: the fields of a measurement one byte short" $M \
	's/#define RM_MEAS_REQ_FIXED_LEN\t9/#define RM_MEAS_REQ_FIXED_LEN\t8/'
mutant "request: the fields of a beacon request one byte short" $M \
	's/#define RM_BCN_REQ_FIXED_LEN\t16/#define RM_BCN_REQ_FIXED_LEN\t15/'
mutant "request: a request without its fields taken" $M \
	's/\tif \(rm_parse_meas_req\(prm, pmeas_body\) == _FAIL\) \{\n\t\trm_free_rmobj\(prm\);\n\t\treturn _FALSE;\n\t\}/\trm_parse_meas_req(prm, pmeas_body);/'
mutant "request: a dropped request not freed" $M \
	's/(\tif \(rm_parse_meas_req\(prm, pmeas_body\) == _FAIL\) \{\n)\t\trm_free_rmobj\(prm\);\n/$1/'
# The run stops this one under clang only: gcc's alignment check (13.3) looks at
# the pointer before the constant offset of &pdiag_body[3] is added, and the
# body of the test's frame starts aligned. rm_rx.awk's rule (no cast to a pointer
# to a wider type) stops it everywhere.
mutant "request: the repetitions read as an aligned u16" $M \
	's/prm->q\.rpt = RTW_GET_LE16\(&pdiag_body\[3\]\);/prm->q.rpt = le16_to_cpu(*(u16*)(&pdiag_body[3]));/'
mutant "subelement: a header cut by the end read" $M \
	's/return len - p >= 2 && len - p - 2 >= pbody\[p \+ 1\];/return len - p >= 1 \&\& len - p - 2 >= pbody[p + 1];/'
mutant "subelement: a body cut by the end read" $M \
	's/return len - p >= 2 && len - p - 2 >= pbody\[p \+ 1\];/return len - p >= 2;/'
mutant "subelement: channel load condition read whole" $M \
	's/(sizeof\(prm->q\.opt\.clm\.rep_cond\), &pbody\[p\+2\], )pbody\[p\+1\]\);/$1sizeof(prm->q.opt.clm.rep_cond));/'
mutant "subelement: noise histogram condition read whole" $M \
	's/(sizeof\(prm->q\.opt\.nhm\.rep_cond\), &pbody\[p\+2\], )pbody\[p\+1\]\);/$1sizeof(prm->q.opt.nhm.rep_cond));/'
mutant "subelement: beacon condition read whole" $M \
	's/(sizeof\(prm->q\.opt\.bcn\.rep_cond\), &pbody\[p\+2\], )pbody\[p\+1\]\);/$1sizeof(prm->q.opt.bcn.rep_cond));/'
mutant "subelement: reporting detail read without its length" $M \
	's/rtw_rm_copy_field\(&prm->q\.opt\.bcn\.rep_detail,\n\t\t\t\tsizeof\(prm->q\.opt\.bcn\.rep_detail\), &pbody\[p\+2\], pbody\[p\+1\]\);/prm->q.opt.bcn.rep_detail = pbody[p+2];/'
mutant "subelement: an SSID longer than 32 bytes kept whole" $M \
	's/prm->q\.opt\.bcn\.ssid\.SsidLength = pbody\[p\+1\] < sizeof\(prm->q\.opt\.bcn\.ssid\.Ssid\) \?\n\t\t\t\tpbody\[p\+1\] : sizeof\(prm->q\.opt\.bcn\.ssid\.Ssid\);/prm->q.opt.bcn.ssid.SsidLength = pbody[p+1];/'
mutant "subelement: a second request list leaks the first" $M \
	's/\t\t\tif \(prm->q\.opt\.bcn\.req_start\) \{\n\t\t\t\trtw_mfree\(prm->q\.opt\.bcn\.req_start,\n\t\t\t\t\tprm->q\.opt\.bcn\.req_len\);\n\t\t\t\tprm->q\.opt\.bcn\.req_start = NULL;\n\t\t\t\tprm->q\.opt\.bcn\.req_len = 0;\n\t\t\t\}\n//'

mutant "neighbor: the frame header counted as body" $M \
	's/u32 len = precv_frame->u\.hdr\.len - sizeof\(struct rtw_ieee80211_hdr_3addr\);/u32 len = precv_frame->u.hdr.len;/'
mutant "neighbor: the dialog token handed on as a report" $M \
	's/\t\t\t,\(len - 3\)\n/\t\t\t,(len)\n/'
mutant "neighbor: an element id read from an empty response" $M \
	's/prm->p\.e_id = len > 3 \? pmeas_body\[0\] : 0;/prm->p.e_id = pmeas_body[0];/'

mutant "detail: a body one byte past the report element" $M \
	's/#define RM_BCN_REP_FRAME_BODY_MAX\t\(255 - 3 - 26 - 2\)/#define RM_BCN_REP_FRAME_BODY_MAX\t(255 - 3 - 26 - 1)/'
mutant "detail 2: the FCS taken off a frame shorter than it" $M \
	's/end = pbss->IELength > 4 \? pbss->IELength - 4 : 0;/end = pbss->IELength - 4;/'
mutant "detail 2: an element cut by the frame's end copied" $M \
	's/while \(pos \+ 2 <= end && pos \+ 2 \+ pbss->IEs\[pos \+ 1\] <= end\n/while (pos + 2 <= end\n/'
mutant "detail 2: elements copied past the body's room" $M \
	's/\n\t\t\t&& my_len \+ pbss->IEs\[pos \+ 1\] <= RM_BCN_REP_FRAME_BODY_MAX\) \{/) {/'
mutant "detail 1: an SSID copied past the body's room" $M \
	's/\t\t\tif \(my_len \+ pbss->Ssid\.SsidLength > RM_BCN_REP_FRAME_BODY_MAX\)\n\t\t\t\tbreak;\n//'
mutant "detail 1: a requested element copied past the body's room" $M \
	's/\t\t\t\tif \(my_len \+ len > RM_BCN_REP_FRAME_BODY_MAX\)\n\t\t\t\t\tcontinue;\n//'

mutant "report frame: the TX descriptor not left room for (rule)" $M \
	's/MAX_XMIT_EXTBUF_SZ - TXDESC_OFFSET \\\n/MAX_XMIT_EXTBUF_SZ \\\n/'
mutant "report frame: more frames than buffers (rule)" $M \
	's/\t\t\t\tif \(buf_idx \+ 1 >= MAX_BUF_NUM\) \/\* no frame left \*\/\n\t\t\t\t\tgoto fail;\n//'
mutant "site survey: the SSID's last 4 bytes not copied (rule)" $M \
	's/_rtw_memcpy\(&parm\.ssid\[0\], &prm->q\.opt\.bcn\.ssid, sizeof\(parm\.ssid\[0\]\)\);/_rtw_memcpy(&parm.ssid[0], &prm->q.opt.bcn.ssid, IW_ESSID_MAX_SIZE);/'

F=core/rtw_rm_fsm.c
mutant "rm clock: the last clock handed out again when every one is owned" $F \
	's/\t\t\treturn pclock;\n\t\t\}\n\t\}\n/\t\t\treturn pclock;\n\t\t}\n\t}\n\treturn \&prmpriv->clock[RM_TIMER_NUM - 1];\n/'
mutant "rm clock: an owned clock handed out" $F \
	's/\t\tif \(pclock->prm == NULL\) \{\n\t\t\tpclock->prm = prm;/\t\tif (1) {\n\t\t\tpclock->prm = prm;/'
mutant "rm clock: a freed measurement keeps its clock" $F \
	's/\tpclock->prm = NULL;\n\tATOMIC_SET/\tATOMIC_SET/'


rm -rf "$tmp"
mv_summary
