#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail. A mutant that
# survives means that rule is not tested; a pattern that no longer matches the
# file is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_phydm_hold.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:34,43,252
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^FAIL: RTW_PHYDM_HOLD_PATTERN '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a changed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# The scratch copy must pass before any rule is changed: a harness that
# fails by itself would report every mutant killed.
rm -rf "$tmp" && mkdir "$tmp" || exit 2
cp "$inc/$file" "$tmp"/
if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the unchanged header fails its tests (see $tmp/)"
	exit 2
fi

# the grammar
mutant "a subsystem named twice in one write is taken" \
	's/\t\tif \(seen & bit\)\n\t\t\treturn -1;\t\/\* named twice \*\/\n//'
mutant "a name is matched by its beginning" \
	's/\treturn w\[len\] == .\\0.;/\treturn 1;/'
mutant "a word is matched by its beginning: the rest of the write is not compared" \
	's/\t\tif \(w\[i\] == .\\0. \|\| s\[i\] != w\[i\]\)/\t\tif (w[i] == 0 || (i == 0 \&\& s[i] != w[i]))/'
mutant "a value of the wrong length is read by its first bytes" \
	's/if \(vlen != \(size_t\)\(3 \* nval - 1\)\)/if (vlen < (size_t)(3 * nval - 1))/'
mutant "the bytes of edcca need no colon between them" \
	's/\t\t\t\tif \(k > 0 && v\[3 \* k - 1\] != .:.\)\n\t\t\t\t\treturn -1;\n//'
mutant "g is a hex digit" \
	"s/c >= 'a' && c <= 'f'/c >= 'a' \\&\\& c <= 'g'/"
mutant "a digit that is no hex digit reads as zero" \
	's/\t\t\t\tif \(hi < 0 \|\| lo < 0\)\n\t\t\t\t\treturn -1;\n/\t\t\t\tif (hi < 0)\n\t\t\t\t\thi = 0;\n\t\t\t\tif (lo < 0)\n\t\t\t\t\tlo = 0;\n/'
mutant "the subsystems without a value take one" \
	's/\tif \(id == RTW_PHYDM_HOLD_DTP \|\| id == RTW_PHYDM_HOLD_RA\)\n\t\treturn 0;\n//'
mutant "dynamic TX power takes a value" \
	's/id == RTW_PHYDM_HOLD_DTP \|\| id == RTW_PHYDM_HOLD_RA/id == RTW_PHYDM_HOLD_RA/'
mutant "the rate mask takes a value" \
	's/id == RTW_PHYDM_HOLD_DTP \|\| id == RTW_PHYDM_HOLD_RA/id == RTW_PHYDM_HOLD_DTP/'
mutant "the subsystem without a value takes any word for hold" \
	's/\t\t\tif \(!rtw_phydm_hold_is\(v, vlen, "hold"\)\)\n\t\t\t\treturn -1;\t[^\n]*\n//'
mutant "hold is taken for a subsystem that has a value" \
	's/\} else if \(nval == 0\) \{/} else if (nval == 0 || rtw_phydm_hold_is(v, vlen, "hold")) {/'
mutant "none is not read: it is a name without a value" \
	's/\tif \(rtw_phydm_hold_is\(s, len, "none"\)\) \{/\tif (0) {/'

# the grammar define: a loosened value shape must put the drift test in conflict
# with the parser it is held against
mutant "the manifest grammar lets the gain take a whole byte" \
	's/\[0-7\]\[0-9a-fA-F\]/[0-9a-fA-F][0-9a-fA-F]/g'
mutant "the manifest grammar lets the crystal cap take a whole byte" \
	's/\[0-3\]\[0-9a-fA-F\]/[0-9a-fA-F][0-9a-fA-F]/g'
mutant "the manifest grammar lets dynamic TX power take a value" \
	's/dtp=\(hold\|auto\)/dtp=(hold|auto|[0-9a-fA-F]{2})/g'
mutant "the manifest grammar lets the rate mask take a value" \
	's/ra=\(hold\|auto\)/ra=(hold|auto|[0-9a-fA-F]{2})/g'
mutant "the manifest grammar reads edcca as one byte" \
	's/\[0-9a-fA-F\]\{2\}:\[0-9a-fA-F\]\{2\}/[0-9a-fA-F]{2}/g'
mutant "the manifest grammar drops the release word" \
	's/\|auto\)//g'
mutant "the manifest grammar drops the release of the gain only" \
	's/igi=\(\[0-7\]\[0-9a-fA-F\]\|auto\)/igi=([0-7][0-9a-fA-F])/g'
mutant "the manifest grammar reads any letter as a hex digit" \
	's/\[0-9a-fA-F\]/[0-9a-zA-Z]/g'
mutant "the manifest grammar is not anchored at the end" \
	's/\)\$"/\)"/'
