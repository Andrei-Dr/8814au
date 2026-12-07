#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when a *.c or *.h file of the driver declares an array of length zero.
#
# The tail of a structure that is allocated longer than its type is a C99
# flexible array member, "type name[];". Written the old way, "type name[0];",
# the member has size zero, and a kernel built with CONFIG_FORTIFY_SOURCE and
# -fstrict-flex-arrays=3 (v6.5 and later with a compiler that has the flag)
# holds every memcpy() and strlen() on it to that size: the copy warns and
# the strlen() stops the kernel. CONFIG_UBSAN_BOUNDS reports an index into it
# the same way.
#
# A declaration is a line of the form "type name[0];", with or without an
# attribute before the semicolon. Files under tools/ do not count.
#
# SKIP names the headers the audit does not read. Each of them must be a
# file that no source file includes: an include of one fails the audit.
#   include/ieee80211_ext.h   no file includes it. Its zero-length members
#                             close structures inside a union, and without
#                             a build of the header there is nothing to
#                             check a change of it against.
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

SKIP="include/ieee80211_ext.h"

here=$(cd "$(dirname "$0")" && pwd) || exit 2

audit() {
	root=$1
	bad=0

	found=$(cd "$root" && find . \( -path ./tools -o -name .git \) -prune -o \
		-type f \( -name '*.c' -o -name '*.h' \) -print | sed 's|^\./||' | sort |
		while read -r f; do
			case " $SKIP " in (*" $f "*) continue ;; esac
			perl -ne 'print "$ARGV:$.: $_" if /^\s*(?!(?:return|goto|case|else|do|sizeof)\b)(?:[A-Za-z_]\w*[\s*]+)+[A-Za-z_]\w*\s*\[\s*0[xX]?0*\s*\]\s*(?:__\w+\s*(?:\(\(.*?\)\))?\s*)*;/; close ARGV if eof' "$f"
		done)
	if [ -n "$found" ]; then
		echo "$found"
		echo "zero-length-array-audit: the lines above declare an array of length zero; write \"name[]\""
		bad=1
	fi

	for f in $SKIP; do
		[ -f "$root/$f" ] || continue
		inc=$(cd "$root" && grep -rnE --include='*.c' --include='*.h' \
			"^[[:space:]]*#[[:space:]]*include[[:space:]]*[<\"]([^\">]*/)?$(basename "$f")[\">]" . | sed 's|^\./||')
		if [ -n "$inc" ]; then
			echo "$inc"
			echo "zero-length-array-audit: $f is included now; audit it (take it out of SKIP)"
			bad=1
		fi
	done
	return $bad
}

# the negative tests: each change to a scratch copy of the headers must fail
selftest() {
	src=$1
	tmp=$(mktemp -d "${TMPDIR:-/tmp}/zla-audit.XXXXXX") || exit 2
	trap 'rm -rf "$tmp"' EXIT INT TERM
	n=0
	fails=0
	mutant() {
		# $1 name, $2 file, $3 perl expression that edits it; $4 count of edits it must make
		n=$((n + 1))
		rm -rf "$tmp/t"
		mkdir -p "$tmp/t/include" "$tmp/t/core"
		cp "$src"/include/*.h "$tmp/t/include/" || exit 2
		cp "$src/core/rtw_rf.c" "$tmp/t/core/" || exit 2
		c=$(perl -i -pe "$3" "$tmp/t/$2" 2>&1; perl -ne 'BEGIN { $c = 0 } $c++ if /ZLA_MUTANT/; END { print $c }' "$tmp/t/$2")
		if [ "$c" != "$4" ]; then
			echo "selftest $1: the edit of $2 made $c changes, not $4"
			fails=$((fails + 1))
			return
		fi
		if audit "$tmp/t" >/dev/null 2>&1; then
			echo "selftest $1: the audit passed a tree it must fail"
			fails=$((fails + 1))
		fi
	}
	# the scratch copy as it is must pass, or the mutants prove nothing
	rm -rf "$tmp/t"; mkdir -p "$tmp/t/include" "$tmp/t/core"
	cp "$src"/include/*.h "$tmp/t/include/" && cp "$src/core/rtw_rf.c" "$tmp/t/core/" || exit 2
	audit "$tmp/t" >/dev/null 2>&1 || { echo "selftest: the unchanged scratch copy fails the audit"; exit 1; }

	mutant plain include/hal_data.h 's|^\tchar regd_name\[\];|\tchar regd_name[0]; /* ZLA_MUTANT */|' 1
	mutant spaced include/rtw_rf.h 's|^\tchar regd_name\[\];|\tchar  regd_name [ 0 ] ; /* ZLA_MUTANT */|' 1
	mutant pointer include/osdep_service.h 's|^\tvoid \*bufs\[\];|\tvoid *bufs[0]; /* ZLA_MUTANT */|' 1
	mutant attribute include/rtw_cmd.h 's|^\tunsigned char ie\[\];|\tunsigned char ie[0] __attribute__((packed)); /* ZLA_MUTANT */|' 4
	mutant hex include/ip.h 's|^\tunsigned char __data\[\];|\tunsigned char __data[0x0]; /* ZLA_MUTANT */|' 1
	mutant include-skipped core/rtw_rf.c 's|^#include <drv_types.h>|#include <drv_types.h>\n#include <ieee80211_ext.h> /* ZLA_MUTANT */|' 1

	if [ "$fails" -ne 0 ]; then
		echo "zero-length-array-audit: $fails of $n negative tests failed"
		exit 1
	fi
	echo "zero-length-array-audit: $n of $n negative tests fail the audit"
}

ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
if [ "${1:-}" = "--selftest" ]; then
	selftest "$ROOT"
	exit 0
fi
audit "$ROOT" || exit 1
echo "zero-length-array-audit: no zero-length array declaration"
