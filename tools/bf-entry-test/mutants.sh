#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of hal/phydm/phydm_beamforming.c, and require "make check" on that
# copy to fail with a FAIL line. A mutant that survives means the rule is not
# held by anything; a pattern that no longer matches the source is an error
# too; a run that fails without a FAIL line (a build error, a crash) is
# ABORTED, not killed, and fails this script as well.
#
# Each entry: name | perl substitution applied to the whole file. The FAIL
# line of each kill is printed beside its name.
set -u
cd "$(dirname "$0")" || exit 2
drv=$(cd "${DRV:-../..}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
bad=0 total=0 killed=0 aborted=0
only=${MUTANT_ONLY:-}
P=hal/phydm
F=$P/phydm_beamforming.c

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/$P" || exit 2
	cp Makefile main.c bf_shim.h extract.sh "$tmp/t/" || exit 2
	cp "$drv/$F" "$drv/$P/phydm_beamforming.h" "$drv/$P/phydm.h" "$tmp/src/$P/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC="$drv/include" PHYDM="../src/$P" check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 subst=$2
	case $name in *"$only"*) ;; *) return ;; esac
	total=$((total + 1))
	scratch
	perl -0pi -e "$subst" "$tmp/src/$F"
	if cmp -s "$drv/$F" "$tmp/src/$F"; then
		echo "STALE    $name: the pattern does not match $F"
		bad=$((bad + 1))
		return
	fi
	if passes; then
		echo "SURVIVED $name"
		bad=$((bad + 1))
		return
	fi
	line=$(grep -m1 '^FAIL' "$tmp/run.log")
	if [ -n "$line" ]; then
		echo "killed   $name: $line"
		killed=$((killed + 1))
	else
		echo "ABORTED  $name: no FAIL line; $(tail -n 1 "$tmp/run.log")"
		aborted=$((aborted + 1))
		bad=$((bad + 1))
	fi
}

# a station with no active phydm row
mutant "init entry: a refusal gives a kernel warning" \
	's/(\t\t\t  __func__, sta_idx\);\n)(\t\treturn false;\n\t\}\n\n\tsta = phydm_sta_info_init)/$1\t\trtw_warn_on(1);\n$2/'
mutant "station info: a refusal gives a kernel warning" \
	's/(\t\t\t  __func__, sta_idx\);\n)(\n\t\treturn entry;\n)/$1\t\trtw_warn_on(1);\n$2/'
mutant "init entry: a row that is not active is taken" \
	's/(comp_steering_num_of_bfer = 0;\n\n\tif \()!is_sta_active\(cmn_sta\)\)/$1!cmn_sta)/'
mutant "station info: a row that is not active is copied" \
	's/(#endif\n\n\tif \()!is_sta_active\(cmn_sta\)\)( \{\n\t\tPHYDM_DBG\(dm, DBG_TXBF, "%s => sta_info\(mac_id:%d\) failed\\n",\n\t\t\t  __func__, sta_idx\);\n\n\t\treturn entry;)/$1!cmn_sta)$2/'
mutant "init entry: a refusal takes the station" \
	's/\t\treturn false;\n(\t\}\n\n\tsta = phydm_sta_info_init)/\t\treturn true;\n$1/'

# an active station
mutant "init entry: the beamformee entry is not updated" \
	's/(= BEAMFORMING_ENTRY_STATE_INITIALIZED;\n)\t\tphydm_sta_info_update\(dm, sta_idx, beamform_entry\);\n(\t\}\n\n\t\*bfer_bfee_idx)/$1$2/'
mutant "init entry: the two indexes swapped" \
	's/\*bfer_bfee_idx = \(bfer_idx << 4\) \| bfee_idx;/*bfer_bfee_idx = (bfee_idx << 4) | bfer_idx;/'
mutant "init entry: an entry being set up is taken again" \
	's/(BEAMFORMING_ENTRY_STATE_PROGRESSED\)\n\t\t\t\t)return false;/$1(void)0;/'

echo "$total mutants: killed $killed, with a FAIL line $killed, ABORTED $aborted, other failures $((bad - aborted))"
[ "$bad" -eq 0 ]
