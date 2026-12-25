#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of hal/hal_dm.c, hal/phydm/phydm_rainfo.c or
# hal/phydm/phydm_rssi_monitor.c, and require "make check" on that copy to
# fail with a FAIL line. A mutant that survives means the rule is not held by
# anything; a pattern that no longer matches the source is an error too; a
# run that fails without a FAIL line (a build error, a crash) is ABORTED, not
# killed, and fails this script as well.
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
# a kill counts only with the test's failure line (main.c:30 prints
# "FAIL <function>:<line>: <what>"); extract.sh's "<anchor> not found in
# <file>" and a compiler error are a build that failed. The test is built
# with -fsanitize, but no mutant here takes out a bound or a free, so the
# check rule's "FAIL undefined behavior:" (Makefile) alone is no kill
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}
H=hal
P=hal/phydm

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/$P" || exit 2
	cp Makefile main.c ru_shim.h extract.sh "$tmp/t/" || exit 2
	cp "$drv/$H/hal_dm.c" "$tmp/src/$H/" || exit 2
	cp "$drv/$P/phydm.h" "$drv/$P/phydm_rainfo.c" "$drv/$P/phydm_rssi_monitor.c" "$tmp/src/$P/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC="$drv/include" HAL="../src/$H" check >"$tmp/run.log" 2>&1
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
	# one make builds and runs: a build that fails has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the registration's start level
# (the vendor's code: its test of a known RSSI goes too, as an unsigned
# value is always known and gcc's -Wtype-limits refuses the test. No RSSI
# tells this one from the source: the -1 reads as 255, above 40, and gets
# level 1 as it does there, and 0 to 100 read the same. It is killed by the
# type the function takes the RSSI in, which the test names.)
mutant "registration: the RSSI is taken unsigned" $P/phydm_rainfo.c \
	's/(\t\t       \/\*\@index of sta_info array, not MACID\*\/\n\t\t       )s8 rssi_from_assoc\)/$1u8 rssi_from_assoc)/; s/\n\t\/\*\n\t \* Not measured yet:.*?\*\/\n\tif \(!rtw_rssi_known\(rssi_from_assoc\)\)\n\t\tinit_ra_lv = 1;\n\telse if \(rssi_from_assoc > 40\)/\n\tif (rssi_from_assoc > 40)/s'
mutant "registration: a peer not measured yet is not counted" $H/hal_dm.c \
	's/\n\t\/\* none of the peer.s frames measured yet: phydm starts it[^\n]*\n\tif \(!rtw_rssi_known\(psta->cmn\.rssi_stat\.rssi\)\)\n\t\tATOMIC_INC\(&hal_data->ra_reg_rssi_unknown\);\n/\n/'
mutant "registration: every peer is counted" $H/hal_dm.c \
	's/\tif \(!rtw_rssi_known\(psta->cmn\.rssi_stat\.rssi\)\)\n(\t\tATOMIC_INC\(&hal_data->ra_reg_rssi_unknown\);)/$1/'
mutant "registration: an entry with no row is counted" $H/hal_dm.c \
	's/(\tif \(psta->cmn\.mac_id >= ODM_ASSOCIATE_ENTRY_NUM\)\n\t\treturn;\n)(\n\t\/\*[^\n]*\n\tif \(!rtw_rssi_known\(psta->cmn\.rssi_stat\.rssi\)\)\n\t\tATOMIC_INC\(&hal_data->ra_reg_rssi_unknown\);\n)/$2$1/'
mutant "registration: a peer not measured yet starts at level 0" $P/phydm_rainfo.c \
	's/(if \(!rtw_rssi_known\(rssi_from_assoc\)\)\n\t\tinit_ra_lv = )1;/${1}0;/'
# (the signed type kept: the -1 falls through the table to its last arm, level 0)
mutant "registration: a peer not measured yet is read off the table" $P/phydm_rainfo.c \
	's/\tif \(!rtw_rssi_known\(rssi_from_assoc\)\)\n\t\tinit_ra_lv = 1;\n\telse if \(rssi_from_assoc > 40\)/\tif (rssi_from_assoc > 40)/'
mutant "registration: a signal above 40 starts at level 2" $P/phydm_rainfo.c \
	's/(else if \(rssi_from_assoc > 40\)\n\t\tinit_ra_lv = )1;/${1}2;/'

# the RSSI command
mutant "RSSI command: sent for a peer not measured yet" $P/phydm_rssi_monitor.c \
	's/\n\t\/\* none of the peer.s frames measured yet[^\n]*\n\tif \(!rtw_rssi_known\(sta->rssi_stat\.rssi\)\)\n\t\treturn;\n//'

# the smallest and largest RSSI
mutant "min/max: a peer not measured yet is compared" $P/phydm_rssi_monitor.c \
	's/\tif \(rtw_rssi_known\(sta->rssi_stat\.rssi\)\) \{/\tif (1) {/'
mutant "min/max: a peer not measured yet no longer counts toward the linked clients" $P/phydm_rssi_monitor.c \
	's/\t\t\tsta_cnt\+\+;\n(\n\t\t\t\/\*[^\n]*\n\t\t\tif \(rtw_rssi_known[^\n]*\n)(\t\t\t\trssi_cnt\+\+;)/$1\t\t\t\tsta_cnt++;\n$2/'
mutant "min/max: no peer measured yet gives the start values" $P/phydm_rssi_monitor.c \
	's/\n\t\/\* peers, none of them measured yet[^\n]*\n\tif \(sta_cnt && !rssi_cnt\)\n\t\treturn;\n//'
mutant "min/max: no active row keeps the last values too" $P/phydm_rssi_monitor.c \
	's/if \(sta_cnt && !rssi_cnt\)/if (!rssi_cnt)/'

mv_summary
