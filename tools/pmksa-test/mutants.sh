#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_pmksa.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
# MUTANT_WHY=1 prints, under each mutant of the driver source, what wiring.sh said of it
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:25,
# ops.c:132, wiring.sh:15 (pass line "pmksa wiring: ok" does not match);
# Makefile:25
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^wiring: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# A rule of the driver source: wiring.sh must fail on a scratch copy of the
# tree with the rule taken out of one file.
smutant() {
	name=$1 src=$2 subst=$3
	rm -rf "$tmp" && mkdir -p "$tmp/root" || exit 2
	(cd ../.. && tar -cf - core os_dep include hal platform) | (cd "$tmp/root" && tar -xf -) || exit 2
	perl -0pi -e "$subst" "$tmp/root/$src"
	if cmp -s "../../$src" "$tmp/root/$src"; then
		mv_abort "$name" "STALE: the pattern does not match $src"
		return
	fi
	sh ./wiring.sh "$tmp/root" >"$tmp/run.log" 2>&1
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
	[ "$rc" = 0 ] || [ -z "${MUTANT_WHY:-}" ] || sed 's/^/           /' "$tmp/run.log"
}

# A rule of the cfg80211 PMKSA operations: ops_test, built from a scratch
# copy of ioctl_cfg80211.c with the rule taken out, must fail.
osdep=${OSDEP:-../../os_dep/linux}
ofile=ioctl_cfg80211.c
omutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir -p "$tmp/osdep" || exit 2
	cp "$osdep/$ofile" "$tmp/osdep"/
	perl -0pi -e "$subst" "$tmp/osdep/$ofile"
	if cmp -s "$osdep/$ofile" "$tmp/osdep/$ofile"; then
		mv_abort "$name" "STALE: the pattern does not match $ofile"
		return
	fi
	if ! make -s OPS="$tmp/o" OSDEP="$tmp/osdep" GEN="$tmp/gen" WARN=-w "$tmp/o" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/o" >"$tmp/run.log" 2>&1
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# The scratch copies must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
rm -rf "$tmp" && mkdir -p "$tmp/osdep" || exit 2
cp "$inc/$file" "$tmp"/
cp "$osdep/$ofile" "$tmp/osdep"/
if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" >"$tmp/run.log" 2>&1 ||
   ! make -s OPS="$tmp/o" OSDEP="$tmp/osdep" GEN="$tmp/gen" WARN=-w "$tmp/o" >>"$tmp/build.log" 2>&1 || ! "$tmp/o" >>"$tmp/run.log" 2>&1; then
	echo "the scratch copy fails with no rule removed (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "an entry not in use is found for its BSSID" \
	's/if \(list\[i\]\.bUsed && !memcmp\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\)\)/if (!memcmp(list[i].Bssid, bssid, sizeof(list[i].Bssid)))/'
mutant "a BSSID the cache has takes a new entry" \
	's/int i = rtw_pmksa_find\(list, bssid\);\n\n\tif \(i < 0\) \{/int i = -1;\n\n\tif (i < 0) {/'
mutant "half of the BSSID names the entry" \
	's/!memcmp\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\)/!memcmp(list[i].Bssid, bssid, 3)/'
mutant "the last entry is not looked at" \
	's/(rtw_pmksa_find\(const[\s\S]*?)for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/$1for (i = 0; i < NUM_PMKID_CACHE - 1; i++)/'
mutant "the search runs past the last entry" \
	's/(rtw_pmksa_find\(const[\s\S]*?)for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/$1for (i = 0; i <= NUM_PMKID_CACHE; i++)/'
mutant "a free entry is not taken before one in use" \
	's/\t\tif \(!list\[i\]\.bUsed\)\n\t\t\treturn i;\n//'
mutant "the last entry is not offered" \
	's/(rtw_pmksa_slot\(const[\s\S]*?)for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/$1for (i = 0; i < NUM_PMKID_CACHE - 1; i++)/'
mutant "the newest entry is given up" \
	's/if \(clock - list\[i\]\.stamp > clock - list\[oldest\]\.stamp\)/if (clock - list[i].stamp < clock - list[oldest].stamp)/'
mutant "the age is the stamp, not its distance from the clock (wrong across a wrap)" \
	's/if \(clock - list\[i\]\.stamp > clock - list\[oldest\]\.stamp\)/if (list[i].stamp < list[oldest].stamp)/'
mutant "the first entry is always given up" \
	's/\t\tif \(clock - list\[i\]\.stamp > clock - list\[oldest\]\.stamp\)\n\t\t\toldest = i;\n//'
