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
#      not with an id that would go stale;
#   5. the build itself refuses the placeholder: the placeholder header (and
#      no generated one) defines the marker RTW_API_ID_PLACEHOLDER, and
#      os_intfs.c stops the compile on it with #error right after the
#      header's include; compiled here with the host's cc (CC) both ways.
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
	a=$(grep -Ec 'define[[:space:]]+RTW_API_ID([[:space:]]|$)' "$hdr")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "rtw_api_id.h: RTW_API_ID must be defined once, as \"MAJOR.MINOR+<12 lowercase hex digits>\" ($n well-formed of $a definitions)"
		bad=1
	}
	o=$(grep -rlE 'define[[:space:]]+RTW_API_ID([[:space:]]|$)' "$root/core" "$root/os_dep" "$root/hal" "$root/include" 2>/dev/null | grep -vc '/include/rtw_api_id\.h$')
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
	a=$(grep -Ec 'module_param[a-z_]*\(.*(^|[^A-Za-z0-9_])rtw_api([^A-Za-z0-9_]|$)' "$intfs")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "os_intfs.c: rtw_api must be a parameter with its own operations and the mode 0444, once ($n of $a)"
		bad=1
	}
	awk '/^static int rtw_api_param_set\(const char \*val, const struct kernel_param \*kp\)$/ { p = 1; next }
	     p && /param_set_|kp->arg|\*\(char \*\*\)|strscpy|strlcpy|strcpy|memcpy|kstrdup/ { w++ }
	     p && /(^|[^A-Za-z0-9_])return([^A-Za-z0-9_]|$)/ { nr++ }
	     p && /^\treturn 0;$/ { r = NR }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(r && e == r + 1 && nr == 1 && !w) }' "$intfs" || {
		echo "os_intfs.c: rtw_api_param_set() must ignore the value it is given: write nothing, return 0, and have no other return"
		bad=1
	}
	awk '/^static const struct kernel_param_ops rtw_api_param_ops = \{$/ { p = 1; next }
	     p && /^\t\.set = rtw_api_param_set,$/ { s = NR }
	     p && /^\t\.get = param_get_charp,$/ { g = NR }
	     p && /^\t\.flags = KERNEL_PARAM_OPS_FL_NOARG,/ { f = NR }
	     p && /^\};/ { exit }
	     END { exit !(s && g && f) }' "$intfs" || {
		echo "os_intfs.c: rtw_api_param_ops must read the id with param_get_charp and set through rtw_api_param_set(), and carry .flags = KERNEL_PARAM_OPS_FL_NOARG"
		bad=1
	}

	# 4. the conf line
	n=$(grep -c '^#   rtw_api=(build)  ' "$conf")
	a=$(grep -c '^#   rtw_api=' "$conf")
	[ "$n" = 1 ] && [ "$a" = 1 ] || {
		echo "8814au.conf: rtw_api must be documented once, as rtw_api=(build) ($n of $a)"
		bad=1
	}

	# 5. the build refuses the placeholder: os_intfs.c has one guard, right
	# after the header's include, that stops the compile on the marker; only
	# the placeholder header defines the marker, and nothing takes it away.
	awk '$0 == "#include <rtw_api_id.h>" { inc++; if (inc == 1) i = NR; next }
	     /RTW_API_ID_PLACEHOLDER/ { m++ }
	     $0 == "#ifdef RTW_API_ID_PLACEHOLDER" { g++; if (g == 1) s = NR; next }
	     s && NR == s + 1 && /^#error "include\/rtw_api_id\.h is the placeholder / { e = NR; next }
	     e && NR == e + 1 && $0 == "#endif" { f = NR }
	     END { exit !(inc == 1 && g == 1 && m == 1 && s == i + 1 && e && f) }' "$intfs" || {
		echo "os_intfs.c: right after #include <rtw_api_id.h> must stand, once and alone, the guard"
		echo "  #ifdef RTW_API_ID_PLACEHOLDER / #error \"include/rtw_api_id.h is the placeholder ...\" / #endif"
		echo "  (the marker is named nowhere else in the file)"
		bad=1
	}
	n=$(grep -c '^#define RTW_API_ID_PLACEHOLDER$' "$hdr")
	a=$(grep -c 'RTW_API_ID_PLACEHOLDER' "$hdr")
	p=$(grep -c '^#define RTW_API_ID "0\.0+000000000000"$' "$hdr")
	{ [ "$p" = 1 ] && [ "$n" = 1 ] && [ "$a" = 1 ]; } || { [ "$p" = 0 ] && [ "$a" = 0 ]; } || {
		echo "rtw_api_id.h: the marker RTW_API_ID_PLACEHOLDER is defined (once) exactly when the id is the placeholder"
		echo "  (placeholder $p, marker defined $n of $a mentions)"
		bad=1
	}
	o=$(grep -rl 'RTW_API_ID_PLACEHOLDER' "$root/core" "$root/os_dep" "$root/hal" "$root/include" 2>/dev/null |
		grep -Evc '/include/rtw_api_id\.h$|/os_dep/linux/os_intfs\.c$')
	[ "$o" = 0 ] || {
		echo "RTW_API_ID_PLACEHOLDER is named in $o file(s) beside rtw_api_id.h and the guard in os_intfs.c"
		bad=1
	}
	# What the guard does, compiled: the header and the guard as os_intfs.c has
	# them build, and the same with the marker defined stop with the #error.
	t=$(mktemp -d "${TMPDIR:-/tmp}/api-id-guard.XXXXXX") || exit 2
	{
		echo '#include <rtw_api_id.h>'
		awk '$0 == "#ifdef RTW_API_ID_PLACEHOLDER" { p = 1 } p { print } p && $0 == "#endif" { exit }' "$intfs"
		echo 'const char rtw_api_id_guard_test[] = RTW_API_ID;'
	} >"$t/tu.c"
	if ! ${CC:-cc} -fsyntax-only -I "$root/include" "$t/tu.c" >"$t/plain" 2>&1 && [ "$p" = 0 ]; then
		echo "the header and the guard of os_intfs.c do not compile without the marker:"
		sed 's/^/  /' "$t/plain"
		bad=1
	fi
	if ${CC:-cc} -fsyntax-only -DRTW_API_ID_PLACEHOLDER -I "$root/include" "$t/tu.c" >"$t/marked" 2>&1 ||
		! grep -q 'error.*include/rtw_api_id\.h is the placeholder' "$t/marked"; then
		echo "the guard of os_intfs.c does not stop the compile of a header that defines the marker"
		bad=1
	fi
	rm -rf "$t"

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
		GOOD=$good perl -0pi -e 's/^#define RTW_API_ID "[^"\n]*"$/$ENV{GOOD}/m; s/^#define RTW_API_ID_PLACEHOLDER\n//m' "$tmp/include/rtw_api_id.h"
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
	neg "the operations take no bare option: \"rtw_api\" without a value is an error" $i 's/^\t\.flags = KERNEL_PARAM_OPS_FL_NOARG,[^\n]*\n//m'
	neg "the set operation refuses a value before its final return 0" $i 's/(static int rtw_api_param_set\(const char \*val, const struct kernel_param \*kp\)\n\{\n)/$1\tif (val)\n\t\treturn -EPERM;\n/'
	neg "a second, writable parameter over the same variable" $i 's/^(MODULE_PARM_DESC\(rtw_api, [^\n]*\n)/$1module_param_named(rtw_api_id, rtw_api, charp, 0644);\n/m'

	gd='#ifdef RTW_API_ID_PLACEHOLDER\n#error "[^\n]*"\n#endif\n'
	neg "the build does not refuse the placeholder: no guard" $i "s/^$gd//m"
	neg "the guard only warns" $i 's/^(#ifdef RTW_API_ID_PLACEHOLDER\n)#error /$1#warning /m'
	neg "the guard tests the opposite" $i 's/^#ifdef RTW_API_ID_PLACEHOLDER$/#ifndef RTW_API_ID_PLACEHOLDER/m'
	neg "the guard is compiled out" $i 's/^(#ifdef RTW_API_ID_PLACEHOLDER\n)/#if 0\n$1/m; s/^(#error "include[^\n]*\n#endif\n)/$1#endif\n/m'
	neg "the guard stands before the header's include" $i "s/^(#include <rtw_api_id.h>\\n)($gd)/\$2\$1/m"
	neg "the marker is taken away before the guard" $i 's/^(#include <rtw_api_id.h>\n)/$1#undef RTW_API_ID_PLACEHOLDER\n/m'
	neg "the guard names no reason" $i 's/^(#ifdef RTW_API_ID_PLACEHOLDER\n#error )"[^"\n]*"/$1"bad header"/m'
	neg "the guard stands twice" $i "s/^($gd)/\$1\$1/m"
	neg "the marker beside a well-formed id" $h 's/^(#define RTW_API_ID "[^\n]*\n)/$1#define RTW_API_ID_PLACEHOLDER\n/m'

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
