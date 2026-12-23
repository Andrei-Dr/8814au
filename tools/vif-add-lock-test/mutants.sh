#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the lock model can fail: break the op, the monitor interface,
# the RTNL holder and netdev registration it relies on, or the teardown's
# closing of the interfaces against the add and delete ops, one way at a time in
# a scratch copy of the source files, cut the functions out of that copy,
# rebuild every variant, and require the run to fail. A mutant that survives means that
# line is not tested; a pattern that no longer matches the source is an
# error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
osdep=${OSDEP:-../../os_dep/linux}
only=${MUTANT_ONLY:-}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
# the cut-out header and the binaries are made in this directory: the real ones are made again by the next "make check"
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"; make -s clean >/dev/null 2>&1' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the lock model's failure line (main.c:514 prints
# "FAIL <variant>: <what>"); no mutant here takes out a bound or a free, so
# a sanitizer stop without that line is not one
MV_FAIL='^FAIL [^ :]+: '
# or a sanitizer report, which names the fault (the tests are built with
# -fsanitize, Makefile:47)
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
	cp "$osdep"/ioctl_cfg80211.c "$osdep"/os_intfs.c "$tmp"/
}
passes() {
	rm -rf vif_extract.h vif_add_lock_test-*
	make -s OSDEP="$tmp" vif_extract.h >"$tmp/build.log" 2>&1 || return 2
	# a broken rule may leave a case falling into the next one or a variable
	# unused, which gcc's -Werror refuses to build: warnings are not the point here
	make -s OSDEP="$tmp" WARN=-w check >"$tmp/run.log" 2>&1
	case $? in
	0) return 0 ;;
	esac
	# a variant that does not compile is not a kill (a sanitizer's "runtime
	# error:" is not a compile error: that run goes to the judge)
	grep -v 'runtime error:' "$tmp/run.log" | grep -q 'error:' && return 2
	return 1
}

# The scratch copy must pass before anything is broken: a harness that fails
# by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing broken (see $tmp/build.log, $tmp/run.log)"
	trap - EXIT
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	t=$tmp/$file
	perl -0pi -e "$subst" "$t"
	if cmp -s "$osdep/$file" "$t"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	if [ "$rc" = 2 ]; then
		mv_abort "$name" "the build failed" "$tmp/build.log" "$tmp/run.log"
		return
	fi
	mv_judge "$name" "$rc" "$tmp/run.log"
}

mutant "op: no refusal, an unregistered adapter is taken from the pool" ioctl_cfg80211.c \
	's/#if !defined\(RTW_SINGLE_WIPHY\)\n\t\t\/\*\n\t\t \* Each adapter owns its wiphy here.*?\t\tret = -EOPNOTSUPP;\n\t\tbreak;\n#else\n//s; s/(\t\twdev = ndev->ieee80211_ptr;\n\t\tbreak;\n)#endif\n/$1/'
mutant "op: the refusal in the single-wiphy build instead" ioctl_cfg80211.c \
	's/#if !defined\(RTW_SINGLE_WIPHY\)(\n\t\t\/\*\n\t\t \* Each adapter owns its wiphy here)/#if defined(RTW_SINGLE_WIPHY)$1/'
mutant "op: refused with -ENODEV" ioctl_cfg80211.c \
	's/(wiphy of its own\\n", FUNC_WIPHY_ARG\(wiphy\)\);\n\t\tret = )-EOPNOTSUPP;/$1-ENODEV;/'
mutant "op: the refusal does not stop the case" ioctl_cfg80211.c \
	's/(wiphy of its own\\n", FUNC_WIPHY_ARG\(wiphy\)\);\n)\t\tret = -EOPNOTSUPP;\n\t\tbreak;\n/$1/'
mutant "op: the monitor interface refused too" ioctl_cfg80211.c \
	's/(\tcase NL80211_IFTYPE_MONITOR:\n)(\t\tpadapter = wiphy_to_adapter\(wiphy\); \/\* TODO: get ap iface \? \*\/\n\t\tret = rtw_cfg80211_add_monitor_if\()/$1\t\tret = -EOPNOTSUPP;\n\t\tbreak;\n$2/'
mutant "single wiphy: no gate on the primary adapter's registration" ioctl_cfg80211.c \
	's/\t\tif \(!dvobj_get_primary_adapter\(dvobj\)->registered\) \{\n\t\t\tRTW_INFO\([^\n]*\n[^\n]*\n\t\t\tret = -ENODEV;\n\t\t\tbreak;\n\t\t\}\n//'
mutant "single wiphy: the gate reads the last adapter, not the primary" ioctl_cfg80211.c \
	's/\t\tif \(!dvobj_get_primary_adapter\(dvobj\)->registered\) \{/\t\tif (!dvobj->padapters[dvobj->iface_nums - 1]->registered) {/'
