#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Cut out of the driver's source, whole and unchanged, what the test runs.
#   types: the beamforming types of hal/phydm/phydm_beamforming.h, the
#          station test of hal/phydm/phydm.h, TEST_FLAG of include/basic_types.h
#   funcs: the two functions of hal/phydm/phydm_beamforming.c that take a
#          station into beamforming
# Each one must be found, or the script fails (and make deletes the output).
#
# usage: extract.sh types|funcs INC PHYDM
set -u
what=$1 inc=$2 phydm=$3

# a block from the line that matches to the first line "};" (a type)
block() {
	awk -v re="$1" '!n && $0 ~ re { p = 1; n = 1 } p { print } p && /^};/ { p = 0; print "" }
		END { exit !n }' "$2" || { echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}
# one line
line() {
	awk -v re="$1" '!n && $0 ~ re { print; n = 1 } END { exit !n }' "$2" ||
		{ echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}
# a function whose return type is on the line above its name, to its first "}"
func() {
	awk -v re="$1" '!n && $0 ~ re { print prev; p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" }
		{ prev = $0 } END { exit !n }' "$2" || { echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}

H=$phydm/phydm_beamforming.h
C=$phydm/phydm_beamforming.c
echo "/* cut out of the driver's source by extract.sh; do not edit */"
case $what in
types)
	line '^#define TEST_FLAG[(]' "$inc/basic_types.h"
	line '^#define is_sta_active[(]sta[)]	[(]' "$phydm/phydm.h"
	block '^enum beamforming_entry_state [{]' "$H"
	block '^enum beamforming_cap [{]' "$H"
	block '^struct _RT_BEAMFORM_STAINFO [{]' "$H"
	block '^struct _RT_BEAMFORMEE_ENTRY [{]' "$H"
	block '^struct _RT_BEAMFORMER_ENTRY [{]' "$H"
	block '^enum phydm_acting_type [{]' "$H"
	;;
funcs)
	func '^phydm_sta_info_init[(]' "$C"
	func '^beamforming_init_entry[(]' "$C"
	;;
*)
	echo "usage: extract.sh types|funcs INC PHYDM" >&2
	exit 2
	;;
esac
