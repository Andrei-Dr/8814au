#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the receive path of the monitor vif (iw phy ... interface add ...
# type monitor) loses one of the things it stands on.
#
# The vif has no receiver of its own: rtw_recv_monitor() takes a clone of
# each frame the interface receives in monitor mode and hands it to
# rtw_mon_vif_rx(), which follows pmon_ndev to the vif's netdev in the
# receive context. The netdev can be deleted at any time. What keeps the
# reader off a freed netdev, and the frame path sound:
#   1. pmon_ndev is an __rcu pointer and every use of it goes through an RCU
#      accessor. rtw_mon_vif_rx() follows it once, inside rcu_read_lock() ...
#      rcu_read_unlock(), delivers only to a netdev that is running, and
#      frees a clone it did not deliver;
#   2. both teardown paths in ioctl_cfg80211.c clear pmon_ndev before they
#      unregister the netdev, so that the wait for readers inside
#      unregistering (synchronize_net()) covers every reader that saw it;
#   3. rtw_recv_monitor() takes the clone before it hands the skb to the
#      stack (after that the skb may be freed), with GFP_ATOMIC and outside
#      any RCU section, and hands the clone to the vif after the interface's
#      own frame, which so comes first in the backlog.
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
	hdr=$root/os_dep/linux/ioctl_cfg80211.h

	# 1. an __rcu pointer, used through the accessors only (comment lines aside)
	grep -Eq '^[[:space:]]*struct net_device __rcu \*pmon_ndev;' "$hdr" || {
		echo "ioctl_cfg80211.h: pmon_ndev must be declared __rcu"
		bad=1
	}
	n=$(grep -hE 'pmon_ndev' "$recv" "$cfg" | grep -Ev '^[[:space:]]*(/\*|\*)' |
		grep -Evc '(rcu_access_pointer|rcu_dereference|rcu_dereference_protected|rcu_assign_pointer|RCU_INIT_POINTER)\([^;]*pmon_ndev')
	[ "$n" = 0 ] || {
		echo "pmon_ndev is used without an RCU accessor in $n place(s)"
		bad=1
	}
	grep -Eq 'rcu_assign_pointer\(pwdev_priv->pmon_ndev, mon_ndev\);' "$cfg" || {
		echo "ioctl_cfg80211.c: the vif must be published with rcu_assign_pointer()"
		bad=1
	}

	# 1. the reader
	awk '/^static void rtw_mon_vif_rx\(_adapter \*padapter, struct sk_buff \*clone, unsigned int len\)$/ { p = 1; next }
	     p && /rcu_read_lock\(\);/ { lock = NR; nl++ }
	     p && /mon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);/ { rd = NR; n++ }
	     p && /pmon_ndev/ && !/mon = rcu_dereference\(/ { other = 1 }
	     p && /if \(mon && netif_running\(mon\)\) \{/ { run = NR }
	     p && /netif_rx\(clone\)/ { rx = NR }
	     p && /rcu_read_unlock\(\);/ { unlock = NR; nu++ }
	     p && /dev_kfree_skb_any\(clone\);/ { fr = NR }
	     p && /^}/ { exit }
	     END { exit !(nl == 1 && nu == 1 && n == 1 && !other && lock < rd && rd < run && run < rx && rx < unlock && unlock < fr) }' "$recv" || {
		echo "recv_linux.c: rtw_mon_vif_rx() must follow pmon_ndev once, under RCU, deliver only to a running netdev, and free a clone it kept"
		bad=1
	}

	# 3. the clone: before the skb is handed over, GFP_ATOMIC, no RCU section; delivered after the interface's frame
	awk '/^int rtw_recv_monitor\(/ { p = 1 }
	     p && /mon_skb = skb_clone\(skb, GFP_ATOMIC\);/ { c = NR }
	     p && /rtw_netif_rx\(padapter->pnetdev, skb\)/ { r = NR }
	     p && /rtw_mon_vif_rx\(padapter, mon_skb, len\);/ { m = NR }
	     p && /rcu_read_lock|rtw_skb_clone/ { no = 1 }
	     p && /^}/ { exit }
	     END { exit !(c && r && m && c < r && r < m && !no) }' "$recv" || {
		echo "recv_linux.c: rtw_recv_monitor() must clone (GFP_ATOMIC, no RCU section) before it hands the skb to the stack, and hand the clone to the vif after it"
		bad=1
	}

	# 2. every unregister of the vif comes after pmon_ndev was cleared, in both teardown paths
	n=$(awk '/RCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);/ { cleared = NR; c++ }
	     /unregister_netdev(ice)?\((ndev|mon_ndev|pwdev_priv->pmon_ndev)\);/ {
		u++
		# the clearing must be the nearest pmon_ndev statement above, within the same block
		if (!cleared || NR - cleared > 14) late++
	     }
	     /^}/ { cleared = 0 }
	     END { if (late || c != 3 || u != 5) print "bad " c " " u " " late + 0; else print "ok" }' "$cfg")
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
	src=$here/../../os_dep/linux
	neg() { # neg <name> <file> <perl substitution>: the audit must fail on the changed tree
		total=$((total + 1))
		rm -rf "$t/os_dep" && mkdir -p "$t/os_dep/linux" &&
			cp "$src/recv_linux.c" "$src/ioctl_cfg80211.c" "$src/ioctl_cfg80211.h" "$t/os_dep/linux/" || exit 2
		perl -0pi -e "$3" "$t/os_dep/linux/$2"
		if cmp -s "$src/$2" "$t/os_dep/linux/$2"; then
			echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
		fi
		if audit "$t" >/dev/null 2>&1; then echo "SURVIVED $1"; fail=$((fail + 1)); fi
	}
	R=recv_linux.c
	neg "no RCU around the delivery" $R 's/\trcu_read_lock\(\);\n(\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);\n\tif \(mon && netif_running\(mon\)\) \{\n\t\tif \(!clone\))/$1/'
	neg "the netdev read without the accessor" $R 's/(\tmon = )rcu_dereference\((adapter_wdev_data\(padapter\)->pmon_ndev)\);(\n\tif \(mon && netif_running\(mon\)\) \{\n\t\tif \(!clone\))/$1READ_ONCE($2);$3/'
	neg "the netdev read twice" $R 's/(\tif \(mon && netif_running\()mon(\)\) \{\n\t\tif \(!clone\))/$1rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev)$2/'
	neg "delivered to a netdev that is down" $R 's/\tif \(mon && netif_running\(mon\)\) \{(\n\t\tif \(!clone\))/\tif (mon) {$1/'
	neg "RCU left before the delivery" $R 's/(\tif \(mon && netif_running\(mon\)\) \{\n\t\tif \(!clone\))/\trcu_read_unlock();\n$1/'
	neg "a clone that was not delivered is not freed" $R 's/\n\tif \(clone\)\n\t\tdev_kfree_skb_any\(clone\);\n/\n/'
	neg "the clone taken after the skb was handed over" $R 's/(\tmon_vif = rtw_mon_vif_up\(padapter\);\n\tif \(mon_vif\)\n\t\tmon_skb = skb_clone\(skb, GFP_ATOMIC\);\n)(.*?)(\n\tif \(mon_vif\)\n\t\trtw_mon_vif_rx)/$2\n$1$3/s'
	neg "the clone handed to the vif before the interface gets its frame" $R 's/(\t\tmon_skb = skb_clone\(skb, GFP_ATOMIC\);\n)(.*?)\n(\tif \(mon_vif\)\n\t\trtw_mon_vif_rx\(padapter, mon_skb, len\);\n)/$1$3$2/s'
	neg "the clone allocated by the guess of the context" $R 's/mon_skb = skb_clone\(skb, GFP_ATOMIC\);/mon_skb = rtw_skb_clone(skb);/'
	neg "the clone taken inside an RCU section" $R 's/(\tif \(mon_vif\)\n)(\t\tmon_skb = skb_clone\(skb, GFP_ATOMIC\);\n)/$1\t\trcu_read_lock();\n$2\t\trcu_read_unlock();\n/'
	C=ioctl_cfg80211.c
	neg "vif deleted: unregistered before pmon_ndev is cleared" $C 's/\t\t\tRCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);\n(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\t\t\/\* wiphy mutex held.*?#endif\n)/$1\t\t\tRCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);\n/s'
	neg "wiphy freed: unregistered before pmon_ndev is cleared" $C 's/\t\tRCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);\n(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\tif \(dvobj->rtnl_holder_has_wiphy\).*?unregister_netdev\(mon_ndev\);\n)/$1\t\tRCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);\n/s'
	neg "vif deleted: pmon_ndev never cleared" $C 's/\t\t\tRCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);\n//'
	neg "the vif published with a plain store" $C 's/rcu_assign_pointer\(pwdev_priv->pmon_ndev, mon_ndev\);/pwdev_priv->pmon_ndev = mon_ndev;/'
	neg "the vif compared with a plain read" $C 's/if \(ndev == rcu_access_pointer\(pwdev_priv->pmon_ndev\)\) \{/if (ndev == pwdev_priv->pmon_ndev) {/'
	neg "pmon_ndev not declared __rcu" ioctl_cfg80211.h 's/struct net_device __rcu \*pmon_ndev;/struct net_device *pmon_ndev;/'
	echo "mon-vif-rx-audit: $((total - fail)) of $total negative tests fail the audit"
	[ "$fail" -eq 0 ]
}

case ${1:-} in
--selftest) selftest ;;
*) audit "${ROOT:-$here/../..}" && echo "mon-vif-rx-audit: the accessors, the reader, the hand-over and both teardown paths hold" ;;
esac
