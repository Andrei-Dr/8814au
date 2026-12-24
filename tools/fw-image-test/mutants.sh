#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: change one thing at a time in a scratch
# copy of hal/rtl8814a/hal8814a_fw.c (or its header), and require "make
# check" on that copy to fail with a FAIL line. A mutant that survives means
# nothing holds that part; a pattern that no longer matches the source is an
# error too; a run that fails without a FAIL line (a build error, a crash)
# is ABORTED, not killed, and fails this script as well.
#
# Each entry: name | file | perl substitution applied to the whole file. The
# FAIL line of each kill is printed beside its name.
set -u
cd "$(dirname "$0")" || exit 2
drv=$(cd "${DRV:-../..}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c prints
# "FAIL <function>:<line>: <what>"); a compiler or linker error is a build
# that failed
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}
R=hal/rtl8814a

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/$R" || exit 2
	cp Makefile main.c drv_types.h "$tmp/t/" || exit 2
	cp "$drv/$R/hal8814a_fw.c" "$drv/$R/hal8814a_fw.h" "$tmp/src/$R/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC="$drv/include" HAL="../src/hal" check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is changed in it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing changed (see $tmp/run.log)"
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
	# one make builds and runs: a build that fails has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}
# the same, with a second substitution in the header: a declaration and its
# definition change together, or the compiler refuses the pair
mutant_pair() {
	name=$1 subst=$2 hsubst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/src/$R/hal8814a_fw.c"
	perl -0pi -e "$hsubst" "$tmp/src/$R/hal8814a_fw.h"
	if cmp -s "$drv/$R/hal8814a_fw.c" "$tmp/src/$R/hal8814a_fw.c" ||
	   cmp -s "$drv/$R/hal8814a_fw.h" "$tmp/src/$R/hal8814a_fw.h"; then
		mv_abort "$name" "STALE: a pattern does not match hal8814a_fw.c or hal8814a_fw.h"
		return
	fi
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the WoWLAN image, only where CONFIG_WOWLAN reads it
mutant "WoWLAN: the image is in every build again" $R/hal8814a_fw.c \
	's/\n\/\* read only by the firmware download of a CONFIG_WOWLAN build[^\n]*\n#ifdef CONFIG_WOWLAN\n/\n/; s/\n#endif \/\* CONFIG_WOWLAN \*\/\n/\n/'
mutant "WoWLAN: the image is one byte short" $R/hal8814a_fw.c \
	's/array_length_mp_8814a_fw_wowlan = 45944;/array_length_mp_8814a_fw_wowlan = 45943;/'
mutant "WoWLAN: a byte of the image changes" $R/hal8814a_fw.c \
	's/(array_mp_8814a_fw_wowlan\[\] = \{\n[^\n]*\n[^\n]*\n)0x06,/${1}0x07,/'

# the NIC image, in every build
mutant "NIC: the header's version moves" $R/hal8814a_fw.c \
	's/(array_mp_8814a_fw_nic\[\] = \{\n0x14, 0x88, 0x00, 0x00, )0x21,/${1}0x22,/'
mutant "NIC: a byte of the image changes" $R/hal8814a_fw.c \
	's/(array_mp_8814a_fw_nic\[\] = \{\n[^\n]*\n[^\n]*\n)0x06,/${1}0x07,/'
mutant "NIC: the image is one byte short" $R/hal8814a_fw.c \
	's/array_length_mp_8814a_fw_nic = 68320;/array_length_mp_8814a_fw_nic = 68319;/'

# read only
mutant_pair "const: the NIC image is writable" \
	's/\nconst u8 array_mp_8814a_fw_nic\[\] = \{/\nu8 array_mp_8814a_fw_nic[] = {/' \
	's/extern const u8 array_mp_8814a_fw_nic\[/extern u8 array_mp_8814a_fw_nic[/'
mutant_pair "const: the WoWLAN image is writable" \
	's/\nconst u8 array_mp_8814a_fw_wowlan\[\] = \{/\nu8 array_mp_8814a_fw_wowlan[] = {/' \
	's/extern const u8 array_mp_8814a_fw_wowlan\[/extern u8 array_mp_8814a_fw_wowlan[/'

mv_summary
