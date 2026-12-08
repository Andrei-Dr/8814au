#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# known.sh <tree>: the CONFIG_ symbols set when the module is built, one per
# line, for rules.awk:
# - every CONFIG_ macro the driver's own configuration defines for this build:
#   the compiler flags of the Makefile as it stands (chip, bus and feature
#   settings, read with build-config.mk) run through include/drv_conf.h and
#   what it includes, by the C preprocessor;
# - every CONFIG_ symbol of the kernel's configuration the tree tests: named
#   twice or more, and set nowhere in the tree (no #define, no -D; a make
#   variable alone defines nothing for the C code). A Makefile switch counts
#   as the build sets it: "CONFIG_NET_NS = y" is set (the kernel's symbol of
#   the same name), "CONFIG_SDIO_HCI = n" is not.
# A symbol the tree sets for other builds only (another bus, another chip, a
# feature switched off) is not in the list, and neither is one named once.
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
rm -f /tmp/known.$$
# the kernel's: named twice or more, set nowhere in the tree
{ find include core hal os_dep platform -name '*.[ch]' -exec cat {} + 2>/dev/null; cat Makefile ./*.mk platform/*.mk 2>/dev/null; } |
	LC_ALL=C awk '{
		t = $0
		while (match(t, /CONFIG_[A-Za-z0-9_]+/)) {
			s = substr(t, RSTART, RLENGTH)
			n[s]++
			rest = substr(t, RSTART + RLENGTH)
			if ($0 ~ ("define[ \t]+" s "([^A-Za-z0-9_]|$)") || $0 ~ ("-D" s "([^A-Za-z0-9_]|$)"))
				set[s] = 1
			t = rest
		}
	} END { for (s in n) if (n[s] >= 2 && !(s in set)) print s }' | LC_ALL=C awk -v mk=Makefile '
	BEGIN {
		# the Makefile switches: "= y" stands for the kernel symbol of the same name, "= n" is off
		while ((getline l < mk) > 0)
			if (l ~ /^CONFIG_[A-Za-z0-9_]+[ \t]*[:?]?=[ \t]*[yn]([ \t]|#|$)/) {
				s = l
				sub(/[ \t:?=].*$/, "", s)
				v = l
				sub(/^[^=]*=[ \t]*/, "", v)
				sw[s] = substr(v, 1, 1)
			}
		for (s in sw)
			if (sw[s] == "y")
				print s
	}
	!($0 in sw) { print }'