mutant "a new entry does not get its BSSID" \
	's/\t\tmemcpy\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\);\n//'
mutant "the PMKID is not written" \
	's/\tmemcpy\(list\[i\]\.PMKID, pmkid, sizeof\(list\[i\]\.PMKID\)\);\n//'
mutant "the entry is not marked in use" \
	's/\tlist\[i\]\.bUsed = 1;\n//'
mutant "the entry is not stamped" \
	's/\tlist\[i\]\.stamp = \+\+\*clock;\n//'
mutant "the clock does not move" \
	's/list\[i\]\.stamp = \+\+\*clock;/list[i].stamp = *clock;/'
mutant "a removal leaves the entry in use" \
	's/\tif \(i >= 0\)\n\t\tmemset\(&list\[i\], 0, sizeof\(list\[i\]\)\);\n//'
mutant "a removal answers no entry" \
	's/(memset\(&list\[i\], 0, sizeof\(list\[i\]\)\);\n)\treturn i;/$1\treturn -1;/'
mutant "a flush leaves the last entry" \
	's/memset\(list, 0, sizeof\(\*list\) \* NUM_PMKID_CACHE\);/memset(list, 0, sizeof(*list) * (NUM_PMKID_CACHE - 1));/'
mutant "a flush leaves the clock" \
	's/\t\*clock = 0;\n//'
mutant "a join's copy says no PMKSA where the cache has one" \
	's/\t\tsnap->found = 1;\n//'
mutant "a join's copy keeps what an earlier one held" \
	's/\tmemset\(snap, 0, sizeof\(\*snap\)\);\n//'
mutant "a join's copy does not name its BSS" \
	's/\tmemcpy\(snap->bssid, bssid, sizeof\(snap->bssid\)\);\n//'
mutant "a join's copy does not hold the PMKID" \
	's/\t\tmemcpy\(snap->pmkid, list\[i\]\.PMKID, sizeof\(snap->pmkid\)\);\n//'
mutant "a join's copy answers for any BSS" \
	's/if \(!snap->found \|\| memcmp\(snap->bssid, bssid, sizeof\(snap->bssid\)\)\)/if (!snap->found)/'
mutant "a join's copy answers with no PMKSA in it" \
	's/if \(!snap->found \|\| memcmp\(snap->bssid, bssid, sizeof\(snap->bssid\)\)\)/if (memcmp(snap->bssid, bssid, sizeof(snap->bssid)))/'
mutant "a join's copy does not hand the PMKID out" \
	's/\tif \(pmkid\)\n\t\tmemcpy\(pmkid, snap->pmkid, sizeof\(snap->pmkid\)\);\n//'

omutant "a set without a BSSID read through NULL" \
	's/(cfg80211_rtw_set_pmksa\([\s\S]*?)\tif \(!pmksa->bssid\)\n\t\treturn -EOPNOTSUPP;\n/$1/'
omutant "a set without a PMKID read through NULL" \
	's/\tif \(!pmksa->pmkid\)\n\t\treturn -EINVAL;\n//'
omutant "a set with the zero BSSID kept" \
	's/(cfg80211_rtw_set_pmksa\([\s\S]*?)if \(_rtw_memcmp\(\(u8 \*\)pmksa->bssid, strZeroMacAddress, ETH_ALEN\) == _TRUE\)\n\t\treturn -EINVAL;\n/$1/'
omutant "a set while not linked kept outside an SAE join" \
	's/if \(check_fwstate\(mlme, _FW_LINKED\) == _FALSE && !sae_auth\) \{/if (0) {/'
omutant "a delete without a BSSID read through NULL" \
	's/(cfg80211_rtw_del_pmksa\([\s\S]*?)\tif \(!pmksa->bssid\)\n\t\treturn -EOPNOTSUPP;\n/$1/'
omutant "a delete logs the PMKID it may not have" \
	's/RTW_INFO\(FUNC_NDEV_FMT" "MAC_FMT"\\n", FUNC_NDEV_ARG\(ndev\), MAC_ARG\(pmksa->bssid\)\);/RTW_INFO(FUNC_NDEV_FMT" "MAC_FMT" "KEY_FMT"\\n", FUNC_NDEV_ARG(ndev), MAC_ARG(pmksa->bssid), KEY_ARG(pmksa->pmkid));/'
omutant "a delete of a BSSID the cache does not have succeeds" \
	's/(do not have matched BSSID\\n"\n\t\t\t, FUNC_NDEV_ARG\(ndev\)\);\n\t\treturn )-EINVAL;/${1}0;/'
omutant "a flush that does not flush" \
	's/\trtw_sec_pmksa_flush\(padapter\);\n//'

