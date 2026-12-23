#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: change one rule at a time in a scratch copy
# of the header and require the test run to fail. A mutant that survives
# means that rule is not tested; one that only fails to build proves nothing
# and counts as not killed; a pattern that no longer matches the header is an
# error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
root=${ROOT:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
# a kill counts only with the test's failure line (main.c:25 prints
# "FAIL main.c:<line>: <check>"), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:19 and :21)
MV_FAIL='^FAIL main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
H=include/rtw_assoc_ies.h

mutant() {
	name=$1 subst=$2
	case $name in *"$only"*) ;; *) return ;; esac
	mkdir -p "$tmp/include" || exit 2
	cp "$root/$H" "$tmp/$H" || exit 2
	perl -0pi -e "$subst" "$tmp/$H"
	if cmp -s "$root/$H" "$tmp/$H"; then
		mv_abort "$name" "STALE: the pattern does not match $H"
		return
	fi
	rm -f "$tmp/t"
	if ! make -s INC="$tmp/include" OUT="$tmp/t" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" >"$1" 2>&1' "$tmp/t" "$tmp/run.log" 2>/dev/null
	mv_judge "$name" "$?" "$tmp/run.log"
}

mutant "the floor is one byte lower: a frame one byte short of its fixed fields has elements" \
	's/len < RTW_STORED_HDR_LEN \+ skip\)/len + 1 < RTW_STORED_HDR_LEN + skip)/'
mutant "the floor is one byte higher: a frame that ends with its fixed fields is refused" \
	's/len < RTW_STORED_HDR_LEN \+ skip\)/len <= RTW_STORED_HDR_LEN + skip)/'
mutant "the length alone decides: a missing frame with a length beside it has elements" \
	's/if \(!frame \|\| len < /if (len < /'
mutant "the frame alone decides: a stored frame of any length has elements" \
	's/if \(!frame \|\| len < RTW_STORED_HDR_LEN \+ skip\)/if (!frame)/'
mutant "a refused frame leaves the length it was given" \
	's/\t\*ies_len = 0;\n//'
mutant "the header is taken as one byte longer" \
	's/(#define RTW_STORED_HDR_LEN\t+)24/${1}25/'
mutant "the header is taken as one byte shorter" \
	's/(#define RTW_STORED_HDR_LEN\t+)24/${1}23/'
mutant "the request's report steps over one byte more" \
	's/(#define RTW_STORED_ASSOC_REQ_SKIP\t+)2/${1}3/'
mutant "the response's report steps over one byte less" \
	's/(#define RTW_STORED_ASSOC_RSP_SKIP\t+)6/${1}5/'
mutant "the elements start one byte early" \
	's/return frame \+ RTW_STORED_HDR_LEN \+ skip;/return frame + RTW_STORED_HDR_LEN + skip - 1;/'
mutant "the elements are one byte longer than the frame holds" \
	's/\*ies_len = len - RTW_STORED_HDR_LEN - skip;/*ies_len = len - RTW_STORED_HDR_LEN - skip + 1;/'
mutant "a request counts as kept whenever a frame is there, however short" \
	's/return rtw_stored_frame_ies\(frame, len, RTW_STORED_ASSOC_REQ_SKIP, &ies_len\) != NULL;/(void)ies_len; return frame != NULL;/'
mutant "a request counts as kept whenever a length is there" \
	's/return rtw_stored_frame_ies\(frame, len, RTW_STORED_ASSOC_REQ_SKIP, &ies_len\) != NULL;/(void)ies_len; return len >= RTW_STORED_HDR_LEN + RTW_STORED_ASSOC_REQ_SKIP;/'
mutant "a request counts as kept always" \
	's/return rtw_stored_frame_ies\(frame, len, RTW_STORED_ASSOC_REQ_SKIP, &ies_len\) != NULL;/(void)ies_len; return 1;/'
mutant "the transmitter alone decides where a frame comes from" \
	's/if \(frame\[10 \+ i\] != bssid\[i\] \|\| frame\[16 \+ i\] != bssid\[i\]\)/if (frame[10 + i] != bssid[i])/'
mutant "the BSSID alone decides where a frame comes from" \
	's/if \(frame\[10 \+ i\] != bssid\[i\] \|\| frame\[16 \+ i\] != bssid\[i\]\)/if (frame[16 + i] != bssid[i])/'
mutant "the receiver's address is compared in place of the transmitter's" \
	's/frame\[10 \+ i\] != bssid\[i\]/frame[4 + i] != bssid[i]/'
mutant "one of the two addresses is enough" \
	's/(frame\[10 \+ i\] != bssid\[i\]) \|\| (frame\[16 \+ i\] != bssid\[i\])/$1 \&\& $2/'
mutant "the last byte of the addresses is not compared" \
	's/for \(i = 0; i < 6; i\+\+\) \{\n\t\tif \(frame\[10/for (i = 0; i < 5; i++) {\n\t\tif (frame[10/'
mutant "the first byte of the addresses is not compared" \
	's/for \(i = 0; i < 6; i\+\+\) \{\n\t\tif \(frame\[10/for (i = 1; i < 6; i++) {\n\t\tif (frame[10/'

mv_summary
