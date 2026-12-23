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
# a kill counts only with the test's failure line (main.c:107 prints
# "main.c:<line>: <check>"), or a sanitizer report, which names the fault (the
# test is built with -fsanitize, Makefile:20 and :22)
MV_FAIL='^main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

FILES="hal/rtl8814a/usb/rtl8814au_xmit.c hal/hal_intf.c"

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/hal/rtl8814a/usb" "$tmp/gen" || exit 2
	for f in $FILES; do
		cp "$root/$f" "$tmp/$f" || exit 2
	done
}

mk() {
	make -s USB="$tmp/hal/rtl8814a/usb" HAL="$tmp/hal" GEN="$tmp/gen" OUT="$tmp/t" "$@"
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

U=hal/rtl8814a/usb/rtl8814au_xmit.c

mutant "a backtrace for every such frame" $U \
	's/if \(WARN\(n == 1, /if (WARN(n >= 1, /'
mutant "one count for every adapter" $U \
	's/\tint n = ATOMIC_INC_RETURN\(&padapter->xmitpriv.tx_frag_drop\);/\tstatic ATOMIC_T all;\n\tint n = ATOMIC_INC_RETURN(\&all);/'
mutant "no line for the later ones" $U \
	's/\tif \(__ratelimit\(&rs\)\)\n\t\tpr_warn\(.*?\);\n//s'
mutant "a line also after the backtrace" $U \
	's/(\t\t FUNC_ADPT_ARG\(padapter\), nr_frags\)\))\n\t\treturn;\n/$1\n\t\t;\n/'
mutant "lines without the rate limit" $U \
	's/\tif \(__ratelimit\(&rs\)\)\n/\tif (1)\n/'
mutant "line with the total for the fragment count" $U \
	's/FUNC_ADPT_ARG\(padapter\), nr_frags, n\);/FUNC_ADPT_ARG(padapter), n, nr_frags);/'
mutant "backtrace without the fragment count" $U \
	's/" drop a frame of %u fragments\\n",\n(\t\t FUNC_ADPT_ARG\(padapter\)), nr_frags\)\)/" drop a frame of %u fragments\\n",\n$1, 1)\)/'
mutant "frame not counted" $U \
	's/(\t\trtw_dump_xframe_frag_drop\(padapter, pattrib->nr_frags\);\n)/\t\tif (0)\n$1/'
mutant "dropped frame not in tx_drop" $U \
	's/(\t\trtw_free_xmitframe\(pxmitpriv, pxmitframe\);\n)\t\tpxmitpriv->tx_drop\+\+;\n(\t\treturn _FAIL;)/$1$2/'
mutant "frame of one fragment dropped" $U \
	's/if \(pattrib->nr_frags != 1\) \{/if (pattrib->nr_frags != 2) {/'

H=hal/hal_intf.c

mutant "a refused management frame logged without the rate limit" $H \
	's/\t\t\tif \(__ratelimit\(&rs\)\)/\t\t\tif (1)/'
mutant "a refused management frame sent after the drop" $H \
	's/\t\t\trtw_free_xmitframe\(&padapter->xmitpriv, pmgntframe\);\n\t\t\treturn _FAIL;\n/\t\t\trtw_free_xmitframe(&padapter->xmitpriv, pmgntframe);\n/'
mutant "a refused management frame not counted in tx_drop" $H \
	's/\t\t\tpadapter->xmitpriv\.tx_drop\+\+;\n//'
mutant "a refused management frame kept, not freed with its buffer" $H \
	's/\t\t\trtw_free_xmitbuf\(&padapter->xmitpriv, pmgntframe->pxmitbuf\);\n//'
mutant "a refused management frame's buffer not freed" $H \
	's/\t\t\trtw_free_xmitframe\(&padapter->xmitpriv, pmgntframe\);\n//'
mutant "an injected management frame asked of the protection rule" $H \
	's/\tif \(!pmgntframe->attrib\.inject\.injected &&/\tif (1 \&\&/'
mutant "a mesh link asked of the protection rule" $H \
	's/\(!MLME_IS_MESH\(padapter\)/(!0/'
mutant "the refused frame's length missing from the line" $H \
	's/FUNC_ADPT_ARG\(padapter\), pmgntframe->attrib\.pktlen\);/FUNC_ADPT_ARG(padapter), 0u);/'

mv_summary
