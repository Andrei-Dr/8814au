#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the receive path of the monitor vif (iw phy ... interface add ...
# type monitor) loses one of the things it stands on.
#
# The vif has no receiver of its own: rtw_recv_monitor() hands a clone of
# each frame the interface receives in monitor mode to rtw_mon_vif_rx(),
# which reads the vif's netdev from pmon_ndev in the receive context. The
# netdev can be deleted at any time. What keeps the reader off a freed
# netdev:
#   1. rtw_mon_vif_rx() reads pmon_ndev once (READ_ONCE) inside
#      rcu_read_lock() ... rcu_read_unlock(), and delivers only to a netdev
#      that is running;
#   2. both teardown paths in ioctl_cfg80211.c clear pmon_ndev before they
#      unregister the netdev, so that the wait for readers inside
#      unregistering (synchronize_net()) covers every reader that saw it;
#   3. rtw_recv_monitor() calls rtw_mon_vif_rx() before it hands the skb to
#      the stack: after that the skb may be freed.
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

audit() {
	root=$1
	bad=0
	recv=$root/os_dep/linux/recv_linux.c
	cfg=$root/os_dep/linux/ioctl_cfg80211.c

	# 1. the reader
	awk '/^static void rtw_mon_vif_rx\(_adapter \*padapter, struct sk_buff \*skb\)$/ { p = 1; next }
	     p && /rcu_read_lock\(\);/ { lock = NR; nl++ }
	     p && /mon = READ_ONCE\(adapter_wdev_data\(padapter\)->pmon_ndev\);/ { rd = NR; n++ }
	     p && /pmon_ndev/ && !/READ_ONCE/ { other = 1 }
	     p && /if \(mon && netif_running\(mon\)\) \{/ { run = NR }
	     p && /rtw_netif_rx\(mon, clone\)/ { rx = NR }
	     p && /rcu_read_unlock\(\);/ { unlock = NR; nu++ }
	     p && /^}/ { exit }
	     END { exit !(nl == 1 && nu == 1 && n == 1 && !other && lock < rd && rd < run && run < rx && rx < unlock) }' "$recv" || {
		echo "recv_linux.c: rtw_mon_vif_rx() must read pmon_ndev once, under RCU, and deliver only to a running netdev"
		bad=1
	}

	# 3. the clone is taken before the skb is handed over
	awk '/^int rtw_recv_monitor\(/ { p = 1 }
	     p && /rtw_mon_vif_rx\(padapter, skb\);/ { m = NR }
	     p && /rtw_netif_rx\(padapter->pnetdev, skb\)/ { r = NR }
	     p && /^}/ { exit }
	     END { exit !(m && r && m < r) }' "$recv" || {
		echo "recv_linux.c: rtw_recv_monitor() must call rtw_mon_vif_rx() before it hands the skb to the stack"
		bad=1
	}

	# 2. every unregister of the vif comes after pmon_ndev was cleared, in both teardown paths
	n=$(awk '/WRITE_ONCE\(pwdev_priv->pmon_ndev, NULL\);/ { cleared = NR; c++ }
	     /unregister_netdev(ice)?\((ndev|mon_ndev|pwdev_priv->pmon_ndev)\);/ {
		u++
		# the clearing must be the nearest pmon_ndev statement above, within the same block
		if (!cleared || NR - cleared > 14) late++
	     }
	     /^}/ { cleared = 0 }
	     END { if (late || c != 2 || u != 5) print "bad " c " " u " " late + 0; else print "ok" }' "$cfg")
	[ "$n" = ok ] || {
		echo "ioctl_cfg80211.c: both teardown paths must clear pmon_ndev before each unregister of the vif ($n)"
		bad=1
	}
	return $bad
}

selftest() {
	t=$(mktemp -d) || exit 2
	trap 'rm -rf "$t"' EXIT
	fail=0 total=0
	neg() { # neg <name> <file> <perl substitution>: the audit must fail on the changed tree
		total=$((total + 1))
		rm -rf "$t/os_dep" && mkdir -p "$t/os_dep/linux" &&
			cp "$here/../../os_dep/linux/recv_linux.c" "$here/../../os_dep/linux/ioctl_cfg80211.c" "$t/os_dep/linux/" || exit 2
		perl -0pi -e "$3" "$t/os_dep/linux/$2"
		if cmp -s "$here/../../os_dep/linux/$2" "$t/os_dep/linux/$2"; then
			echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
		fi
		if audit "$t" >/dev/null 2>&1; then echo "SURVIVED $1"; fail=$((fail + 1)); fi
	}
	R=recv_linux.c
	neg "no RCU around the read" $R 's/\trcu_read_lock\(\);\n\tmon = READ_ONCE/\tmon = READ_ONCE/'
	neg "the netdev read twice" $R 's/if \(mon && netif_running\(mon\)\) \{/if (mon \&\& netif_running(adapter_wdev_data(padapter)->pmon_ndev)) {/'
	neg "delivered to a netdev that is down" $R 's/if \(mon && netif_running\(mon\)\) \{/if (mon) {/'
	neg "RCU left before the delivery" $R 's/(\tif \(mon && netif_running\(mon\)\) \{)/\trcu_read_unlock();\n$1/'
	neg "the clone taken after the skb was handed over" $R 's/\n\t\/\* before the skb is handed over: it may be freed by then \*\/\n\trtw_mon_vif_rx\(padapter, skb\);\n//; s/(\n_recv_drop:\n)/\n\trtw_mon_vif_rx(padapter, skb);$1/'
	C=ioctl_cfg80211.c
	neg "vif deleted: unregistered before pmon_ndev is cleared" $C 's/\t\t\tWRITE_ONCE\(pwdev_priv->pmon_ndev, NULL\);\n(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\t\t\/\* wiphy mutex held.*?#endif\n)/$1\t\t\tWRITE_ONCE(pwdev_priv->pmon_ndev, NULL);\n/s'
	neg "wiphy freed: unregistered before pmon_ndev is cleared" $C 's/\t\tWRITE_ONCE\(pwdev_priv->pmon_ndev, NULL\);\n(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\tif \(dvobj->rtnl_holder_has_wiphy\).*?unregister_netdev\(mon_ndev\);\n)/$1\t\tWRITE_ONCE(pwdev_priv->pmon_ndev, NULL);\n/s'
	neg "vif deleted: pmon_ndev never cleared" $C 's/\t\t\tWRITE_ONCE\(pwdev_priv->pmon_ndev, NULL\);\n//'
	echo "mon-vif-rx-audit: $((total - fail)) of $total negative tests fail the audit"
	[ "$fail" -eq 0 ]
}

case ${1:-} in
--selftest) selftest ;;
*) audit "${ROOT:-$here/../..}" && echo "mon-vif-rx-audit: the reader, the hand-over and both teardown paths hold" ;;
esac