mutant "the manifest grammar is not anchored at the start" \
	's/"\^\(none/"(none/'

# the ranges: the width of each register field
mutant "a value one above the register field is taken" \
	's/if \(hi \* 16 \+ lo > rtw_phydm_hold_max\(id\)\)/if (hi * 16 + lo > rtw_phydm_hold_max(id) + 1)/'
mutant "a value at the top of the register field is refused" \
	's/if \(hi \* 16 \+ lo > rtw_phydm_hold_max\(id\)\)/if (hi * 16 + lo >= rtw_phydm_hold_max(id))/'
mutant "the gain takes a whole byte" \
	's/return 0x7f;\t\/\* 7 bits \*\//return 0xff;/'
mutant "the crystal cap takes 7 bits" \
	's/return 0x3f;\t\/\* 6 bits \*\//return 0x7f;/'
mutant "the value is not checked against the register field" \
	's/\t\t\t\tif \(hi \* 16 \+ lo > rtw_phydm_hold_max\(id\)\)\n\t\t\t\t\treturn -1;\t[^\n]*\n//'

# what a write leaves held
mutant "the bytes of edcca are held in the other order" \
	's/bytes\[k\] = \(u8\)\(hi \* 16 \+ lo\);/bytes[nval - 1 - k] = (u8)(hi * 16 + lo);/'
mutant "a write starts from nothing held: it drops the holds it does not name" \
	's/struct rtw_phydm_hold_set set = \*cur;/struct rtw_phydm_hold_set set = { 0 };/'
mutant "auto holds" \
	's/\t\t\tset\.held &= \(u8\)~bit;/\t\t\tset.held |= bit;/'
mutant "auto releases every hold" \
	's/\t\t\tset\.held &= \(u8\)~bit;/\t\t\tset.held = 0;/'
mutant "auto leaves the hold in" \
	's/\t\t\tset\.held &= \(u8\)~bit;/\t\t\t;/'
mutant "a value holds nothing" \
	's/(\t\t\t\tbytes\[k\] = \(u8\)\(hi \* 16 \+ lo\);\n\t\t\t\}\n)\t\t\tset\.held \|= bit;/$1/'
mutant "none leaves the holds in" \
	's/\t\tout->held = 0;/\t\tout->held = cur->held;/'
mutant "none names nothing: no register is handed back" \
	's/\t\t\*named = RTW_PHYDM_HOLD_ALL;/\t\t*named = 0;/'
mutant "a write names every subsystem" \
	's/\t\*named = seen;/\t*named = RTW_PHYDM_HOLD_ALL;/'
mutant "a refused write leaves the items before the bad one held" \
	's/(\t\tset\.val\[id\]\[0\] = bytes\[0\];\n)/\t\t*out = set;\n$1/'

# the newline of a sysfs write
mutant "every trailing blank is trimmed" \
	"s/s\\[len - 1\\] == '\\\\n'/s[len - 1] <= ' '/"
mutant "nothing is trimmed" \
	"s/\\(len > 0 && s\\[len - 1\\] == '\\\\n'\\) \\? len - 1 : len/len/"

# what a read prints
mutant "a read prints the bytes of edcca in the other order" \
	's/hex\[hw->val\[id\]\[k\] >> 4\];\n\t\t\tbuf\[n\+\+\] = hex\[hw->val\[id\]\[k\] & 0xf\];/hex[hw->val[id][nval - 1 - k] >> 4];\n\t\t\tbuf[n++] = hex[hw->val[id][nval - 1 - k] & 0xf];/'
mutant "a read prints the two digits of a byte in the other order" \
	's/(buf\[n\+\+\] = hex\[hw->val\[id\]\[k\]) >> 4(\];\n\t\t\tbuf\[n\+\+\] = hex\[hw->val\[id\]\[k\]) & 0xf\]/$1 \& 0xf$2 >> 4]/'
mutant "a register that was not read prints a value" \
	's/\t\tif \(unread & \(1u << id\)\) \{\n\t\t\tbuf\[n\+\+\] = .\?.;\n\t\t\tcontinue;\n\t\t\}\n//'
mutant "a read prints the subsystems that are not held too" \
	's/\t\tif \(!\(hw->held & \(1u << id\)\)\)\n\t\t\tcontinue;\n//'
mutant "a read with nothing held prints an empty line" \
	's/\tif \(n == 0\) \{\n\t\tconst char \*p;/\tif (0) {\n\t\tconst char *p;/'
mutant "a read prints uppercase digits" \
	's/"0123456789abcdef"/"0123456789ABCDEF"/'
mutant "a read writes into a buffer too small for the longest line" \
	's/\tif \(size < RTW_PHYDM_HOLD_FMT_LEN\)\n\t\treturn 0;\n//'
mutant "a read leaves its line unterminated" \
	's/\tbuf\[n\] = .\\0.;\n//'

rm -rf "$tmp"
mv_summary
