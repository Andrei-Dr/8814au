#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the module could report an API id it was not built with:
#   1. include/rtw_api_id.h defines RTW_API_ID once, as
#      "MAJOR.MINOR+<12 hex digits>" (lowercase), and no other source file
#      defines it;
#   2. the id is not the placeholder 0.0+000000000000, which matches no
#      description: a tree whose header was not generated must not pass, so
#      that a module with that id cannot be built from a tree that does;
#   3. os_dep/linux/os_intfs.c reports that macro and nothing else: as
#      modinfo's field (MODULE_INFO) and as the parameter rtw_api, which
#      sysfs cannot write (mode 0444) and whose value given at load time is
#      ignored (its set operation writes nothing);
#   4. 8814au.conf documents rtw_api with "(build)" where a default stands,
#      not with an id that would go stale.
#
# What the id must be for THIS tree is not checked here: the generator of the
# API description compares the header with what it computes, byte for byte
# (tools/api-manifest/gen.py --check, run by tools/api-manifest-test), in a
# tree that has it.
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the check on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

check() {
	root=$1
	bad=0
	hdr=$root/include/rtw_api_id.h
	intfs=$root/os_dep/linux/os_intfs.c
	conf=$root/8814au.conf

	# 1. the form of the id
	n=$(grep -c '^#define RTW_API_ID "[0-9][0-9]*\.[0-9][0-9]*+[0-9a-f]\{12\}"$' "$hdr")
	a=$(grep -c 'define[[:space:]][[:space:]]*RTW_API_ID' "$hdr")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "rtw_api_id.h: RTW_API_ID must be defined once, as \"MAJOR.MINOR+<12 lowercase hex digits>\" ($n well-formed of $a definitions)"
		bad=1
	}
	o=$(grep -rlE 'define[[:space:]]+RTW_API_ID' "$root/core" "$root/os_dep" "$root/hal" "$root/include" 2>/dev/null | grep -vc '/include/rtw_api_id\.h$')
	[ "$o" = 0 ] || {
		echo "RTW_API_ID is defined in $o file(s) beside include/rtw_api_id.h"
		bad=1
	}

	# 2. not the placeholder
	if grep -q '^#define RTW_API_ID "0\.0+000000000000"$' "$hdr"; then
		echo "rtw_api_id.h: the id is the placeholder 0.0+000000000000, which matches no description of this build."
		echo "  The header is generated: run tools/api-manifest/gen.py --write in a tree that has the generator, and"
		echo "  let this tree carry its header. A module must not be built to report the placeholder."
		bad=1
	fi

	# 3. what the module reports
	n=$(grep -c '^MODULE_INFO(rtw_api, RTW_API_ID);$' "$intfs")
	a=$(grep -c 'MODULE_INFO(rtw_api,' "$intfs")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "os_intfs.c: modinfo's rtw_api must be RTW_API_ID, once ($n of $a)"
		bad=1
	}
	n=$(grep -c '^static char \*rtw_api = RTW_API_ID;$' "$intfs")
	a=$(grep -Ec '(^|[^_a-zA-Z0-9>.])rtw_api[[:space:]]*=[^=]' "$intfs")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "os_intfs.c: the parameter rtw_api must start as RTW_API_ID and never be assigned again ($n initializer, $a assignments)"
		bad=1
	}
	n=$(grep -c '^module_param_cb(rtw_api, &rtw_api_param_ops, &rtw_api, 0444);$' "$intfs")
	a=$(grep -Ec 'module_param[a-z_]*\(rtw_api,' "$intfs")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "os_intfs.c: rtw_api must be a parameter with its own operations and the mode 0444, once ($n of $a)"
		bad=1
	}
	awk '/^static int rtw_api_param_set\(const char \*val, const struct kernel_param \*kp\)$/ { p = 1; next }
	     p && /param_set_|kp->arg|\*\(char \*\*\)|strscpy|strlcpy|strcpy|memcpy|kstrdup/ { w++ }
	     p && /^\treturn 0;$/ { r = NR }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(r && e == r + 1 && !w) }' "$intfs" || {
		echo "os_intfs.c: rtw_api_param_set() must ignore the value it is given: write nothing, return 0"
		bad=1
	}
	awk '/^static const struct kernel_param_ops rtw_api_param_ops = \{$/ { p = 1; next }
	     p && /^\t\.set = rtw_api_param_set,$/ { s = NR }
	     p && /^\t\.get = param_get_charp,$/ { g = NR }
	     p && /^\};/ { exit }
	     END { exit !(s && g) }' "$intfs" || {
		echo "os_intfs.c: rtw_api_param_ops must read the id with param_get_charp and set through rtw_api_param_set()"
		bad=1
	}

	# 4. the conf line
	n=$(grep -c '^#   rtw_api=(build)  ' "$conf")
	a=$(grep -c '^#   rtw_api=' "$conf")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "8814au.conf: rtw_api must be documented once, as rtw_api=(build) ($n of $a)"
		bad=1
	}

	return $bad
}

