#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the lifetime of the netdev one way at a
# time in a scratch copy of os_dep/linux/os_intfs.c, rebuild, and require
# the run to fail. A mutant that survives means that property is not
# tested; a pattern that no longer matches the source is an error too, so
# this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
osdep=${OSDEP:-../../os_dep/linux}
file=os_intfs.c
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:55
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the source it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" OSDEP=. ndev_lifetime_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/ndev_lifetime_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" && cp Makefile main.c "$osdep/$file" "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$osdep/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "the netdev published as the compiler likes" \
	's/\tsmp_store_release\(&padapter->pnetdev, pnetdev\);/\tpadapter->pnetdev = pnetdev;/'
mutant "the netdev published before it is whole" \
	's/(\tpadapter = rtw_netdev_priv\(pnetdev\);\n)/$1\tsmp_store_release(\&padapter->pnetdev, pnetdev);\n/'
mutant "a netdev whose cfg80211 resources cannot be had freed alone (the vendor's)" \
	's/(\tif \(ret != _SUCCESS && ndev\)\n)\t\trtw_os_ndev_free\(adapter\);/$1\t\trtw_free_netdev(ndev);/'
mutant "a netdev whose cfg80211 resources cannot be had kept" \
	's/\tif \(ret != _SUCCESS && ndev\)\n\t\trtw_os_ndev_free\(adapter\);\n//'
mutant "the netdev freed with the adapter still pointing at it" \
	's/\t\tWRITE_ONCE\(adapter->pnetdev, NULL\);\n//'
mutant "the netdev freed with no grace period" \
	's/(\t\tWRITE_ONCE\(adapter->pnetdev, NULL\);\n)\t\tsynchronize_net\(\);\n/$1/'
mutant "the grace period before the pointer is cleared" \
	's/(\t\tWRITE_ONCE\(adapter->pnetdev, NULL\);\n)(\t\tsynchronize_net\(\);\n)/$2$1/'
mutant "the netdev never freed" \
	's/(\t\tsynchronize_net\(\);\n)\t\trtw_free_netdev\(ndev\);\n/$1/'
mutant "another adapter's netdev read outside RCU" \
	's/\trcu_read_lock\(\);\n(\tndev = READ_ONCE\(adapter->pnetdev\);\n)/$1/'
mutant "another adapter's netdev read after the read-side section" \
	's/(\tif \(ndev && netif_running\(ndev\)\)\n\t\tup \|= RTW_MON_FCSFAIL_IF;\n)\trcu_read_unlock\(\);\n/\trcu_read_unlock();\n$1/'
mutant "the read-side section left open" \
	's/(\t\tup \|= RTW_MON_FCSFAIL_IF;\n)\trcu_read_unlock\(\);\n/$1/'
mutant "a netdev that is down counts as up" \
	's/\tif \(ndev && netif_running\(ndev\)\)\n(\t\tup \|= RTW_MON_FCSFAIL_IF;)/\tif (ndev)\n$1/'

rm -rf "$tmp"
mv_summary
