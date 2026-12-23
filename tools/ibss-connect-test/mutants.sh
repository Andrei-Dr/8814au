#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of os_dep/linux/ioctl_cfg80211.c, and require "make check" on that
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
# a kill counts only with the test's failure line (main.c:26 prints
# "FAIL <function>:<line>: <what>"); extract.sh's "<anchor> not found in
# <file>" (extract.sh:17 and :22) and a compiler error are a build that
# failed. The test is built with -fsanitize (Makefile:26), but no mutant here
# takes out a bound or a free, so the check rule's "FAIL undefined behavior:"
# (Makefile:36) alone is no kill
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}
P=os_dep/linux
F=$P/ioctl_cfg80211.c

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/$P" || exit 2
	cp Makefile main.c ibss_shim.h extract.sh "$tmp/t/" || exit 2
	cp "$drv/$F" "$tmp/src/$P/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC="$drv/include" OSDEP="../src/$P" check >"$tmp/run.log" 2>&1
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

# rtw_cfg80211_ibss_indicate_connect()
mutant "ibss: a rewritten entry gives a kernel warning" \
	's/(\t\t\t\tRTW_INFO\("scanned & pnetwork compare fail\\n"\);\n)/$1\t\t\t\trtw_warn_on(1);\n/'
mutant "ibss: the name of the entry is not compared" \
	's/(\t\t\t\tscanned = cur_network;\n\n\t\t\tif \()_rtw_memcmp\(&\(scanned->network\.Ssid\), &\(pnetwork->Ssid\), sizeof\(NDIS_802_11_SSID\)\) == _TRUE\n/$1_TRUE\n/'
mutant "ibss: the address of the entry is not compared" \
	's/(\t\t\t\tscanned = cur_network;\n\n\t\t\tif \(.*\n\t\t\t\t)&& _rtw_memcmp\(scanned->network\.MacAddress, pnetwork->MacAddress, sizeof\(NDIS_802_11_MAC_ADDRESS\)\) == _TRUE\n/$1\n/'
mutant "ibss: the creator does not copy the BSS it made" \
	's/(WIFI_ADHOC_MASTER_STATE\) == _TRUE\) \{\n\n)\t\t\t_rtw_memcpy\(&cur_network->network, pnetwork, sizeof\(WLAN_BSSID_EX\)\);\n/$1/'
mutant "ibss: a BSS cfg80211 knows is reported again" \
	's/(\tif \(pwdev->iftype != NL80211_IFTYPE_ADHOC\)\n\t\treturn;\n\n\tif \()!rtw_cfg80211_check_bss\(padapter\)\) \{/$1!rtw_cfg80211_check_bss(padapter) || 1) {/'
mutant "ibss: a station interface tells cfg80211" \
	's/\tif \(pwdev->iftype != NL80211_IFTYPE_ADHOC\)\n\t\treturn;\n/\tif (pwdev->iftype != NL80211_IFTYPE_ADHOC \&\& 0)\n\t\treturn;\n/'
mutant "ibss: the join is not told" \
	's/\tcfg80211_ibss_joined\(padapter->pnetdev, cur_network->network\.MacAddress, notify_channel, GFP_ATOMIC\);\n/\t(void)notify_channel;\n/'
mutant "ibss: the join is told with the entry's address" \
	's/cfg80211_ibss_joined\(padapter->pnetdev, cur_network->network\.MacAddress, notify_channel/cfg80211_ibss_joined(padapter->pnetdev, pmlmepriv->cur_network_scanned ? pmlmepriv->cur_network_scanned->network.MacAddress : cur_network->network.MacAddress, notify_channel/'

mv_summary