# The driver source: each rule taken out of a scratch copy of the tree must
# fail wiring.sh.
smutant "a store into the cache without the lock" core/rtw_mlme.c \
	's/(void rtw_sec_pmksa_set\([\s\S]*?)\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n/$1/'
smutant "the join's copy read without the lock" core/rtw_mlme.c \
	's/(bool rtw_join_pmksa_get\([\s\S]*?)\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n/$1/'
smutant "a join that takes no copy of its own" core/rtw_cmd.c \
	's/\trtw_join_pmksa_take\(padapter, pnetwork->network\.MacAddress\);\n//'
smutant "the authentication decided by the cache, not the join's copy" core/rtw_mlme_ext.c \
	's/(void start_clnt_auth\([\s\S]*?)rtw_join_pmksa_get\(padapter, get_my_bssid\(&pmlmeinfo->network\), NULL\)/$1rtw_sec_pmksa_cached(padapter, get_my_bssid(\&pmlmeinfo->network))/'
smutant "the frames of a join's authentication handed out by another look at the cache" core/rtw_mlme_ext.c \
	's/\t\tif \(padapter->securitypriv\.extauth_asked\) \{\n(\t\t\trtw_cfg80211_rx_mframe)/\t\tif (!rtw_sec_pmksa_cached(padapter, get_my_bssid(\&pmlmeinfo->network))) {\n$1/'
smutant "the association request's PMKID taken from the cache" core/rtw_mlme_ext.c \
	's/bool cached = rtw_join_pmksa_get\(padapter, pmlmepriv->assoc_bssid, pmkid\);/bool cached = rtw_sec_pmksa_cached(padapter, pmlmepriv->assoc_bssid);/'
smutant "a removal straight on the cache" os_dep/linux/ioctl_cfg80211.c \
	's/index = rtw_sec_pmksa_del\(padapter, pmksa->bssid\);/index = rtw_pmksa_remove(padapter->securitypriv.PMKIDList, pmksa->bssid);/'
smutant "stopping an AP zeroes the cache without the lock" core/rtw_ap.c \
	's/\t\t\tRTW_SEC_KEEP\(PMKIDList\),\n//'
smutant "the unlocked lookup back" core/rtw_ap.c \
	's/if \(!rtw_sec_pmksa_cached\(adapter, sta->cmn\.mac_addr\)\)/if (rtw_cached_pmkid(adapter, sta->cmn.mac_addr) == -1)/'
# the lock is a spinlock: what holds it calls nothing that takes it (../lock-reach.awk)
smutant "stopping an AP empties the cache inside the section of the lock it holds" core/rtw_ap.c \
	's/(void stop_ap_mode\([\s\S]*?)\trtw_sec_pmksa_flush\(padapter\);\n([\s\S]*?\tsmp_wmb\(\);\n)/$1$2\trtw_sec_pmksa_flush(padapter);\n/'
smutant "stopping an AP empties the cache once more inside the section, through a function of its own" core/rtw_ap.c \
	's/(void stop_ap_mode\([\s\S]*?\tsmp_wmb\(\);\n)/static void stop_ap_flush(_adapter *padapter)\n{\n\trtw_sec_pmksa_flush(padapter);\n}\n\n$1\tstop_ap_flush(padapter);\n/'
smutant "the lock taken a second time inside its section" core/rtw_ap.c \
	's/(void stop_ap_mode\([\s\S]*?\tsmp_wmb\(\);\n)/$1\t_enter_critical_bh(&padapter->security_key_mutex, &irqL);\n/'
smutant "a call through a pointer inside a section of the lock" core/rtw_ap.c \
	's/(void stop_ap_mode\([\s\S]*?\tsmp_wmb\(\);\n)/$1\tpadapter->hal_func.set_hw_reg_handler(padapter, 0, NULL);\n/'
smutant "a section of the lock left open where its function ends" os_dep/linux/mlme_linux.c \
	's/(void rtw_sec_leave_link\(_adapter \*adapter\)\n\{[\s\S]*?)\t_exit_critical_bh\(&adapter->security_key_mutex, &irqL\);\n/$1/'
smutant "the lock taken in a way the rule does not read" os_dep/linux/mlme_linux.c \
	's/(void rtw_sec_leave_link\(_adapter \*adapter\)\n\{[\s\S]*?)\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n/$1\tspin_lock_bh(&adapter->security_key_mutex);\n/'
smutant "the lock under a name the rule does not read" os_dep/linux/mlme_linux.c \
	's/security_key_mutex/security_key_lock/g'

rm -rf "$tmp"
mv_summary
