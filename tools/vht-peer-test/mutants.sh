#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of core/rtw_vht.c, and require "make check" on that copy to fail with
# a FAIL line. A mutant that survives means the rule is not held by anything;
# a pattern that no longer matches the source is an error too; a run that
# fails without a FAIL line (a build error, a crash) is ABORTED, not killed,
# and fails this script as well.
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
only=${MUTANT_ONLY:-}
# a kill counts only with the test's failure line (main.c:108 prints
# "FAIL <function>:<line>: "); the check rule's "FAIL undefined behavior:"
# line (Makefile:33) is not taken: no mutant removes a bound or a free
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init
F=core/rtw_vht.c

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" || exit 2
	cp Makefile main.c extract.sh "$tmp/t/" || exit 2
	cp "$drv/$F" "$tmp/src/core/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC="$drv/include" CORE=../src/core check >"$tmp/run.log" 2>&1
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
	scratch
	perl -0pi -e "$subst" "$tmp/src/$F"
	if cmp -s "$drv/$F" "$tmp/src/$F"; then
		mv_abort "$name" "STALE: the pattern does not match $F"
		return
	fi
	# one make builds and runs: a build that fails has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

# rtw_vht_nss_to_mcsmap(): the cap at a stream count
mutant "cap: one stream more than the count is kept" \
	's/else if \(nss <= \(\(j \/ 2\) \+ i \* 4\)\)/else if (nss < ((j \/ 2) + i * 4))/'
mutant "cap: a stream under the count is marked not supported" \
	's/(else if \(nss <= \(\(j \/ 2\) \+ i \* 4\)\)\n\t\t\t\ttarget_rate = 3;\n\t\t\telse\n\t\t\t\ttarget_rate = )cur_rate;/${1}3;/'

# rtw_vht_cap_highest_rate(): the highest-rate field
mutant "highest: the rate is rounded down" \
	's/\treturn \(rtw_vht_mcs_to_data_rate\(bw, short_GI, rtw_get_vht_highest_rate\(mcs_map\)\) \+ 1\) >> 1;/\treturn rtw_vht_mcs_to_data_rate(bw, short_GI, rtw_get_vht_highest_rate(mcs_map)) >> 1;/'
mutant "highest: the guard interval the other way" \
	's/\treturn \(rtw_vht_mcs_to_data_rate\(bw, short_GI, /\treturn (rtw_vht_mcs_to_data_rate(bw, !short_GI, /'

# rtw_vht_mcs_map_to_bitmap()
mutant "bitmap: MCS 0-9 shifted as an int" \
	's/\(\(u64\)0x03ff << j\)/(0x03ff << j)/'
mutant "bitmap: MCS 0-8 shifted as an int" \
	's/\(\(u64\)0x01ff << j\)/(0x01ff << j)/'
mutant "bitmap: MCS 0-7 shifted as an int" \
	's/\(\(u64\)0x00ff << j\)/(0x00ff << j)/'
mutant "bitmap: streams eight bits apart" \
	's/i \+= 2, j \+= 10\)/i += 2, j += 8)/'
mutant "bitmap: every field read from the second byte" \
	's/tmp = \(mcs_map\[i \/ 8\] >> i\) & 3;/tmp = (mcs_map[1] >> i) & 3;/'

# rtw_process_vht_op_mode_notify()
mutant "notification: an entry that is not VHT is changed" \
	's/if \(pvhtpriv->vht_option == _FALSE \|\| psta->vhtpriv.vht_option == _FALSE\)/if (pvhtpriv->vht_option == _FALSE)/'
mutant "notification: a link that is not VHT is changed" \
	's/if \(pvhtpriv->vht_option == _FALSE \|\| psta->vhtpriv.vht_option == _FALSE\)/if ((pvhtpriv->vht_option == _FALSE \&\& 0) || psta->vhtpriv.vht_option == _FALSE)/'
mutant "notification: wider than the link" \
	's/\tif \(target_bw > padapter->mlmeextpriv.cur_bwmode\)\n\t\ttarget_bw = padapter->mlmeextpriv.cur_bwmode;\n//'
mutant "notification: a width the chip does not have" \
	's/if \(hal_is_bw_support\(padapter, target_bw\)\n/if ((hal_is_bw_support(padapter, target_bw) || 1)\n/'
mutant "notification: a width the registry does not allow" \
	's/\n\t\t    && REGSTY_IS_BW_5G_SUPPORT\(regsty, target_bw\)\n/\n\t\t    \&\& regsty\n/'
mutant "notification: the width is not stored" \
	's/\t\t\tpsta->cmn.bw_mode = target_bw;\n//'
mutant "notification: more streams than we send" \
	's/\ttx_nss = GET_HAL_TX_NSS\(padapter\);\n(\ttarget_rxss = rtw_min\(tx_nss, )/\ttx_nss = 8;\n$1/'
mutant "notification: the map rebuilt from the stored one" \
	's/rtw_vht_nss_to_mcsmap\(target_rxss, new_map, psta->vhtpriv.vht_mcs_map_cap\);/rtw_vht_nss_to_mcsmap(target_rxss, new_map, psta->vhtpriv.vht_mcs_map);/'
mutant "notification: the rate table is not updated" \
	's/\t\trtw_hal_update_sta_ra_info\(padapter, psta\);\n/\t\t(void)rtw_hal_update_sta_ra_info;\n/'
mutant "notification: the rate mask is not updated" \
	's/\tif \(update_ra\)\n\t\trtw_dm_ra_mask_wk_cmd\(padapter, \(u8 \*\)psta\);/\tif (update_ra)\n\t\t(void)rtw_dm_ra_mask_wk_cmd;/'
# the hold of bw_follow_lock
mutant "notification: no hold of the lock of the link's width" \
	's/\t_irqL irqL;\n//; s/\t_enter_critical_bh\(&padapter->mlmeextpriv.bw_follow_lock, &irqL\);\n(.*?)\t_exit_critical_bh\(&padapter->mlmeextpriv.bw_follow_lock, &irqL\);\n/$1/s'
mutant "notification: the link's width read ahead of the hold" \
	's/(\t_enter_critical_bh\(&padapter->mlmeextpriv.bw_follow_lock, &irqL\);\n)(\tif \(target_bw > padapter->mlmeextpriv.cur_bwmode\)\n\t\ttarget_bw = padapter->mlmeextpriv.cur_bwmode;\n)/$2$1/'
mutant "notification: the entry's width written behind the hold" \
	's/(\tif \(target_bw != psta->cmn.bw_mode\) \{\n.*?\n\t\}\n)(\t_exit_critical_bh\(&padapter->mlmeextpriv.bw_follow_lock, &irqL\);\n)/$2$1/s'
mutant "notification: the rate updates asked inside the hold" \
	's/(\t_exit_critical_bh\(&padapter->mlmeextpriv.bw_follow_lock, &irqL\);\n)(.*?)(\tif \(update_ra\)\n\t\trtw_dm_ra_mask_wk_cmd\(padapter, \(u8 \*\)psta\);\n)/$2$3$1/s'

# rtw_vht_nss_to_mcsmap(), as the notification uses it
mutant "stream map: one stream more than named" \
	's/else if \(nss <= \(\(j \/ 2\) \+ i \* 4\)\)/else if (nss < ((j \/ 2) + i * 4))/'

mv_summary
