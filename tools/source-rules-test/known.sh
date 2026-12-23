#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# known.sh <tree>: the CONFIG_ symbols set when the module is built, one per
# line, for rules.awk:
# - every CONFIG_ macro the driver's own configuration defines for this build:
#   the compiler flags of the Makefile as it stands (chip, bus and feature
#   settings, read with build-config.mk) run through include/drv_conf.h and
#   what it includes, by the C preprocessor;
# - the kernel symbols and the other CONFIG_ names the tree tests without
#   defining them: named twice or more (as a whole word, not inside a longer
#   name), set nowhere in the tree (no #define, no -D; a make variable alone
#   defines nothing for the C code), and not a Makefile switch set to n. The
#   tree does not say whether the kernel's configuration sets them, so each is
#   decided in kernel-assumed.txt, one line a symbol: "CONFIG_X <verdict>
#   <provenance>". The module's own macros that no build defines are unset;
#   a kernel symbol is "set" if every kernel the module ships for (the 6.1
#   Pi build, 6.12) sets it, "set:6.12" (major.minor, comma-separated) if
#   only the kernels named do, "unset" if none does, and the line says where
#   that was read. The "set" ones are in the output as CONFIG_X, a "set:"
#   one as CONFIG_X@6.12 for each kernel named (rules.awk takes it as set
#   for that kernel alone). A symbol the tree starts or stops testing fails
#   here until a person changes the file.
# The tree must be the driver's root (its Makefile and include/drv_conf.h):
# anything else fails, rather than yield a short list.
here=$(cd "$(dirname "$0")" && pwd) || exit 2
cd "${1:-../..}" || exit 2
if [ ! -f Makefile ] || [ ! -f include/drv_conf.h ]; then
	echo "known.sh: $(pwd) is not the driver's tree (no Makefile or include/drv_conf.h)" >&2
	exit 2
fi
flags=$(make -s -f Makefile -f "$here/build-config.mk" secreg-build-config KSRC=/nonexistent KVER=0 2>/dev/null) || {
	echo "known.sh: make cannot read the Makefile's flags" >&2; exit 2; }
defs=
for f in $flags; do
	case $f in -D*) defs="$defs $f" ;; esac
done
# shellcheck disable=SC2086 # one word per flag
printf '#include "drv_conf.h"\n' | ${CC:-cc} -E -dM -Iinclude $defs -x c - 2>/dev/null |
	LC_ALL=C awk '$1 == "#define" && $2 ~ /^CONFIG_/ { s = $2; sub(/\(.*/, "", s); print s }' > /tmp/known.$$ || {
	echo "known.sh: the preprocessor cannot read include/drv_conf.h" >&2; rm -f /tmp/known.$$; exit 2; }
[ -s /tmp/known.$$ ] || { echo "known.sh: no CONFIG_ macro came out of include/drv_conf.h" >&2; rm -f /tmp/known.$$; exit 2; }
cat /tmp/known.$$
# - the defaults a header outside drv_conf.h's chain gives a switch of the
#   module's own (header-defaults.awk says which; include/sta_info.h's
#   CONFIG_RTW_MACADDR_ACL is one): a build that does not define the name
#   itself sets it, and one that does is in the list above already
LC_ALL=C awk -f "$here/header-defaults.awk" include/*.h | LC_ALL=C sort -u |
	LC_ALL=C awk -v have=/tmp/known.$$ 'BEGIN { while ((getline l < have) > 0) seen[l] = 1 }
		!($0 in seen) { print }'
rm -f /tmp/known.$$
# the kernel's: named twice or more as a whole word, set nowhere in the tree,
# and not a Makefile switch set to n (the Makefile decides those)
{ find include core hal os_dep platform -name '*.[ch]' -exec cat {} + 2>/dev/null; cat Makefile ./*.mk platform/*.mk 2>/dev/null; } |
	LC_ALL=C awk '{
		t = $0
		while (match(t, /CONFIG_[A-Za-z0-9_]+/)) {
			s = substr(t, RSTART, RLENGTH)
			whole = RSTART == 1 || substr(t, RSTART - 1, 1) !~ /[A-Za-z0-9_]/
			rest = substr(t, RSTART + RLENGTH)
			if (whole)
				n[s]++
			# "-D" ends in an identifier character, so it is no whole word: tested apart
			if ($0 ~ ("define[ \t]+" s "([^A-Za-z0-9_]|$)") || $0 ~ ("-D" s "([^A-Za-z0-9_]|$)"))
				set[s] = 1
			t = rest
		}
	} END { for (s in n) if (n[s] >= 2 && !(s in set)) print s }' | LC_ALL=C awk -v mk=Makefile '
	BEGIN {
		while ((getline l < mk) > 0)
			if (l ~ /^CONFIG_[A-Za-z0-9_]+[ \t]*[:?]?=[ \t]*n([ \t]|#|$)/) {
				s = l
				sub(/[ \t:?=].*$/, "", s)
				off[s] = 1
			}
	}
	!($0 in off) { print }' | LC_ALL=C sort > /tmp/knownk.$$
# That list is a decision about the kernel and the module's unset macros, so
# it is written down, with where each was read, in kernel-assumed.txt: a
# symbol the tree starts to test, or one it stops testing, fails here until
# the file is changed with it.
ka="$here/kernel-assumed.txt"
[ -f "$ka" ] || { echo "known.sh: $ka is missing" >&2; rm -f /tmp/knownk.$$; exit 2; }
# a line is "CONFIG_X set|set:<major.minor>[,...]|unset <provenance>": the
# provenance is not optional
LC_ALL=C awk '/^[ \t]*(#|$)/ { next }
	$1 !~ /^CONFIG_[A-Za-z0-9_]+$/ || $2 !~ /^(set|unset|set:[0-9]+\.[0-9]+(,[0-9]+\.[0-9]+)*)$/ || NF < 3 {
		print "known.sh: kernel-assumed.txt line " NR ": want \"CONFIG_X set|set:<major.minor>[,...]|unset <provenance>\": " $0 > "/dev/stderr"
		bad = 1
	} END { exit bad }' "$ka" || { rm -f /tmp/knownk.$$; exit 2; }
LC_ALL=C awk '!/^[ \t]*(#|$)/ { print $1 }' "$ka" | LC_ALL=C sort > /tmp/knowna.$$
if ! cmp -s /tmp/knowna.$$ /tmp/knownk.$$; then
	echo "known.sh: the symbols the tree tests without defining differ from kernel-assumed.txt (< file, > tree):" >&2
	diff /tmp/knowna.$$ /tmp/knownk.$$ | grep '^[<>]' >&2
	echo "known.sh: decide each (set: 6.1 and 6.12 both set it; set:<major.minor>: only that kernel does) and change kernel-assumed.txt" >&2
	rm -f /tmp/knownk.$$ /tmp/knowna.$$
	exit 2
fi
LC_ALL=C awk '/^[ \t]*(#|$)/ { next }
	$2 == "set" { print $1 }
	$2 ~ /^set:/ {
		n = split(substr($2, 5), v, ",")
		for (i = 1; i <= n; i++)
			print $1 "@" v[i]
	}' "$ka"
rm -f /tmp/knownk.$$ /tmp/knowna.$$