mutant "single wiphy: the gate refuses with -EOPNOTSUPP" ioctl_cfg80211.c \
	's/(primary adapter not registered: no interface added\\n",\n\t\t\t\tFUNC_WIPHY_ARG\(wiphy\)\);\n\t\t\tret = )-ENODEV;/$1-EOPNOTSUPP;/'
mutant "single wiphy: the gate does not stop the case" ioctl_cfg80211.c \
	's/(primary adapter not registered: no interface added\\n",\n\t\t\t\tFUNC_WIPHY_ARG\(wiphy\)\);\n\t\t\tret = -ENODEV;\n)\t\t\tbreak;\n/$1/'
mutant "monitor: a second monitor interface refused with -EOPNOTSUPP" ioctl_cfg80211.c \
	's/(\t\t\tFUNC_ADPT_ARG\(padapter\), pwdev_priv->ifname_mon\);\n\t\tret = )-EBUSY;/$1-EOPNOTSUPP;/'
mutant "monitor: a second monitor interface added over the first" ioctl_cfg80211.c \
	's/\tif \(rcu_access_pointer\(pwdev_priv->pmon_ndev\)\) \{\n\t\tRTW_INFO\(FUNC_ADPT_FMT" monitor interface exist: %s\\n",\n\t\t\tFUNC_ADPT_ARG\(padapter\), pwdev_priv->ifname_mon\);\n\t\tret = -EBUSY;\n\t\tgoto out;\n\t\}\n//'
mutant "monitor: registered with plain register_netdevice() under the wiphy mutex" ioctl_cfg80211.c \
	's/(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\/\*\n\t \* nl80211 calls add_virtual_intf with the wiphy mutex held; plain\n(?:\t \*[^\n]*\n)*\t \*\/\n\t)ret = cfg80211_register_netdevice\(mon_ndev\);/${1}ret = register_netdevice(mon_ndev);/'
mutant "monitor: added with no address" ioctl_cfg80211.c \
	's/\teth_hw_addr_set\(mon_ndev, adapter_mac_addr\(padapter\)\);\n//'
mutant "monitor: the interface name taken as the address" ioctl_cfg80211.c \
	's/eth_hw_addr_set\(mon_ndev, adapter_mac_addr\(padapter\)\)/eth_hw_addr_set(mon_ndev, (const u8 *)pwdev_priv->ifname_mon)/'
mutant "holder: the thread inside the op not seen as the RTNL holder" os_intfs.c \
	's/(inline u8 rtw_rtnl_lock_needed\(struct dvobj_priv \*dvobj\)\n\{\n\tif \()dvobj->rtnl_lock_holder && dvobj->rtnl_lock_holder == current\)/${1}0)/'
mutant "register: the netdev registered with plain register_netdevice() under the wiphy mutex" os_intfs.c \
	's/\telse if \(dvobj->rtnl_holder_has_wiphy\)\n\t\t\/\* the cfg80211 netdev notifier would take the held wiphy mutex \*\/\n\t\tret = \(cfg80211_register_netdevice\(ndev\) == 0\) \? _SUCCESS : _FAIL;\n//'

mutant "teardown: an add not refused once the interfaces are closed" ioctl_cfg80211.c \
	's/\tif \(dvobj->ndevs_closed\)( \{\n\t\tRTW_INFO\(FUNC_WIPHY_FMT" device going away: no interface added\\n")/\tif (0)$1/'
mutant "teardown: a delete not refused once the interfaces are closed" ioctl_cfg80211.c \
	's/\t\t\tif \(dvobj->ndevs_closed\) \{\n\t\t\t\tRTW_INFO\(FUNC_NDEV_FMT" device going away: the teardown unregisters it\\n",\n[^\n]*\n\t\t\t\tret = -ENODEV;\n\t\t\t\tgoto exit;\n\t\t\t\}\n//'
mutant "teardown: the interfaces closed after RTNL is released" os_intfs.c \
	's/(\tif \(rtnl_lock_needed\)\n\t\trtnl_lock\(\);\n)(\tdvobj->ndevs_closed = 1;\n)(\tif \(rtnl_lock_needed\)\n\t\trtnl_unlock\(\);\n)/$1$3$2/'
mutant "teardown: the interfaces closed without RTNL" os_intfs.c \
	's/\tif \(rtnl_lock_needed\)\n\t\trtnl_lock\(\);\n(\tdvobj->ndevs_closed = 1;\n)\tif \(rtnl_lock_needed\)\n\t\trtnl_unlock\(\);\n/\t(void)rtnl_lock_needed;\n$1/'
mutant "teardown: the interfaces closed after the loop" os_intfs.c \
	's/\tdvobj->ndevs_closed = 1;\n//; s/(\n\t\trtw_os_ndev_unregister\(adapter\);\n\t\}\n)/$1\tdvobj->ndevs_closed = 1;\n/'

mv_summary
