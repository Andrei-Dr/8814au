#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: break the reader of rtw_wnm_btm.h, or the
# source that uses it, one way at a time in a scratch copy, rebuild, and
# require "make check" there to fail. A mutant that survives means that part
# is not tested; a pattern that no longer matches is an error too, so this
# list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
host=${HOST:-../rx-parser-test}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line of "make check":
#  - the tests' (main.c:18 and nb.c:58 print "FAIL <file>:<line>: <what>");
#  - the source rules' (Makefile:78-85 print "source: <what>"); nb_types.h
#    and nb_walk.h not found are not kills;
#  - the type rtw_wnm_btm.h uses but does not declare when "make alone"
#    (Makefile:44-45) compiles the header with nothing ahead of it (the
#    compiler's "unknown type name" placed in the header); any other error
#    is a failed build;
#  - a sanitizer report: the tests are built with -fsanitize (Makefile:31),
#    and mutants here take out length checks of frames and elements handed
#    over in buffers of their exact length, which only the address sanitizer
#    may see
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^source: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
MV_FAIL=$MV_FAIL'|^([^ ]*/)?rtw_wnm_btm\.h:[0-9]+:[0-9]+: error: unknown type name '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. CORE=. HOST=. WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile main.c nb.c "$inc"/rtw_wnm_btm.h "$inc"/rtw_mlme.h "$inc"/rtw_rx_ie.h "$host"/rxparse_host.h \
			"$core"/rtw_mlme_ext.c "$core"/rtw_mlme.c "$core"/rtw_rm.c "$core"/rtw_ieee80211.c "$tmp"/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	cp "$tmp/$file" "$tmp/$file.orig"
	LC_ALL=C perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$tmp/$file.orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# one "make check" builds and runs: a compile error has no failure line
	run
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

# the reader
mutant "a frame shorter than the fixed part is read" rtw_wnm_btm.h \
	's/\tif \(len < RTW_WNM_BTM_REQ_FIXED_LEN\)\n\t\treturn -1;\n//'
mutant "the fixed part is one byte shorter" rtw_wnm_btm.h \
	's/\tif \(len < RTW_WNM_BTM_REQ_FIXED_LEN\)\n/\tif (len < RTW_WNM_BTM_REQ_FIXED_LEN - 1)\n/'
mutant "a termination duration is read without its 12 bytes" rtw_wnm_btm.h \
	's/\t\tif \(len - off < RTW_WNM_BTM_TERM_DUR_LEN\)\n\t\t\treturn -1;\n//'
mutant "a termination duration needs 11 bytes" rtw_wnm_btm.h \
	's/if \(len - off < RTW_WNM_BTM_TERM_DUR_LEN\)/if (len - off < RTW_WNM_BTM_TERM_DUR_LEN - 1)/'
mutant "the candidates are placed inside the termination duration" rtw_wnm_btm.h \
	's/\t\toff \+= RTW_WNM_BTM_TERM_DUR_LEN;\n//'
mutant "the candidates are placed twice the fixed part behind the termination duration" rtw_wnm_btm.h \
	's/\t\toff \+= RTW_WNM_BTM_TERM_DUR_LEN;\n/\t\toff += off + RTW_WNM_BTM_TERM_DUR_LEN;\n/'
mutant "a URL's length byte is read behind the frame" rtw_wnm_btm.h \
	's/if \(len - off < 1 \|\| len - off - 1 < body\[off\]\)/if (len - off - 1 < body[off])/'
mutant "a URL longer than the frame is taken" rtw_wnm_btm.h \
	's/if \(len - off < 1 \|\| len - off - 1 < body\[off\]\)/if (len - off < 1)/'
mutant "a URL may end one byte behind the frame" rtw_wnm_btm.h \
	's/len - off - 1 < body\[off\]\)/len - off < body[off])/'
mutant "the URL's length byte is not skipped" rtw_wnm_btm.h \
	's/\t\toff \+= 1 \+ \(u32\)body\[off\];/\t\toff += (u32)body[off];/'
mutant "the URL is not skipped" rtw_wnm_btm.h \
	's/\t\toff \+= 1 \+ \(u32\)body\[off\];/\t\toff += 1;/'
mutant "a request refused at its URL keeps the termination fields" rtw_wnm_btm.h \
	's/(body\[off\]\) \{\n)\t\t\trtw_wnm_btm_req_clear\(req\);\n/$1/'
mutant "the mode bits name each other's field" rtw_wnm_btm.h \
	's/(#define RTW_WNM_BTM_MODE_TERM_INCLUDED\t)0x08/${1}0x10/; s/(#define RTW_WNM_BTM_MODE_ESS_DISASSOC\t)0x10/${1}0x08/'
mutant "the disassociation timer is read big endian" rtw_wnm_btm.h \
	's/\(u16\)\(body\[4\] \| \(body\[5\] << 8\)\)/(u16)(body[5] | (body[4] << 8))/'
mutant "the dialog token of the request is not kept" rtw_wnm_btm.h \
	's/\treq->dialog_token = body\[2\];\n//'
mutant "a refused request leaves a dialog token behind" rtw_wnm_btm.h \
	's/\treq->dialog_token = 0;\n//'
mutant "the dialog token is read from the action byte" rtw_wnm_btm.h \
	's/req->dialog_token = body\[2\]/req->dialog_token = body[1]/'
mutant "the dialog token is read from the request mode" rtw_wnm_btm.h \
	's/req->dialog_token = body\[2\]/req->dialog_token = body[3]/'
