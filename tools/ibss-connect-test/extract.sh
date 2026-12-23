#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Cut out of the driver's source, whole and unchanged, what the test runs:
# the state test of include/rtw_mlme.h (check_fwstate() and the two states
# it is asked about) and rtw_cfg80211_ibss_indicate_connect() of
# os_dep/linux/ioctl_cfg80211.c. Each one must be found, or the script
# fails (and make deletes the output).
#
# usage: extract.sh INC OSDEP
set -u
inc=$1 osdep=$2

# one line
line() {
	awk -v re="$1" '!n && $0 ~ re { print; n = 1 } END { exit !n }' "$2" ||
		{ echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}
# a function, from its first line to its first "}"
func() {
	awk -v re="$1" '!n && $0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" }
		END { exit !n }' "$2" || { echo "extract.sh: $1 not found in $2" >&2; exit 1; }
}

echo "/* cut out of the driver's source by extract.sh; do not edit */"
line '^#define WIFI_NULL_STATE[ 	]' "$inc/rtw_mlme.h"
line '^#define WIFI_ADHOC_MASTER_STATE[ 	]' "$inc/rtw_mlme.h"
func '^__inline static sint check_fwstate[(]struct mlme_priv [*]pmlmepriv, sint state[)]' "$inc/rtw_mlme.h"
func '^void rtw_cfg80211_ibss_indicate_connect[(]_adapter [*]padapter[)]' "$osdep/ioctl_cfg80211.c"
