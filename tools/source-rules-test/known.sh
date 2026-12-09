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
# The second list is a guess, and it is written down (kernel-assumed.txt): the
# tree does not say what the kernel's configuration sets, so a symbol it
# starts or stops testing fails here until a person decides it.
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
	!($0 in sw) { print }' | LC_ALL=C sort > /tmp/knownk.$$
# That list is an assumption about the kernel the module is built for (the
# tree does not say what the kernel's configuration sets), so it is written
# down, in kernel-assumed.txt: a kernel symbol the tree starts to test, or one
# it stops testing, fails here until the file is changed with it. KERNEL_ASSUMED_WRITE=1
# rewrites the file from the tree (and the new list is then reviewed).
if [ -n "${KERNEL_ASSUMED_WRITE:-}" ]; then
	cp /tmp/knownk.$$ "$here/kernel-assumed.txt"
elif ! LC_ALL=C sort "$here/kernel-assumed.txt" 2>/dev/null | cmp -s - /tmp/knownk.$$; then
	echo "known.sh: the kernel symbols the tree tests, taken as set, differ from kernel-assumed.txt (< file, > tree):" >&2
	LC_ALL=C sort "$here/kernel-assumed.txt" 2>/dev/null | diff - /tmp/knownk.$$ | grep '^[<>]' >&2
	echo "known.sh: decide for each whether the target kernels (6.1, 6.12) set it, and change kernel-assumed.txt (KERNEL_ASSUMED_WRITE=1 rewrites it)" >&2
	rm -f /tmp/knownk.$$
	exit 2
fi
cat /tmp/knownk.$$
rm -f /tmp/knownk.$$
