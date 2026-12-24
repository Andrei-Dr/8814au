#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Cut out of the driver's source, whole and unchanged, what the test runs:
# the station test of hal/phydm/phydm.h and the functions that read a peer's
# RSSI for the rate adaptation: rtw_phydm_ra_registed() (hal/hal_dm.c),
# phydm_ra_registed() (hal/phydm/phydm_rainfo.c), phydm_rssi_monitor_h2c()
# and phydm_calculate_rssi_min_max() (hal/phydm/phydm_rssi_monitor.c).
# Each one must be found, or the script fails (and make deletes the output).
#
# usage: extract.sh HAL
set -u
hal=$1

# one line
line() {
	awk -v re="$1" '!n && $0 ~ re { print; n = 1 } END { exit !n }' "$2" ||
		{ echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}
# a function whose return type is on the line of its name, to its first "}"
fn() {
	awk -v re="$1" '!n && $0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" }
		END { exit !n }' "$2" || { echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}

echo "/* cut out of the driver's source by extract.sh; do not edit */"
line '^#define is_sta_active[(]sta[)]	[(]' "$hal/phydm/phydm.h"
fn '^void phydm_ra_registed[(]' "$hal/phydm/phydm_rainfo.c"
fn '^void phydm_rssi_monitor_h2c[(]' "$hal/phydm/phydm_rssi_monitor.c"
fn '^void phydm_calculate_rssi_min_max[(]' "$hal/phydm/phydm_rssi_monitor.c"
fn '^void rtw_phydm_ra_registed[(]' "$hal/hal_dm.c"
