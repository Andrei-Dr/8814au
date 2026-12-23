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
# a kill counts only with a failure line the harness prints: main.c:51 FAIL(),
# main.c:55 die()
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
# or the data race the thread-sanitized build reports (Makefile:26 and :44,
# halt_on_error): the lock mutants are caught only there
MV_FAIL=$MV_FAIL'|^WARNING: ThreadSanitizer: data race'
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_mlme.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/rtw_mlme.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core check >"$tmp/run.log" 2>&1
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
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

C=core/rtw_mlme.c
H=include/rtw_mlme.h
LOCK='\t_enter_critical_bh\(&mlme->ie_lock, &irqL\);\n'
UNLOCK='\t_exit_critical_bh\(&mlme->ie_lock, &irqL\);\n'
# a lock taken out leaves its flags used, so the mutant still compiles
NOLOCK='\t(void)irqL;\n'

mutant "set: the swap is not locked" $C \
	"s/${LOCK}(\told = mlme->ie\[id\];\n\tmlme->ie\[id\] = blk;\n)${UNLOCK}/${NOLOCK}\$1/"
mutant "get: the IE is held unlocked" $C \
	"s/${LOCK}(\tblk = mlme->ie\[id\];\n\tif \(blk\)\n\t\tATOMIC_INC\(&blk->ref\);\n)${UNLOCK}/${NOLOCK}\$1/"
mutant "copy: the IEs are read unlocked" $C \
	"s/${LOCK}(\tfor \(id = 0; id < RTW_MLME_IE_NUM; id\+\+\) \{\n\t\tif \(!\(ids & BIT\(id\)\)\)\n\t\t\tcontinue;\n\t\tif \(!mlme->ie\[id\]\))/${NOLOCK}\$1/; s/(unlock:\n)${UNLOCK}/\$1/"
mutant "set: the old IE is let go under the lock" $C \
	"s/${UNLOCK}\n(\trtw_mlme_put_ie\(old\);\n)/\$1\t_exit_critical_bh(&mlme->ie_lock, &irqL);\n/"
mutant "set: the block is allocated under the lock" $C \
	"s/(\tif \(ie && ie_len\) \{\n\t\tblk = rtw_malloc)/\t_enter_critical_bh(&mlme->ie_lock, &irqL);\n\$1/; s/\n${LOCK}(\told = mlme->ie\[id\];)/\n\$1/"
mutant "set: the old IE is never let go" $C \
	's/\trtw_mlme_put_ie\(old\);\n\treturn ret;/\t(void)old;\n\treturn ret;/'
mutant "set: the block keeps the caller's bytes uncopied" $C \
	's/\t\t\t_rtw_memcpy\(blk->data, ie, ie_len\);\n//'
mutant "set: the length kept is not the IE's" $C \
	's/\t\t\tblk->len = ie_len;/\t\t\tblk->len = ie_len - 1;/'
mutant "set: an allocation failure keeps the old IE" $C \
	's/\tmlme->ie\[id\] = blk;\n/\tif (blk || !ie_len)\n\t\tmlme->ie[id] = blk;\n\telse\n\t\told = NULL;\n/'
mutant "set: an allocation failure does not fail" $C \
	's/\t\t} else\n\t\t\tret = _FAIL;/\t\t}/'
mutant "set: an IE of no bytes is kept" $C \
	's/\tif \(ie && ie_len\) \{\n\t\tblk = rtw_malloc/\tif (ie) {\n\t\tblk = rtw_malloc/'
mutant "set: an id past the table is taken" $C \
	's/(\tint ret = _SUCCESS;\n\n\tif \(id )>=( RTW_MLME_IE_NUM\))/$1>$2/'
mutant "get: an id past the table is held" $C \
	's/(\tstruct rtw_mlme_ie \*blk;\n\n\tif \(id )>=( RTW_MLME_IE_NUM\))/$1>$2/'
mutant "get: the hold takes no reference" $C \
	's/\tif \(blk\)\n\t\tATOMIC_INC\(&blk->ref\);\n//'
mutant "put: a holder frees the block another one holds" $C \
	's/ATOMIC_DEC_RETURN\(&blk->ref\) == 0/ATOMIC_DEC_RETURN(\&blk->ref) <= 1/'
mutant "put: nothing to let go is not checked" $C \
	's/if \(blk && ATOMIC_DEC_RETURN/if (ATOMIC_DEC_RETURN/'
mutant "put: the block is freed with another size" $C \
	's/rtw_mfree\(blk, sizeof\(\*blk\) \+ blk->len\);/rtw_mfree(blk, blk->len);/'
mutant "copy: an IE not set does not stop the copy" $C \
	's/\t\t\tlen = 0;\n\t\t\tgoto unlock;/\t\t\tif (0)\n\t\t\t\tgoto unlock;\n\t\t\tcontinue;/; s/(\t\t\t_rtw_memcpy\(dst \+ off)/\t\t\tif (!mlme->ie[id])\n\t\t\t\tcontinue;\n$1/'
mutant "copy: an id outside the table is taken" $C \
	's/if \(!ids \|\| \(ids & ~RTW_MLME_IE_ALL\)\)/if (!ids)/'
mutant "copy: a count copies" $C \
	's/\t\} else if \(dst\) \{\n\t\tu32 off = 0;/\t} else if (1) {\n\t\tu32 off = 0;/'
mutant "copy: the room is not tested" $C \
	's/if \(dst && len > room\)/if (0 \&\& dst \&\& len > room)/'
mutant "copy: a copy that fills the room exactly is refused" $C \
	's/if \(dst && len > room\)/if (dst \&\& len >= room)/'
mutant "copy: a copy that does not fit says nothing" $C \
	's/\t\tif \(no_room\)\n\t\t\t\*no_room = true;\n//'
mutant "copy: a copy that does not fit is made anyway" $C \
	's/\t\tlen = 0;\n\t\} else if \(dst\) \{/\t} else if (dst) {/'
mutant "copy: the IEs overlap" $C \
	's/\t\t\toff \+= mlme->ie\[id\]->len;\n//'
mutant "ids: the last IE is not among all" $H \
	's/#define RTW_MLME_IE_ALL \(BIT\(RTW_MLME_IE_NUM\) - 1\)/#define RTW_MLME_IE_ALL (BIT(RTW_MLME_IE_NUM - 1) - 1)/'

rm -rf "$tmp"
mv_summary