# Negative tests: each plants one defect in a scratch tree; the check must
# fail. The scratch tree gets a well-formed id first, so that the placeholder
# is one planted defect among the others and not what fails every copy.
selftest() {
	tmp=$here/check.tmp
	fail=0 total=0
	files="include/rtw_api_id.h os_dep/linux/os_intfs.c 8814au.conf"
	good='#define RTW_API_ID "1.2+0123456789ab"'

	fresh() {
		rm -rf "$tmp" && mkdir -p "$tmp/include" "$tmp/os_dep/linux" "$tmp/core" "$tmp/hal" || exit 2
		for f in $files; do
			cp "$here/../../$f" "$tmp/$f" || exit 2
		done
		GOOD=$good perl -0pi -e 's/^#define RTW_API_ID "[^"\n]*"$/$ENV{GOOD}/m' "$tmp/include/rtw_api_id.h"
		cp "$tmp/include/rtw_api_id.h" "$tmp/rtw_api_id.h.good"
	}

	neg() { # neg <name> <file> <perl substitution over the whole file>
		total=$((total + 1))
		fresh
		ref=$here/../../$2
		[ "$2" = include/rtw_api_id.h ] && ref=$tmp/rtw_api_id.h.good
		cp "$tmp/$2" "$tmp/before"
		perl -0pi -e "$3" "$tmp/$2"
		if cmp -s "$tmp/before" "$tmp/$2"; then
			echo "STALE    $1: the pattern does not match $2"
			fail=$((fail + 1))
		elif check "$tmp" >/dev/null 2>&1; then
			echo "MISSED   $1"
			fail=$((fail + 1))
		else
			echo "caught   $1"
		fi
	}

	fresh
	grep -q "^$good\$" "$tmp/include/rtw_api_id.h" || { echo "the scratch header did not take a well-formed id"; rm -rf "$tmp"; exit 2; }
	check "$tmp" >/dev/null 2>&1 || { echo "the check fails on a scratch tree with a well-formed id:"; check "$tmp"; rm -rf "$tmp"; exit 2; }

	h=include/rtw_api_id.h
	neg "the placeholder id" $h 's/^#define RTW_API_ID "[^"\n]*"$/#define RTW_API_ID "0.0+000000000000"/m'
	neg "an id with a hash of 11 digits" $h 's/\+0123456789ab"/+0123456789a"/'
	neg "an id with a hash of 13 digits" $h 's/\+0123456789ab"/+0123456789abc"/'
	neg "an id with capital hex digits" $h 's/\+0123456789ab"/+0123456789AB"/'
	neg "an id without a minor number" $h 's/"1\.2\+/"1+/'
	neg "an id without its hash" $h 's/"1\.2\+0123456789ab"/"1.2"/'
	neg "an empty id" $h 's/"1\.2\+0123456789ab"/""/'
	neg "the id defined twice" $h 's/^(#define RTW_API_ID "[^\n]*\n)/$1#undef RTW_API_ID\n#define RTW_API_ID "9.9+ffffffffffff"\n/m'
	neg "no id at all" $h 's/^#define RTW_API_ID "[^\n]*\n//m'

	i=os_dep/linux/os_intfs.c
	neg "the id defined again where it is reported" $i 's/^(MODULE_INFO\(rtw_api, RTW_API_ID\);)$/#undef RTW_API_ID\n#define RTW_API_ID "9.9+ffffffffffff"\n$1/m'
	neg "modinfo carries an id written by hand" $i 's/^MODULE_INFO\(rtw_api, RTW_API_ID\);$/MODULE_INFO(rtw_api, "1.2+0123456789ab");/m'
	neg "modinfo carries no id" $i 's/^MODULE_INFO\(rtw_api, RTW_API_ID\);\n//m'
	neg "the parameter starts from an id written by hand" $i 's/^static char \*rtw_api = RTW_API_ID;$/static char *rtw_api = "1.2+0123456789ab";/m'
	neg "sysfs can write the parameter" $i 's/^module_param_cb\(rtw_api, &rtw_api_param_ops, &rtw_api, 0444\);$/module_param_cb(rtw_api, \&rtw_api_param_ops, \&rtw_api, 0644);/m'
	neg "a plain string parameter: a value given at load time is taken" $i 's/^module_param_cb\(rtw_api, &rtw_api_param_ops, &rtw_api, 0444\);$/module_param(rtw_api, charp, 0444);/m'
	neg "the set operation takes the value" $i 's/(static int rtw_api_param_set\(const char \*val, const struct kernel_param \*kp\)\n\{\n)/$1\tif (val)\n\t\treturn param_set_charp(val, kp);\n/'
	neg "the set operation is the kernel one" $i 's/^\t\.set = rtw_api_param_set,$/\t.set = param_set_charp,/m'
	neg "the set operation refuses: a stray option keeps the driver from loading" $i 's/(static int rtw_api_param_set\(const char \*val, const struct kernel_param \*kp\)\n\{\n[^\n]*\n)\treturn 0;/$1\treturn -EPERM;/'
	neg "the id is assigned again later" $i 's/^(MODULE_PARM_DESC\(rtw_api, [^\n]*\n)/$1\nstatic void later(void)\n{\n\trtw_api = "9.9+ffffffffffff";\n}\n/m'

	c=8814au.conf
	neg "the conf documents an id that goes stale" $c 's/^#   rtw_api=\(build\)  /#   rtw_api=1.2+0123456789ab  /m'
	neg "the conf does not document the parameter" $c 's/^#   rtw_api=\(build\)  [^\n]*\n//m'

	rm -rf "$tmp"
	echo "api-id-test: $((total - fail)) of $total negative tests caught"
	[ "$fail" -eq 0 ]
}

if [ "${1:-}" = "--selftest" ]; then
	selftest
	exit $?
fi

ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
if check "$ROOT"; then
	echo "api-id-test: the module reports the id of include/rtw_api_id.h ($(sed -n 's/^#define RTW_API_ID "\(.*\)"$/\1/p' "$ROOT/include/rtw_api_id.h")), and only that"
else
	echo "api-id-test: FAILED"
	exit 1
fi