mutant "the termination TSF is read big endian" rtw_wnm_btm.h \
	's/\(u64\)body\[off \+ 2 \+ i\] << \(8 \* i\)/(u64)body[off + 2 + i] << (8 * (7 - i))/'
mutant "the termination duration is read from the TSF" rtw_wnm_btm.h \
	's/body\[off \+ 10\] \| \(body\[off \+ 11\] << 8\)/body[off + 8] | (body[off + 9] << 8)/'
mutant "the header needs its user to include a kernel-types header first" rtw_wnm_btm.h \
	's/#else\n#include "rxparse_host.h"\n//'

# the source
mutant "the handler goes on with a request the reader refused" rtw_mlme_ext.c \
	's/(\tif \(rtw_wnm_btm_req_parse\(pframe, frame_len, &req\)\)\n)\t\treturn;\n/$1\t\tRTW_INFO("WNM: short BTM request\\n");\n/'
mutant "the handler does not ask the reader" rtw_mlme_ext.c \
	's/\tif \(rtw_wnm_btm_req_parse\(pframe, frame_len, &req\)\)\n\t\treturn;\n//'
mutant "the handler reads the request mode from the frame itself" rtw_mlme_ext.c \
	's/rtw_wmn_btm_rsp_reason_decision\(padapter, &req\.req_mode\)/rtw_wmn_btm_rsp_reason_decision(padapter, &pframe[3])/'
mutant "a fixed-offset macro without a length is back" rtw_mlme.h \
	's/(\/\* a BTM request is read by)/#define wnm_btm_req_mode(p) (*((u8 *)((p)+3)))\n\n$1/'

# a neighbor report element, by its 15 bytes
mutant "a candidate is copied from the frame with the byte behind its element" rtw_mlme_ext.c \
	's/_rtw_memcpy\(&pcandidate->nb_rpt, pie, RTW_NB_RPT_FIXED_LEN\);/_rtw_memcpy(&pcandidate->nb_rpt, pie, sizeof(struct nb_rpt_hdr));/'
mutant "a neighbor report is compared with the byte behind its element" rtw_mlme_ext.c \
	's/_rtw_memcmp\(&pnb->nb_rpt\[i\], pie, RTW_NB_RPT_FIXED_LEN\)/_rtw_memcmp(&pnb->nb_rpt[i], pie, sizeof(struct nb_rpt_hdr))/'
mutant "a neighbor report is copied by a length nobody named" rtw_mlme_ext.c \
	's/_rtw_memcpy\(&pnb->nb_rpt\[i\], pie, RTW_NB_RPT_FIXED_LEN\);/_rtw_memcpy(&pnb->nb_rpt[i], pie, 16);/'

# the walk over the list (nb.c)
mutant "an element of 12 fixed bytes is taken" rtw_mlme_ext.c \
	's/\(subelem_len < 13\) \|\| \(elem_len < subelem_len \+ 2\)/(subelem_len < 12) || (elem_len < subelem_len + 2)/'
mutant "an element that runs past the list is taken" rtw_mlme_ext.c \
	's/\(elem_len < subelem_len \+ 2\)\)\n\t\t\tbreak;/(elem_len < subelem_len))\n\t\t\tbreak;/'
mutant "the walk does not count down what is left of the list" rtw_mlme_ext.c \
	's/\t\telem_len -= \(subelem_len \+2\);\n//'
mutant "the walk steps one byte short of the next element" rtw_mlme_ext.c \
	's/ptr = \(u8 \*\)\(ptr \+ subelem_len \+ 2\);/ptr = (u8 *)(ptr + subelem_len + 1);/'
mutant "the walk fills one candidate more than the table holds" rtw_mlme_ext.c \
	's/for \(i=0; i < RTW_MAX_NB_RPT_NUM; i\+\+\) \{\n(\t\t\/\* a whole neighbor report)/for (i=0; i <= RTW_MAX_NB_RPT_NUM; i++) {\n$1/'
mutant "an element that is not a neighbor report is taken" rtw_mlme_ext.c \
	's/if \(\*ptr != 0x34\) \{/if (0) {/'
mutant "the subelements are looked for inside the fixed part" rtw_mlme_ext.c \
	's/op = rtw_get_ie\(\(u8 \*\)\(ptr\+15\),/op = rtw_get_ie((u8 *)(ptr+13),/'
mutant "the subelements are looked for past their element" rtw_mlme_ext.c \
	's/&op_len, \(subelem_len - 13\)\);/&op_len, subelem_len);/'
mutant "the preference is read from the subelement's length" rtw_mlme_ext.c \
	's/pcandidate->preference = \*\(op \+ 2\);/pcandidate->preference = *(op + 1);/'
mutant "an empty preference subelement counts as a preference" rtw_mlme_ext.c \
	's/if \(op && \(op_len !=0\)\) \{/if (op) {/'
mutant "a changed report reads as the same" rtw_mlme_ext.c \
	's/\t\t\t\t\*nb_rpt_is_same = _FALSE;\n/\t\t\t\t;\n/'
mutant "rtw_get_ie() takes an element that runs past its limit" rtw_ieee80211.c \
	's/!rtw_ie_find\(pbuf, limit, \(u8\)index, NULL, 0, &ie\)/!rtw_ie_find(pbuf, limit + 2, (u8)index, NULL, 0, &ie)/'

rm -rf "$tmp"
mv_summary
