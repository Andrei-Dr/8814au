#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the receive path of the monitor vif (iw phy ... interface add ...
# type monitor) loses one of the things it stands on.
#
# The vif has no receiver of its own: the monitor path gives it its frame of
# each one the adapter receives in monitor mode and rtw_recv_monitor() hands
# that to rtw_mon_vif_rx(), which follows pmon_ndev to the vif's netdev in
# the receive context. The netdev can be deleted at any time. What keeps the
# reader off a freed netdev, and the frame path sound:
#   1. pmon_ndev is an __rcu pointer and every use of it goes through an RCU
#      accessor. rtw_mon_vif_rx() follows it once, inside rcu_read_lock() ...
#      rcu_read_unlock(), delivers only to a netdev that is running, and
#      frees a frame it did not deliver, the driver's own skb as the driver
#      allocated it;
#   2. both teardown paths in ioctl_cfg80211.c clear pmon_ndev before they
#      unregister the netdev, so that the wait for readers inside
#      unregistering (synchronize_net()) covers every reader that saw it;
#   3. the vif's frame is allocated only where both interfaces take the
#      frame: fill_radiotap_hdr() takes one clone, or one copy where the
#      vif's radiotap header differs, and recv_frame_monitor() without a
#      radiotap header one clone; no other allocation is on the monitor path,
#      so a frame only one interface takes costs none (where the vif alone
#      takes it, it gets the skb itself). Each is taken before
#      rtw_recv_monitor() hands the skb to the stack (after that the skb may
#      be freed), with GFP_ATOMIC and outside any RCU section, and handed to
#      the vif after the interface's own frame, which so comes first in the
#      backlog.
#
# What the vif receives goes by the mode of the adapter's interface: every
# frame in monitor mode, what the receive filter opened for it lets in beside
# a station (include/rtw_mon_sniff.h, tools/mon-sniff-test), nothing in any
# other mode. A capture on it must not thin out or go silent without a line
# in the kernel log:
#   4. bringing the vif up beside an interface that is not in monitor mode
#      says so (rtw_cfg80211_monitor_if_open());
#   5. rtw_set_802_11_infrastructure_mode(), through which every change of
#      the interface's mode goes, reads the old mode before it clears it and
#      the new one before it releases the lock, and after the lock, when the
#      change changed what the vif receives (monitor mode, a station, or
#      neither: rtw_mon_vif_rx_of()), calls
#      rtw_cfg80211_mon_vif_primary_mode(), which speaks for a vif that is
#      up, followed under RCU;
#   6. the three lines (every frame, beside a station, transmits only) go by
#      the same rule and are rate-limited (rtw_mon_vif_say()).
#
# The private data of the vif's netdev is the adapter of the interface it was
# added to:
#   7. cfg80211_rtw_change_iface() answers a request on the vif before it
#      opens or retypes anything, and accepts no type but monitor for it.
#
# The vif is taken down from two threads: its delete through nl80211, under
# RTNL, and the unregister of the adapter's interface, which a USB disconnect
# reaches without it:
#   8. rtw_wdev_unregister() reads pmon_ndev, clears it and unregisters the
#      netdev under RTNL, taken there unless this thread is the one on record
#      as holding it, so that only one of the two unregisters the netdev; and
#      it takes the wiphy mutex as held (rtnl_holder_has_wiphy) only as that
#      thread, never on the word of a request that runs in another.
#
# The wiphy outlives the adapter's interface by a moment, and a request can
# add a vif to it in that moment. The vif would be left registered, pointing
# at an adapter that is freed next:
#   9. rtw_wdev_unregister() does not look at pmon_ndev before it has RTNL,
#      and under it first closes the interface to new vifs (mon_vif_closed);
#      rtw_cfg80211_add_monitor_if(), which runs under RTNL, refuses with
#      -ENODEV once it is closed, before it allocates anything. So an add
#      comes before the unregister, which then finds its vif and takes it
#      down, or after it and is refused. rtw_wdev_alloc() opens the interface
#      again; nothing else writes the flag.
#
# The private data of the vif's netdev is the adapter of the interface it was
# added to, so an op of cfg80211 that takes its adapter from the netdev or
# the wireless device it is called with acts on that interface. cfg80211
# itself (read in 6.1) stops most ops for a monitor interface; these it lets
# through, and each must answer the vif before it calls anything or writes
# through a pointer:
#  10. remain_on_channel, cancel_remain_on_channel, external_auth,
#      set_power_mgmt and set_bitrate_mask would change the interface (its
#      scan, its P2P role, the radio's channel, its authentication state, its
#      power save, the rates it sends its peers): refused
#      with -EOPNOTSUPP, the answer a scan and a type change on the vif get.
#      The test is rtw_cfg80211_ndev_is_mon_vif(): the netdev operations
#      of the vif, which only the vif is given and which are its own for
#      as long as its netdev exists. Not pmon_ndev, the adapter's netdev
#      or its wireless device: the unregister of the interface clears or
#      frees those under RTNL before the vif is gone, and these ops run
#      under the wiphy mutex without RTNL, so a request on the vif in
#      between would be taken for one on the interface.
#  11. get_key, get_station and dump_station read the keys and the stations
#      of the interface and reported them as the vif's. The vif has neither:
#      -ENOENT, which is what mac80211 answers for a monitor interface, and
#      what ends a station dump as an empty list.
#  12. every op in rtw_cfg80211_ops has a verdict in VIF_OPS below, and an op
#      that has the vif's case itself tests for the vif. A new op fails the
#      audit until it was read for a call on the vif.
#  13. the vif's own set_mac_address sets the address (eth_mac_addr()): it
#      does not answer success for a request it ignored.
#  14. the driver sets no EXT_KEY_ID extended feature. The verdicts of
#      set_default_key and add_key above (cfg80211 answers a monitor
#      interface itself) were read in 6.1 for a wiphy without it: with it,
#      nl80211_set_key() takes another path for a key that names no default
#      slot (nl80211.c, the NL80211_EXT_FEATURE_EXT_KEY_ID test), and the
#      vif would meet add_key. Whoever sets it reads that path for the vif first
#      and then changes this rule.
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

# Every op of rtw_cfg80211_ops, and what a call with the vif's netdev or
# wireless device meets (rule 12). Read for each op in the driver and in
# net/wireless of 6.1:
#   refused   rule 10
#   noent     rule 11
#   own       the op has the vif's case itself and must test for the vif
#             (change_virtual_intf: rule 7; del_virtual_intf takes the vif
#             down; scan refuses it; the frame registrations of the vif are
#             not the interface's)
#   radio     the op takes no interface, or acts on the radio as a whole or
#             reports it, and the vif is on that radio (cfg80211 refuses a
#             monitor channel while another kind of interface is up)
#   cfg80211  cfg80211 answers a monitor interface before the driver is
#             called: the key commands -EINVAL (no key is allowed on a
#             monitor interface), set_txq_params and del_station -EINVAL,
#             the others -EOPNOTSUPP by the interface type
#   unbuilt   not compiled in the default build (mesh, TDLS, scheduled scan,
#             fast transition, the P2P device, GTK offload, ACS, rfkill
#             polling, and the ops of kernels before 3.6); whoever builds
#             one reads it for the vif first and gives it a verdict above
VIF_OPS="
change_virtual_intf:own add_key:cfg80211 get_key:noent del_key:cfg80211
set_default_key:cfg80211 set_default_mgmt_key:cfg80211 set_rekey_data:unbuilt
get_station:noent scan:own set_wiphy_params:radio connect:cfg80211
disconnect:cfg80211 join_ibss:cfg80211 leave_ibss:cfg80211 set_tx_power:radio
get_tx_power:radio set_power_mgmt:refused set_pmksa:cfg80211 del_pmksa:cfg80211
flush_pmksa:cfg80211 add_virtual_intf:radio del_virtual_intf:own
add_beacon:unbuilt set_beacon:unbuilt del_beacon:unbuilt start_ap:cfg80211
change_beacon:cfg80211 stop_ap:cfg80211 set_mac_acl:cfg80211
add_station:cfg80211 del_station:cfg80211 change_station:cfg80211
dump_station:noent change_bss:cfg80211 set_txq_params:cfg80211
set_channel:unbuilt get_mesh_config:unbuilt update_mesh_config:unbuilt
join_mesh:unbuilt leave_mesh:unbuilt add_mpath:unbuilt del_mpath:unbuilt
change_mpath:unbuilt get_mpath:unbuilt dump_mpath:unbuilt get_mpp:unbuilt
dump_mpp:unbuilt set_monitor_channel:radio get_channel:radio
remain_on_channel:refused cancel_remain_on_channel:refused
start_p2p_device:unbuilt stop_p2p_device:unbuilt update_ft_ies:unbuilt
mgmt_tx:cfg80211 update_mgmt_frame_registrations:own mgmt_frame_register:own
action:unbuilt tdls_mgmt:unbuilt tdls_oper:unbuilt sched_scan_start:unbuilt
sched_scan_stop:unbuilt suspend:unbuilt resume:unbuilt rfkill_poll:unbuilt
dump_survey:unbuilt external_auth:refused set_bitrate_mask:refused
"
ops_with() { # ops_with <verdict>: the ops that have it
	for o in $VIF_OPS; do
		case $o in *:"$1") echo "${o%%:*}" ;; esac
	done
}
VIF_REFUSED=$(ops_with refused | tr '\n' ' ')
VIF_NOENT=$(ops_with noent | tr '\n' ' ')

# vif_answered <function> <errno> <file>: the function answers the monitor vif
# with -<errno>, and before that test nothing is called but the accessors
# that lead from the request to the adapter, and nothing is stored through a
# pointer.
vif_answered() {
	awk -v fn="$1" -v er="$2" '
	function pure(s,    name) {
		while (match(s, /[A-Za-z_][A-Za-z0-9_]*\(/)) {
			name = substr(s, RSTART, RLENGTH - 1)
			s = substr(s, RSTART + RLENGTH)
			if (name !~ /^(rtw_netdev_priv|wdev_to_ndev|ndev_to_wdev|wiphy_to_adapter|wiphy_to_pd_wdev|adapter_wdev_data|ieee80211_frequency_to_channel|defined|KERNEL_VERSION)$/)
				return 0
		}
		return 1
	}
	!p && $0 ~ ("^(static )?(int|s32)[ \t]+" fn "\\(") { p = 1; next }
	p == 1 && /^\{/ { p = 2; next }
	p == 2 && /^}/ { exit }
	p == 2 && !t && /rtw_cfg80211_ndev_is_mon_vif\(/ {
		# the test is the condition of an if, not negated or mixed with another, and the answer is its body
		if ($0 ~ /^[ \t]+if \((wdev_to_ndev\(wdev\) && )?rtw_cfg80211_ndev_is_mon_vif\([^;]*\)\)( \{)?$/) { t = NR; br = ($0 ~ /\{$/) } else early = 1
		next
	}
	p == 2 && !t && /^[ \t]*(\/\*|\*|#)/ { next }
	p == 2 && !t && (!pure($0) || /->[][A-Za-z0-9_.]+[ \t]*(=[^=]|\+\+|--|[-+|&]=)/) { early = 1 }
	# the body is "return -E;" (braces or not), or in braces "err = -E;" / "ret = -E;" and a goto, and then ends
	p == 2 && t && NR == t + 1 && /^[ \t]+(return|err =|ret =) -[A-Z]+;$/ { n++; isret = ($0 ~ /return/); if ($0 ~ ("-" er ";$")) e = NR }
	p == 2 && t && NR == t + 2 && !isret && /^[ \t]+goto [a-z_]+;$/ { g = 1 }
	p == 2 && t && br && NR == t + (isret ? 2 : 3) && /^[ \t]*}$/ { closed = 1 }
	END { exit !(t && !early && e && n == 1 && (isret ? (!br || closed) : (br && g && closed))) }' "$3"
}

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
	n=$(grep -hE 'pmon_ndev' "$recv" "$cfg" | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' |
		grep -Evc '(rcu_access_pointer|rcu_dereference|rtnl_dereference|rcu_assign_pointer|RCU_INIT_POINTER)\([^;]*pmon_ndev')
	[ "$n" = 0 ] || {
		echo "pmon_ndev is used without an RCU accessor in $n place(s)"
		bad=1
	}
	grep -Eq 'rcu_assign_pointer\(pwdev_priv->pmon_ndev, mon_ndev\);' "$cfg" || {
		echo "ioctl_cfg80211.c: the vif must be published with rcu_assign_pointer()"
		bad=1
	}

	# 1. the reader
	awk '/^static void rtw_mon_vif_rx\(_adapter \*padapter, struct sk_buff \*skb, unsigned int len, bool drv_skb\)$/ { p = 1; next }
	     p && /rcu_read_lock\(\);/ { lock = NR; nl++ }
	     p && /mon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);/ { rd = NR; n++ }
	     p && /pmon_ndev/ && !/mon = rcu_dereference\(/ { other = 1 }
	     p && /if \(mon && netif_running\(mon\)\) \{/ { run = NR }
	     p && /^\t\t\tif \(drv_skb\) \{$/ { d = NR }
	     p && d && NR == d + 1 && /^\t\t\t\trc = rtw_netif_rx\(mon, skb\);$/ { rx1 = NR }
	     p && /^\t\t\t\trc = netif_rx\(skb\);$/ { rx2 = NR }
	     p && /netif_rx\(/ { nx++ }
	     p && /rcu_read_unlock\(\);/ { unlock = NR; nu++ }
	     p && /^\tif \(skb && drv_skb\)$/ { f1 = NR }
	     p && f1 && NR == f1 + 1 && /^\t\trtw_skb_free\(skb\);$/ { f2 = NR }
	     p && f2 && NR == f2 + 1 && /^\telse if \(skb\)$/ { f3 = NR }
	     p && f3 && NR == f3 + 1 && /^\t\tdev_kfree_skb_any\(skb\);$/ { fr = NR }
	     p && /^}/ { exit }
	     END { exit !(nl == 1 && nu == 1 && n == 1 && !other && lock < rd && rd < run && run < d && rx1 && rx2 > rx1 && nx == 2 &&
			  rx2 < unlock && unlock < f1 && fr) }' "$recv" || {
		echo "recv_linux.c: rtw_mon_vif_rx() must follow pmon_ndev once, under RCU, deliver only to a running netdev, and free a frame it kept, the driver's skb as the driver's"
		bad=1
	}

	# 3. the vif's frame: allocated only where both take the frame, once, GFP_ATOMIC, no RCU section, before the
	# skb is handed over; delivered after the interface's frame
	alloc='(skb_clone|skb_copy|skb_copy_expand|pskb_copy|pskb_copy_for_clone|skb_realloc_headroom|alloc_skb|__alloc_skb|netdev_alloc_skb|__netdev_alloc_skb|dev_alloc_skb|skb_unshare|skb_share_check|rtw_skb_alloc|rtw_skb_clone|rtw_skb_copy|rtw_skb_alloc_f)\('
	core=$root/core/rtw_recv.c
	ALLOC=$alloc awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /rcu_read_lock/ { no = 1 }
	     p && $0 ~ ENVIRON["ALLOC"] { na++ }
	     p && /^\t\tcopy = skb_copy_expand\(skb, rt_len, 0, GFP_ATOMIC\);$/ { c = NR }
	     p && /^\t\t\*vif_skb = skb_clone\(skb, GFP_ATOMIC\);$/ { k = NR }
	     p && /^}/ { exit }
	     END { exit !(c && k && na == 2 && !no) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must take the vif's frame (one copy or one clone, GFP_ATOMIC, no RCU section) and allocate nothing else"
		bad=1
	}
	ALLOC=$alloc awk '/^int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)$/ { p = 1 }
	     p && /rcu_read_lock/ { no = 1 }
	     p && $0 ~ ENVIRON["ALLOC"] { na++ }
	     p && /^\t\tvif_skb = skb_clone\(pskb, GFP_ATOMIC\);$/ { k = NR }
	     p && /fill_radiotap_hdr\(padapter, rframe, \(u8 \*\)pskb, to, &vif_skb\)/ { f = NR }
	     p && /^\tret = rtw_recv_monitor\(padapter, rframe, to, vif_skb\);$/ { r = NR }
	     p && /^}/ { exit }
	     END { exit !(k && na == 1 && f && r > f && r > k && !no) }' "$core" || {
		echo "rtw_recv.c: recv_frame_monitor() must take the vif's frame (the radiotap header's, or one clone without it, GFP_ATOMIC, no RCU section) before rtw_recv_monitor() hands the skb over, and allocate nothing else"
		bad=1
	}
	ALLOC=$alloc awk '/^int rtw_recv_monitor\(/ { p = 1 }
	     p && /rcu_read_lock/ { no = 1 }
	     p && $0 ~ ENVIRON["ALLOC"] { na++ }
	     p && /rtw_netif_rx\(padapter->pnetdev, skb\)/ { r = NR }
	     p && /^\tif \(\(to & RTW_MON_FCSFAIL_IF\) && \(to & RTW_MON_FCSFAIL_VIF\)\) \{$/ { b = NR }
	     p && b && NR == b + 1 && /^\t\trtw_mon_vif_rx\(padapter, mon_skb, mon_len, false\);$/ { m = NR }
	     p && /^\t\t\trtw_mon_vif_rx\(padapter, skb, len, true\);$/ { s = NR }
	     p && /rtw_mon_vif_rx\(/ { nm++ }
	     p && /^}/ { exit }
	     END { exit !(r && m > r && s && nm == 2 && !na && !no) }' "$recv" || {
		echo "recv_linux.c: rtw_recv_monitor() must allocate nothing, hand the vif its frame after the interface got the skb, and the skb itself where the vif alone takes the frame"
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
	     END { if (late || c != 3 || u != 4) print "bad " c " " u " " late + 0; else print "ok" }' "$cfg")
	[ "$n" = ok ] || {
		echo "ioctl_cfg80211.c: both teardown paths must clear pmon_ndev before each unregister of the vif ($n)"
		bad=1
	}

	# 8. the unregister of the adapter's interface takes the vif down under RTNL, as the vif's delete does
	awk '/^void rtw_wdev_unregister\(struct wireless_dev \*wdev\)$/ { p = 1; next }
	     p && /^\trtnl_held = !rtw_rtnl_lock_needed\(dvobj\);$/ { h = NR }
	     p && /^\tif \(!rtnl_held\)$/ { nh++; if (!l1) l1 = NR; else l2 = NR }
	     p && /^\t\trtnl_lock\(\);$/ { lk = NR }
	     p && /^\tmon_ndev = rtnl_dereference\(pwdev_priv->pmon_ndev\);$/ { rd = NR }
	     p && /^\tif \(mon_ndev\) \{$/ { t = NR }
	     p && /RCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);/ { c = NR }
	     p && /^\t\tif \(rtnl_held && dvobj->rtnl_holder_has_wiphy\)$/ { w = NR }
	     p && /rtnl_holder_has_wiphy/ && !/^[[:space:]]*(\/\*|\*)/ && !/^\t\tif \(rtnl_held && dvobj->rtnl_holder_has_wiphy\)$/ { nw++ }
	     p && /unregister_netdev\(/ { plain = 1 }
	     p && /rcu_dereference_protected/ { prot = 1 }
	     p && /^\t\trtnl_unlock\(\);$/ { ul = NR }
	     p && /^}/ { exit }
	     END { exit !(h && nh >= 2 && l1 == h + 1 && lk == l1 + 1 && rd > lk && rd <= lk + 2 && t == rd + 1 && c > t && w > c && !nw &&
			  l2 > w && ul == l2 + 1 && !plain && !prot) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_wdev_unregister() must read, clear and unregister the vif under RTNL (taken here, or held by this thread), and take rtnl_holder_has_wiphy only as the thread that holds RTNL"
		bad=1
	}

	# 9. no vif is added to an interface that is being unregistered
	grep -Eq '^[[:space:]]*bool mon_vif_closed;' "$hdr" || {
		echo "ioctl_cfg80211.h: rtw_wdev_priv must have the flag mon_vif_closed"
		bad=1
	}
	awk '/^void rtw_wdev_unregister\(struct wireless_dev \*wdev\)$/ { p = 1; next }
	     p && /^\t\trtnl_lock\(\);$/ { lk = NR }
	     p && /^\tpwdev_priv->mon_vif_closed = true;$/ { cl = NR; nc++ }
	     p && /^\tmon_ndev = rtnl_dereference\(pwdev_priv->pmon_ndev\);$/ { rd = NR }
	     p && /pmon_ndev/ && !/^[[:space:]]*(\/\*|\*)/ { np++; if (!first) first = NR }
	     p && /^}/ { exit }
	     END { exit !(lk && nc == 1 && cl == lk + 1 && rd == cl + 1 && first == rd) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_wdev_unregister() must not look at pmon_ndev before it has RTNL, and must close the interface to new vifs under it, before it reads the pointer"
		bad=1
	}
	awk '/^static int rtw_cfg80211_add_monitor_if\(_adapter \*padapter, char \*name, struct net_device \*\*ndev\)$/ { p = 1; next }
	     p && /^\tASSERT_RTNL\(\);$/ { a = NR }
	     p && /^\tif \(pwdev_priv->mon_vif_closed\) \{$/ { t = NR; nt++ }
	     p && t && !e && /^\t\tret = -[A-Z]+;$/ { e = NR; enodev = /^\t\tret = -ENODEV;$/ }
	     p && e && !g && /^\t\tgoto out;$/ { g = NR }
	     p && !al && /alloc_etherdev\(|rtw_zmalloc\(|register_netdevice\(/ { al = NR }
	     p && !ex && /rcu_access_pointer\(pwdev_priv->pmon_ndev\)/ { ex = NR }
	     p && /^}/ { exit }
	     END { exit !(a && nt == 1 && t > a && e > t && e <= t + 3 && enodev && g == e + 1 && al > g && ex > g) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_add_monitor_if() must refuse with -ENODEV, under RTNL and before it allocates anything, once the interface is closed to new vifs"
		bad=1
	}
	awk '/^int rtw_wdev_alloc\(_adapter \*padapter, struct wiphy \*wiphy\)$/ { p = 1; next }
	     p && /^\tpwdev_priv->mon_vif_closed = false;$/ { n++ }
	     p && /^}/ { exit }
	     END { exit !(n == 1) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_wdev_alloc() must open the interface to vifs again"
		bad=1
	}
	n=$(grep -rhE 'mon_vif_closed' "$root/core" "$root/os_dep" "$root/hal" "$root/include" 2>/dev/null |
		grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -Evc '^[[:space:]]*bool mon_vif_closed;$')
	[ "$n" = 3 ] || {
		echo "mon_vif_closed must be set by rtw_wdev_unregister(), cleared by rtw_wdev_alloc() and tested by the add of a vif, and used nowhere else ($n uses, want 3)"
		bad=1
	}

	# 10. the ops that would change the interface through the vif refuse it first
	awk '/&rtw_cfg80211_monitor_if_ops/ { uses++ }
	     /^\tmon_ndev->netdev_ops = &rtw_cfg80211_monitor_if_ops;$/ { given++ }
	     /^static bool rtw_cfg80211_ndev_is_mon_vif\(struct net_device \*ndev\)$/ { p = 1; next }
	     p && /^\treturn ndev->netdev_ops == &rtw_cfg80211_monitor_if_ops;$/ { r++ }
	     p && /pmon_ndev|rtw_wdev|pnetdev|rtw_netdev_priv|padapter/ { torn++ }
	     p && /^}/ { p = 0 }
	     END { exit !(r == 1 && !torn && given == 1 && uses == 2) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_ndev_is_mon_vif() must know the vif by the netdev operations it was added with (given to the vif and to no other netdev), not by a pointer that a teardown clears or frees"
		bad=1
	}
	for op in $VIF_REFUSED; do
		vif_answered "cfg80211_rtw_$op" EOPNOTSUPP "$cfg" || {
			echo "ioctl_cfg80211.c: cfg80211_rtw_$op() must refuse the monitor vif with -EOPNOTSUPP before it calls anything or writes through a pointer"
			bad=1
		}
	done

	# 11. the ops that read what the vif does not have say so
	for op in $VIF_NOENT; do
		vif_answered "cfg80211_rtw_$op" ENOENT "$cfg" || {
			echo "ioctl_cfg80211.c: cfg80211_rtw_$op() must answer the monitor vif with -ENOENT before it calls anything or writes through a pointer"
			bad=1
		}
	done

	# 12. every op has a verdict for a call on the vif, and no verdict is for an op that is gone
	have=$(awk '/^static struct cfg80211_ops rtw_cfg80211_ops = \{$/ { p = 1; next }
		    p && /^};/ { exit }
		    p && /^[ \t]*\.[a-z_0-9]+ = / { sub(/^[ \t]*\./, ""); sub(/ = .*/, ""); print }' "$cfg" | sort | tr '\n' ' ')
	want=$(for o in $VIF_OPS; do echo "${o%%:*}"; done | sort | tr '\n' ' ')
	[ -n "$have" ] && [ "$have" = "$want" ] || {
		echo "ioctl_cfg80211.c: the ops of rtw_cfg80211_ops and the audit's verdicts for a call on the monitor vif (VIF_OPS) differ:"
		for x in $have; do case " $want" in *" $x "*) ;; *) echo "  no verdict for .$x" ;; esac; done
		for x in $want; do case " $have" in *" $x "*) ;; *) echo "  a verdict for .$x, which rtw_cfg80211_ops does not have" ;; esac; done
		bad=1
	}
	for o in $VIF_OPS; do
		case ${o#*:} in refused | noent | own | radio | cfg80211 | unbuilt) ;;
		*) echo "audit.sh: $o: no such verdict"; bad=1 ;;
		esac
	done
	# 13. a request to set the vif's address sets it
	awk '/^static int rtw_cfg80211_monitor_if_set_mac_address\(struct net_device \*ndev, void \*addr\)$/ { p = 1; next }
	     p && /^\treturn eth_mac_addr\(ndev, addr\);$/ { r = NR }
	     p && /return/ { n++ }
	     p && /^}/ { exit }
	     END { exit !(r && n == 1) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_monitor_if_set_mac_address() must set the address (eth_mac_addr()), not answer 0 for a request it ignored"
		bad=1
	}
	# 14. no EXT_KEY_ID extended feature (a line that is not a comment)
	if grep -n 'EXT_KEY_ID' "$root"/os_dep/linux/*.c "$root"/core/*.c "$root"/hal/*.c 2>/dev/null |
		grep -Ev '^[^:]*:[0-9]*:[ \t]*(/\*|\*|//)' | grep -q .; then
		echo "the driver sets or tests NL80211_EXT_FEATURE_EXT_KEY_ID: the verdicts of set_default_key and add_key for the vif (rule 14) were read without it"
		bad=1
	fi

	for op in $(ops_with own); do
		fn=$(awk -v op="$op" '/^static struct cfg80211_ops rtw_cfg80211_ops = \{$/ { p = 1; next }
			  p && /^};/ { exit }
			  p && $1 == "." op && $2 == "=" { sub(/,$/, "", $3); print $3 }' "$cfg")
		awk -v fn="$fn" 'fn != "" && $0 ~ ("^static (int|void) " fn "\\(") { p = 1 }
		     p && /^}/ { exit }
		     p && /rcu_access_pointer\(.*pmon_ndev\)|wdev != p?adapter->rtw_wdev|rtw_cfg80211_ndev_is_mon_vif\(/ { f = 1 }
		     END { exit !f }' "$cfg" || {
			echo "ioctl_cfg80211.c: .$op (${fn:-?}) must test for the monitor vif: it has the vif's case itself"
			bad=1
		}
	done

	# 4. the vif brought up beside an interface that is not in monitor mode
	awk '/^static int rtw_cfg80211_monitor_if_open\(struct net_device \*ndev\)$/ { p = 1; next }
	     p && /if \(!MLME_IS_MONITOR\(padapter\)\)$/ { c = NR }
	     p && /rtw_mon_vif_say\(ndev, padapter, false\);/ { s = NR }
	     p && /^}/ { exit }
	     END { exit !(c && s == c + 1) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_monitor_if_open() must say that the vif only transmits when the interface is not in monitor mode"
		bad=1
	}

	# 5. the interface entering or leaving monitor mode
	awk '/^u8 rtw_set_802_11_infrastructure_mode\(/ { p = 1 }
	     p && /^\t\twas_sta = check_fwstate\(pmlmepriv, WIFI_STATION_STATE\);$/ { wsta = NR }
	     p && /was_monitor = check_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);/ { was = NR }
	     p && /_clr_fwstate_\(pmlmepriv, ~WIFI_NULL_STATE\);/ { clr = NR }
	     p && /set_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);/ { set = NR }
	     p && /is_monitor = check_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);/ { is = NR }
	     p && /^\t\tis_sta = check_fwstate\(pmlmepriv, WIFI_STATION_STATE\);$/ { ista = NR }
	     p && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { unl = NR }
	     p && /if \(rtw_mon_vif_rx_of\(was_monitor, was_sta\) != rtw_mon_vif_rx_of\(is_monitor, is_sta\)\)$/ { cond = NR }
	     p && /rtw_cfg80211_mon_vif_primary_mode\(padapter, is_monitor\);/ { call = NR; nc++ }
	     p && /^}/ { exit }
	     END { exit !(was && wsta == was - 1 && clr == was + 1 && set > clr && is > set && ista == is + 1 && unl > ista && cond > unl && call == cond + 1 && nc == 1) }' \
		"$root/core/rtw_ioctl_set.c" || {
		echo "rtw_ioctl_set.c: rtw_set_802_11_infrastructure_mode() must tell the monitor vif, after the lock, when the change of the mode changed what it receives"
		bad=1
	}
	awk '/^void rtw_cfg80211_mon_vif_primary_mode\(_adapter \*padapter, bool monitor\)$/ { p = 1; next }
	     p && /rcu_read_lock\(\);/ { lock = NR }
	     p && /mon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);/ { rd = NR }
	     p && /if \(mon && netif_running\(mon\)\)$/ { run = NR }
	     p && /rtw_mon_vif_say\(mon, padapter, monitor\);/ { say = NR }
	     p && /rcu_read_unlock\(\);/ { unlock = NR }
	     p && /^}/ { exit }
	     END { exit !(lock && lock < rd && rd < run && say == run + 1 && say < unlock) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_mon_vif_primary_mode() must speak for a vif that is up, followed under RCU"
		bad=1
	}

	# 6. the three lines, by the rule, rate-limited
	awk '/^static void rtw_mon_vif_say\(struct net_device \*mon, _adapter \*padapter, bool receives\)$/ { p = 1; next }
	     p && /if \(rtw_drv_log_level < _DRV_ALWAYS_ \|\| !__ratelimit\(&rs\)\)$/ { rl = NR }
	     p && /^\tswitch \(rtw_mon_vif_rx_of\(receives, MLME_IS_STA\(padapter\)\)\) \{$/ { sw = NR }
	     p && /^\tcase RTW_MON_VIF_RX_ALL:$/ { call = NR }
	     p && /RTW_PRINT\(NDEV_FMT" receives every frame: "/ { all = NR }
	     p && /^\tcase RTW_MON_VIF_RX_STA:$/ { csta = NR }
	     p && /RTW_PRINT\(NDEV_FMT" receives beside the station "/ { sta = NR }
	     p && /^\tdefault:$/ { cdef = NR }
	     p && /RTW_PRINT\(NDEV_FMT" transmits only: /{ only = NR }
	     p && /^}/ { exit }
	     END { exit !(rl && sw > rl && call > sw && all == call + 1 && csta > all && sta == csta + 1 && cdef > sta && only == cdef + 1) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_mon_vif_say() must print the three lines by rtw_mon_vif_rx_of(), rate-limited"
		bad=1
	}

	# 7. a request on the vif's netdev ends before the interface is opened and retyped
	awk '/^static int cfg80211_rtw_change_iface\(/ { p = 1 }
	     p && !v && /if \(ndev == rcu_access_pointer\(adapter_wdev_data\(padapter\)->pmon_ndev\)\) \{/ { v = NR }
	     p && v && !t && /if \(type != NL80211_IFTYPE_MONITOR\) \{$/ { t = NR }
	     p && t && !e && /ret = -EOPNOTSUPP;/ { e = NR }
	     p && v && !g && /goto exit;/ { g = NR }
	     p && !o && /netdev_open\(ndev\)/ { o = NR }
	     p && /^}/ { exit }
	     END { exit !(v && t == v + 1 && e == t + 1 && g > e && g <= e + 5 && o > g) }' "$cfg" || {
		echo "ioctl_cfg80211.c: cfg80211_rtw_change_iface() must answer a request on the monitor vif before it opens or retypes the interface"
		bad=1
	}
	return $bad
}

# attrib <name> <first line of the audit's failure>: a negative test must fail the audit the way
# selftest.expected records for it (SELFTEST_WRITE=1 rewrites the file), so that it cannot pass on
# a failure of another rule, a broken scratch tree or a typo in its own pattern
attrib() {
	if [ -n "${SELFTEST_WRITE:-}" ]; then
		printf '%s\t%s\n' "$1" "$2" >> "$here/selftest.expected.new"
		return 0
	fi
	want=$(awk -F'\t' -v n="$1" '$1 == n { print substr($0, length(n) + 2); exit }' "$here/selftest.expected" 2>/dev/null)
	if [ "$want" != "$2" ]; then
		echo "DRIFT    $1: fails with \"$2\", recorded \"$want\""
		fail=$((fail + 1))
	fi
}

selftest() {
	t=$(mktemp -d) || exit 2
	trap 'rm -rf "$t"' EXIT
	fail=0 total=0
	src=$here/../..
	scratch() {
		rm -rf "$t/os_dep" "$t/core" && mkdir -p "$t/os_dep/linux" "$t/core" &&
			cp "$src/os_dep/linux/recv_linux.c" "$src/os_dep/linux/ioctl_cfg80211.c" "$src/os_dep/linux/ioctl_cfg80211.h" \
				"$t/os_dep/linux/" &&
			cp "$src/os_dep/linux/os_intfs.c" "$t/os_dep/linux/" &&
			cp "$src/core/rtw_ioctl_set.c" "$src/core/rtw_recv.c" "$t/core/" || exit 2
	}
	# the scratch copy itself must pass, or every negative test would look caught
	scratch
	audit "$t" >/dev/null 2>&1 || { echo "the unchanged scratch copy fails the audit"; exit 2; }
	neg() { # neg <name> <file> <perl substitution>: the audit must fail on the changed tree
		total=$((total + 1))
		scratch
		perl -0pi -e "$3" "$t/$2"
		if cmp -s "$src/$2" "$t/$2"; then
			echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
		fi
		out=$(audit "$t" 2>&1) && { echo "SURVIVED $1"; fail=$((fail + 1)); return; }
		attrib "$1" "$(printf '%s\n' "$out" | head -1 | sed "s#$t#TMP#g")"
	}
	R=os_dep/linux/recv_linux.c
	neg "no RCU around the delivery" $R 's/\trcu_read_lock\(\);\n(\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);\n\tif \(mon && netif_running\(mon\)\) \{\n\t\tif \(!skb\))/$1/'
	neg "the netdev read without the accessor" $R 's/(\tmon = )rcu_dereference\((adapter_wdev_data\(padapter\)->pmon_ndev)\);(\n\tif \(mon && netif_running\(mon\)\) \{\n\t\tif \(!skb\))/$1READ_ONCE($2);$3/'
	neg "the netdev read twice" $R 's/(\tif \(mon && netif_running\()mon(\)\) \{\n\t\tif \(!skb\))/$1rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev)$2/'
	neg "delivered to a netdev that is down" $R 's/\tif \(mon && netif_running\(mon\)\) \{(\n\t\tif \(!skb\))/\tif (mon) {$1/'
	neg "RCU left before the delivery" $R 's/(\tif \(mon && netif_running\(mon\)\) \{\n\t\tif \(!skb\))/\trcu_read_unlock();\n$1/'
	neg "a frame that was not delivered is not freed" $R 's/\n\tif \(skb && drv_skb\)\n\t\trtw_skb_free\(skb\);\n\telse if \(skb\)\n\t\tdev_kfree_skb_any\(skb\);\n/\n/'
	neg "the driver's skb that was not delivered is freed behind the driver's statistics" $R 's/\n\tif \(skb && drv_skb\)\n\t\trtw_skb_free\(skb\);\n\telse if \(skb\)\n/\n\tif (skb)\n/'
	neg "the driver's skb is handed to the vif behind the driver's statistics" $R 's/\t\t\tif \(drv_skb\) \{\n\t\t\t\trc = rtw_netif_rx\(mon, skb\);\n\t\t\t\} else \{\n(\t\t\t\tskb->dev = mon;\n\t\t\t\trc = netif_rx\(skb\);\n)\t\t\t\}\n/$1/'
	neg "a vif's clone is handed over as the driver's skb" $R 's/\t\trtw_mon_vif_rx\(padapter, mon_skb, mon_len, false\);/\t\trtw_mon_vif_rx(padapter, mon_skb, mon_len, true);/'
	neg "the vif's frame is handed to the vif before the interface gets its frame" $R 's/(\tif \(!\(to & RTW_MON_FCSFAIL_IF\)\) \{\n.*?\n\t\}\n)\n(\t\/\*[^\n]*\*\/\n\tif \(\(to & RTW_MON_FCSFAIL_IF\) && \(to & RTW_MON_FCSFAIL_VIF\)\) \{\n\t\trtw_mon_vif_rx\(padapter, mon_skb, mon_len, false\);\n\t\tmon_skb = NULL;\n\t\}\n)/$2$1/s'
	neg "the delivery takes a clone of its own" $R 's/(\tif \(mon_skb\) \{\n)/\tif (!mon_skb \&\& (to \& RTW_MON_FCSFAIL_VIF))\n\t\tmon_skb = skb_clone(skb, GFP_ATOMIC);\n$1/'
	neg "the vif alone gets a clone of the skb" $R 's/\t\t\trtw_mon_vif_rx\(padapter, skb, len, true\);\n\t\telse\n\t\t\trtw_skb_free\(skb\);\n/\t\t\trtw_mon_vif_rx(padapter, skb_clone(skb, GFP_ATOMIC), len, false);\n\t\trtw_skb_free(skb);\n/'
	K=core/rtw_recv.c
	neg "the vif's copy allocated by the guess of the context" $K 's/copy = skb_copy_expand\(skb, rt_len, 0, GFP_ATOMIC\);/copy = skb_copy_expand(skb, rt_len, 0, in_interrupt() ? GFP_ATOMIC : GFP_KERNEL);/'
	neg "the vif's clone allocated by the guess of the context" $K 's/\*vif_skb = skb_clone\(skb, GFP_ATOMIC\);/*vif_skb = rtw_skb_clone(skb);/'
	neg "the clone without a radiotap header allocated by the guess of the context" $K 's/\tvif_skb = skb_clone\(pskb, GFP_ATOMIC\);/\tvif_skb = rtw_skb_clone(pskb);/'
	neg "the vif's clone taken inside an RCU section" $K 's/(\t\t\*vif_skb = skb_clone\(skb, GFP_ATOMIC\);\n)/\t\trcu_read_lock();\n$1\t\trcu_read_unlock();\n/'
	neg "the radiotap header allocates a second frame" $K 's/(\tptr = skb_push\(skb, rt_len\);\n)/\tskb = skb_copy(skb, GFP_ATOMIC);\n$1/'
	neg "the clone without a radiotap header taken after the skb was handed over" $K 's/(#else\n)\tif \(([^\n]*)\)\n\t\tvif_skb = skb_clone\(pskb, GFP_ATOMIC\);\n(.*?\tret = rtw_recv_monitor\(padapter, rframe, to, vif_skb\);\n)/$1$3\tif ($2)\n\t\tvif_skb = skb_clone(pskb, GFP_ATOMIC);\n/s'
	neg "recv_frame_monitor() allocates a second vif frame" $K 's/(\tret = rtw_recv_monitor\(padapter, rframe, to, vif_skb\);)/\tif (!vif_skb)\n\t\tvif_skb = skb_clone(pskb, GFP_ATOMIC);\n$1/'
	C=os_dep/linux/ioctl_cfg80211.c
	neg "vif deleted: unregistered before pmon_ndev is cleared" $C 's/\t\t\tRCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);\n(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\t\t\/\* wiphy mutex held.*?#endif\n)/$1\t\t\tRCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);\n/s'
	neg "wiphy freed: unregistered before pmon_ndev is cleared" $C 's/\t\tRCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);\n(#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(5, 12, 0\)\)\n\t\tif \(rtnl_held && dvobj->rtnl_holder_has_wiphy\).*?\t\t\tunregister_netdevice\(mon_ndev\);\n)/$1\t\tRCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);\n/s'
	neg "wiphy freed: the vif read, cleared and unregistered without RTNL" $C 's/\tif \(!rtnl_held\)\n\t\trtnl_lock\(\);\n//'
	neg "wiphy freed: the vif read before RTNL is taken" $C 's/(\tif \(!rtnl_held\)\n\t\trtnl_lock\(\);\n\tpwdev_priv->mon_vif_closed = true;\n)(\tmon_ndev = rtnl_dereference\(pwdev_priv->pmon_ndev\);\n)/$2$1/'
	neg "wiphy freed: RTNL taken by a thread that holds it" $C 's/\tif \(!rtnl_held\)\n(\t\trtnl_lock\(\);\n)/$1/'
	neg "wiphy freed: RTNL not released" $C 's/\tif \(!rtnl_held\)\n\t\trtnl_unlock\(\);\n//'
	neg "wiphy freed: the vif read with a constant for the lock" $C 's/mon_ndev = rtnl_dereference\(pwdev_priv->pmon_ndev\);/mon_ndev = rcu_dereference_protected(pwdev_priv->pmon_ndev, 1);/'
	neg "wiphy freed: the wiphy mutex taken as held on another thread's word" $C 's/if \(rtnl_held && dvobj->rtnl_holder_has_wiphy\)/if (dvobj->rtnl_holder_has_wiphy)/'
	neg "wiphy freed: the vif unregistered once more when the delete took it first" $C 's/\tif \(mon_ndev\) \{\n(\t\tRTW_INFO\("%s, unregister monitor interface\\n", __func__\);)/\t{\n$1/'
	neg "wiphy freed: the vif looked for before RTNL is taken, so one added after the look stays" $C 's/(\trtnl_held = !rtw_rtnl_lock_needed\(dvobj\);\n)(\tif \(!rtnl_held\)\n\t\trtnl_lock\(\);\n)/\tif (!rcu_access_pointer(pwdev_priv->pmon_ndev))\n\t\treturn;\n$1$2/'
	neg "wiphy freed: the interface is not closed to new vifs" $C 's/\tpwdev_priv->mon_vif_closed = true;\n//'
	neg "wiphy freed: the interface closed to new vifs before RTNL is taken" $C 's/(\tif \(!rtnl_held\)\n\t\trtnl_lock\(\);\n)(\tpwdev_priv->mon_vif_closed = true;\n)/$2$1/'
	neg "wiphy freed: the interface closed to new vifs after the vif was looked for" $C 's/(\tpwdev_priv->mon_vif_closed = true;\n)(\tmon_ndev = rtnl_dereference\(pwdev_priv->pmon_ndev\);\n)/$2$1/'
	neg "wiphy freed: the interface closed to new vifs only after RTNL was released" $C 's/\tpwdev_priv->mon_vif_closed = true;\n//; s/(\tif \(!rtnl_held\)\n\t\trtnl_unlock\(\);\n)/$1\tpwdev_priv->mon_vif_closed = true;\n/'
	neg "a vif is added to an interface that is being unregistered" $C 's/\tif \(pwdev_priv->mon_vif_closed\) \{\n[^\n]*\n(?:[^\n]*\n)?\t\tret = -ENODEV;\n\t\tgoto out;\n\t\}\n\n//'
	neg "the add asks whether the interface is closed after it allocated the netdev" $C 's/(\tif \(pwdev_priv->mon_vif_closed\) \{\n[^\n]*\n(?:[^\n]*\n)?\t\tret = -ENODEV;\n\t\tgoto out;\n\t\}\n\n)(.*?)(\tmon_ndev->type = ARPHRD_IEEE80211_RADIOTAP;\n)/$2$1$3/s'
	neg "the add asks whether the interface is closed after it registered the vif" $C 's/(\tif \(pwdev_priv->mon_vif_closed\) \{\n[^\n]*\n(?:[^\n]*\n)?\t\tret = -ENODEV;\n\t\tgoto out;\n\t\}\n\n)(.*?)(\trcu_assign_pointer\(pwdev_priv->pmon_ndev, mon_ndev\);\n)/$2$1$3/s'
	neg "the add refused as busy, which a caller retries" $C 's/(\tif \(pwdev_priv->mon_vif_closed\) \{\n[^\n]*\n(?:[^\n]*\n)?\t\tret = )-ENODEV;/$1-EBUSY;/'
	neg "the add does not say that it relies on RTNL" $C 's/\tASSERT_RTNL\(\);\n\n//'
	neg "an interface that is registered again stays closed to vifs" $C 's/\tpwdev_priv->mon_vif_closed = false;\n//'
	neg "the interface is opened to vifs again by the delete of a vif" $C 's/(\t\t\tpwdev_priv->ifname_mon\[0\] = .\\0.;\n\t\t\t\/\* its monitor flags go with it \*\/\n)/$1\t\t\tpwdev_priv->mon_vif_closed = false;\n/'
	neg "mon_vif_closed is not a flag of the interface" os_dep/linux/ioctl_cfg80211.h 's/\tbool mon_vif_closed;\n//'
	neg "the interface is opened to vifs again from another file" os_dep/linux/os_intfs.c 's/(\nstatic int netdev_close\(struct net_device \*pnetdev\)\n\{\n)/$1\tadapter_wdev_data((_adapter *)rtw_netdev_priv(pnetdev))->mon_vif_closed = false;\n/'
	neg "vif deleted: pmon_ndev never cleared" $C 's/\t\t\tRCU_INIT_POINTER\(pwdev_priv->pmon_ndev, NULL\);\n//'
	neg "the vif published with a plain store" $C 's/rcu_assign_pointer\(pwdev_priv->pmon_ndev, mon_ndev\);/pwdev_priv->pmon_ndev = mon_ndev;/'
	neg "the vif compared with a plain read" $C 's/if \(ndev == rcu_access_pointer\(pwdev_priv->pmon_ndev\)\) \{/if (ndev == pwdev_priv->pmon_ndev) {/'
	neg "pmon_ndev not declared __rcu" os_dep/linux/ioctl_cfg80211.h 's/struct net_device __rcu \*pmon_ndev;/struct net_device *pmon_ndev;/'
	neg "the vif brought up beside a station says nothing" $C 's/\tif \(!MLME_IS_MONITOR\(padapter\)\)\n\t\trtw_mon_vif_say\(ndev, padapter, false\);\n\n//'
	neg "the vif brought up says it whatever the interface's mode" $C 's/\tif \(!MLME_IS_MONITOR\(padapter\)\)\n(\t\trtw_mon_vif_say\(ndev, padapter, false\);\n)/$1/'
	neg "a vif that is down is spoken for" $C 's/\tif \(mon && netif_running\(mon\)\)\n(\t\trtw_mon_vif_say\(mon, padapter, monitor\);)/\tif (mon)\n$1/'
	neg "the vif followed without RCU for the notice" $C 's/\trcu_read_lock\(\);\n(\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);\n\tif \(mon && netif_running\(mon\)\)\n)/$1/'
	neg "the notices are not rate-limited" $C 's/if \(rtw_drv_log_level < _DRV_ALWAYS_ \|\| !__ratelimit\(&rs\)\)/if (rtw_drv_log_level < _DRV_ALWAYS_)/'
	neg "the interface coming back to monitor mode says nothing" $C 's/\tcase RTW_MON_VIF_RX_ALL:\n\t\tRTW_PRINT\(NDEV_FMT" receives every frame: "NDEV_FMT" is in monitor mode\\n",\n\t\t\t  NDEV_ARG\(mon\), NDEV_ARG\(padapter->pnetdev\)\);\n\t\tbreak;\n//'
	neg "a vif beside a station is said to transmit only" $C 's/\tcase RTW_MON_VIF_RX_STA:\n\t\tRTW_PRINT\(NDEV_FMT" receives beside the station "NDEV_FMT\n[^\n]*\n[^\n]*\n\t\tbreak;\n//'
	neg "a vif beside a station is said to receive every frame" $C 's/(\tcase RTW_MON_VIF_RX_ALL:\n)(\t\tRTW_PRINT\(NDEV_FMT" receives every frame: ")/$1\tcase RTW_MON_VIF_RX_STA:\n$2/; s/\tcase RTW_MON_VIF_RX_STA:\n(\t\tRTW_PRINT\(NDEV_FMT" receives beside the station ")/\tcase 99:\n$1/'
	neg "the notice goes by monitor mode alone: a vif beside an AP is said to receive" $C 's/\tswitch \(rtw_mon_vif_rx_of\(receives, MLME_IS_STA\(padapter\)\)\) \{/\tswitch (rtw_mon_vif_rx_of(receives, true)) {/'
	neg "the vif is told only when monitor mode is entered or left: a station that becomes an AP silences it unsaid" core/rtw_ioctl_set.c 's/if \(rtw_mon_vif_rx_of\(was_monitor, was_sta\) != rtw_mon_vif_rx_of\(is_monitor, is_sta\)\)/if (was_monitor != is_monitor)/'
	neg "the old mode is read for a station after it was cleared" core/rtw_ioctl_set.c 's/(\t\twas_sta = check_fwstate\(pmlmepriv, WIFI_STATION_STATE\);\n)(\t\twas_monitor = check_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);\n\t\t_clr_fwstate_\(pmlmepriv, ~WIFI_NULL_STATE\);\n)/$2$1/'
	neg "the new mode is read for a station after the lock was released" core/rtw_ioctl_set.c 's/(\t\tis_sta = check_fwstate\(pmlmepriv, WIFI_STATION_STATE\);\n)(\n\t\t_exit_critical_bh\(&pmlmepriv->lock, &irqL\);\n)/$2$1/'
	neg "a request on the vif opens and retypes the interface" $C 's/\tif \(ndev == rcu_access_pointer\(adapter_wdev_data\(padapter\)->pmon_ndev\)\) \{\n\t\tif \(type != NL80211_IFTYPE_MONITOR\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\} else \{\n[^\n]*\n[^\n]*\n\t\t\}\n\t\tgoto exit;\n\t\}\n//'
	neg "the vif takes any type" $C 's/(\tif \(ndev == rcu_access_pointer\(adapter_wdev_data\(padapter\)->pmon_ndev\)\) \{\n)\t\tif \(type != NL80211_IFTYPE_MONITOR\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\} else \{\n/$1\t\t{\n/'
	neg "a request on the vif is answered after the interface was opened" $C 's/(\tif \(ndev == rcu_access_pointer\(adapter_wdev_data\(padapter\)->pmon_ndev\)\) \{\n\t\tif \(type != NL80211_IFTYPE_MONITOR\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\} else \{\n[^\n]*\n[^\n]*\n\t\t\}\n\t\tgoto exit;\n\t\}\n)(.*?netdev_open\(ndev\) != 0\) \{\n.*?\n\t\}\n)/$2$1/s'
	neg "the vif is known by the pointer that the unregister of the interface clears first" $C 's/\treturn ndev->netdev_ops == &rtw_cfg80211_monitor_if_ops;/\treturn ndev == rcu_access_pointer(adapter_wdev_data((_adapter *)rtw_netdev_priv(ndev))->pmon_ndev);/'
	neg "the vif is known by not being the adapter's own netdev, a test that leans on the order of the teardown" $C 's/\treturn ndev->netdev_ops == &rtw_cfg80211_monitor_if_ops;/\treturn ndev != ((_adapter *)rtw_netdev_priv(ndev))->pnetdev;/'
	neg "another netdev is given the vif's operations" $C 's/(\tmon_ndev->netdev_ops = &rtw_cfg80211_monitor_if_ops;\n)/$1\tpadapter->pnetdev->netdev_ops = &rtw_cfg80211_monitor_if_ops;\n/'
	neg "a power save request on the vif sets the interface's" $C 's/\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn -EOPNOTSUPP;\n\n(\tRTW_INFO\(FUNC_NDEV_FMT" enabled:%u)/$1/'
	neg "a power save request on the vif is called a bad argument" $C 's/(\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn )-EOPNOTSUPP(;\n\n\tRTW_INFO\(FUNC_NDEV_FMT" enabled:%u)/$1-EINVAL$2/'
	neg "the interface's power save is set before the vif is asked about" $C 's/(\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn -EOPNOTSUPP;\n\n)(\tRTW_INFO\(FUNC_NDEV_FMT" enabled:%u[^\n]*\n[^\n]*\n\n)(\trtw_wdev_priv->power_mgmt = enabled;\n)/$3$1$2/'
	neg "a remain-on-channel request on the vif takes the interface off its channel" $C 's/\tif \(wdev_to_ndev\(wdev\) && rtw_cfg80211_ndev_is_mon_vif\(wdev_to_ndev\(wdev\)\)\) \{\n\t\terr = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n(\tpwdev_priv = adapter_wdev_data\(padapter\);\n\tpwdinfo = &padapter->wdinfo;\n\tpcfg80211_wdinfo = &padapter->cfg80211_wdinfo;\n#ifdef CONFIG_CONCURRENT_MODE)/$1/'
	neg "a remain-on-channel request on the vif aborts the interface's scan before it is refused" $C 's/(\tif \(wdev_to_ndev\(wdev\) && rtw_cfg80211_ndev_is_mon_vif\(wdev_to_ndev\(wdev\)\)\) \{\n\t\terr = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n\tpwdev_priv = adapter_wdev_data\(padapter\);\n\tpwdinfo = &padapter->wdinfo;\n\tpcfg80211_wdinfo = &padapter->cfg80211_wdinfo;\n#ifdef CONFIG_CONCURRENT_MODE)/\trtw_scan_abort(padapter);\n$1/'
	neg "a remain-on-channel request on the vif is not answered: the function goes on" $C 's/(\tif \(wdev_to_ndev\(wdev\) && rtw_cfg80211_ndev_is_mon_vif\(wdev_to_ndev\(wdev\)\)\) \{\n)\t\terr = -EOPNOTSUPP;\n\t\tgoto exit;\n(\t\}\n\n\tpwdev_priv = adapter_wdev_data\(padapter\);\n\tpwdinfo = &padapter->wdinfo;\n\tpcfg80211_wdinfo = &padapter->cfg80211_wdinfo;\n#ifdef CONFIG_CONCURRENT_MODE)/$1$2/'
	neg "a cancel on the vif cancels the interface's remain-on-channel" $C 's/\tif \(wdev_to_ndev\(wdev\) && rtw_cfg80211_ndev_is_mon_vif\(wdev_to_ndev\(wdev\)\)\) \{\n\t\terr = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n(\tpwdev_priv = adapter_wdev_data\(padapter\);\n\tpwdinfo = &padapter->wdinfo;\n\tpcfg80211_wdinfo = &padapter->cfg80211_wdinfo;\n\n\tRTW_INFO\(FUNC_ADPT_FMT"%s cookie)/$1/'
	neg "an authentication result on the vif reaches the interface" $C 's/\tif \(rtw_cfg80211_ndev_is_mon_vif\(dev\)\)\n\t\treturn -EOPNOTSUPP;\n\n(\tRTW_INFO\(FUNC_NDEV_FMT"\\n", FUNC_NDEV_ARG\(dev\)\);\n\n\t_rtw_memset\(&p, 0, sizeof\(p\)\);)/$1/'
	neg "an authentication result on the vif is handed on before the vif is asked about" $C 's/(\tif \(rtw_cfg80211_ndev_is_mon_vif\(dev\)\)\n\t\treturn -EOPNOTSUPP;\n\n)(\tRTW_INFO\(FUNC_NDEV_FMT"\\n", FUNC_NDEV_ARG\(dev\)\);\n\n\t_rtw_memset\(&p, 0, sizeof\(p\)\);)/\trtw_cfg80211_external_auth_status(wiphy, dev, NULL);\n$1$2/'
	neg "an authentication result on the vif is refused by the line after the test, not by its body" $C 's/(\tif \(rtw_cfg80211_ndev_is_mon_vif\(dev\)\)\n)(\t\treturn -EOPNOTSUPP;\n)/$1\t\tRTW_INFO("vif");\n$2/'
	neg "an authentication result on the vif is refused when it is not the vif" $C 's/\tif \(rtw_cfg80211_ndev_is_mon_vif\(dev\)\)\n\t\treturn -EOPNOTSUPP;/\tif (!rtw_cfg80211_ndev_is_mon_vif(dev))\n\t\treturn -EOPNOTSUPP;/'
	neg "the interface's keys are reported as the vif's" $C 's/\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn -ENOENT;\n\n(\tif \(keyid >= WEP_KEYS\n)/$1/'
	neg "the station the interface is linked to is reported as the vif's" $C 's/\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn -ENOENT;\n\n(\tsinfo->filled = 0;\n\n\tif \(!mac\) \{)/$1/'
	neg "the interface's stations are listed as the vif's" $C 's/\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn -ENOENT;\n\n(\tif \(DBG_DUMP_STATION\)\n\t\tRTW_INFO\(FUNC_NDEV_FMT"\\n", FUNC_NDEV_ARG\(ndev\)\);\n\n\tif \(check_fwstate\(pmlmepriv, WIFI_STATION_STATE\)\) \{)/$1/'
	neg "the list of the vif's stations fails where it should end" $C 's/(\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn )-ENOENT(;\n\n\tif \(DBG_DUMP_STATION\))/$1-EOPNOTSUPP$2/'
	neg "the caller's station info is written before the vif is asked about" $C 's/(\tif \(rtw_cfg80211_ndev_is_mon_vif\(ndev\)\)\n\t\treturn -ENOENT;\n\n)(\tsinfo->filled = 0;\n\n)(\tif \(!mac\) \{)/$2$1$3/'
	neg "an op is added to the driver with no verdict for a call on the vif" $C 's/(\t\.scan = cfg80211_rtw_scan,\n)/$1\t.set_cqm_rssi_config = cfg80211_rtw_set_cqm_rssi_config,\n/'
	neg "a verdict is kept for an op the driver no longer has" $C 's/\t\.flush_pmksa = cfg80211_rtw_flush_pmksa,\n//'
	neg "a scan request on the vif is kept in the interface's scan state" $C 's/\t\tif \(wdev != padapter->rtw_wdev\) \{\n\t\t\tret = -EOPNOTSUPP;\n\t\t\tgoto exit;\n\t\t\}\n//'
	neg "the frame registrations of the vif become the interface's" $C 's/\tif \(wdev != adapter->rtw_wdev\)\n\t\tgoto exit;\n//'
	neg "a request to set the vif's address is answered with success and ignored" $C 's/\treturn eth_mac_addr\(ndev, addr\);/\treturn 0;/'
	neg "the driver sets the EXT_KEY_ID extended feature" $C 's/(\twiphy->flags \|= WIPHY_FLAG_NETNS_OK;\n)/$1\twiphy_ext_feature_set(wiphy, NL80211_EXT_FEATURE_EXT_KEY_ID);\n/'
	S=core/rtw_ioctl_set.c
	neg "the interface leaving monitor mode is not told to the vif" $S 's/\t\tif \(rtw_mon_vif_rx_of\(was_monitor, was_sta\) != rtw_mon_vif_rx_of\(is_monitor, is_sta\)\)\n\t\t\trtw_cfg80211_mon_vif_primary_mode\(padapter, is_monitor\);\n//'
	neg "the vif is told on every change of the mode" $S 's/\t\tif \(rtw_mon_vif_rx_of\(was_monitor, was_sta\) != rtw_mon_vif_rx_of\(is_monitor, is_sta\)\)\n(\t\t\trtw_cfg80211_mon_vif_primary_mode\(padapter, is_monitor\);\n)/$1/'
	neg "the vif is told under the mlme lock" $S 's/(\t\t_exit_critical_bh\(&pmlmepriv->lock, &irqL\);\n\n)(#ifdef CONFIG_IOCTL_CFG80211\n.*?#endif\n)/$2$1/s'
	neg "the old mode read after it was cleared" $S 's/(\t\twas_monitor = check_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);\n)(\t\t_clr_fwstate_\(pmlmepriv, ~WIFI_NULL_STATE\);\n)/$2$1/'
	neg "the new mode read before it is set" $S 's/\n\t\tis_monitor = check_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);\n//; s/(\t\t_clr_fwstate_\(pmlmepriv, ~WIFI_NULL_STATE\);\n)/$1\t\tis_monitor = check_fwstate(pmlmepriv, WIFI_MONITOR_STATE);\n/'
	neg "the netdev is written without an RCU accessor, by a statement that starts with a dereference" os_dep/linux/recv_linux.c 's/\z/\nstatic void elsewhere(_adapter *padapter)\n{\n\t*&adapter_wdev_data(padapter)->pmon_ndev = NULL;\n}\n/'
	echo "mon-vif-rx-audit: $((total - fail)) of $total negative tests fail the audit"
	if [ -n "${SELFTEST_WRITE:-}" ]; then
		mv "$here/selftest.expected.new" "$here/selftest.expected"
		return 0
	fi
	[ "$fail" -eq 0 ]
}

# --kernel <net/wireless>: the claims of the "cfg80211" verdicts of VIF_OPS and of rule 14 that the
# kernel's source can confirm, for a kernel the module is built for (the verdicts were read in 6.1):
# the key commands are stopped for a monitor interface by nl80211_key_allowed() with -EINVAL and
# every key command calls it before it calls the driver, and the EXT_KEY_ID test rule 14 is about
# is where it was read. Not run by make check, which has no kernel tree.
kernel_check() {
	nl=$1/nl80211.c
	[ -f "$nl" ] || { echo "mon-vif-rx-audit: no nl80211.c in $1" >&2; return 2; }
	ok=0
	awk '/^static int nl80211_key_allowed\(/ { p = 1; next }
	     p && /case NL80211_IFTYPE_MONITOR:/ { m = 1 }
	     p && m && /return -EINVAL;/ { r = 1 }
	     p && /^}/ { exit }
	     END { exit !r }' "$nl" || { echo "nl80211.c: nl80211_key_allowed() no longer answers a monitor interface with -EINVAL: the key verdicts (add_key, del_key, set_default_key, set_default_mgmt_key) need a new reading"; ok=1; }
	n=$(grep -c 'nl80211_key_allowed(wdev)' "$nl")
	[ "$n" -ge 4 ] || { echo "nl80211.c: nl80211_key_allowed() is called $n times, fewer than the key commands (new, get, set, del): the key verdicts need a new reading"; ok=1; }
	grep -q 'NL80211_EXT_FEATURE_EXT_KEY_ID' "$nl" || { echo "nl80211.c: no EXT_KEY_ID test: rule 14 was written about one"; ok=1; }
	[ "$ok" -eq 0 ] && echo "mon-vif-rx-audit: the key verdicts and rule 14 stand on this kernel's nl80211.c"
	return $ok
}

case ${1:-} in
--selftest) selftest ;;
--kernel) kernel_check "${2:?--kernel needs the net/wireless directory}" ;;
*) audit "${ROOT:-$here/../..}" && echo "mon-vif-rx-audit: the accessors, the reader, the hand-over, both teardown paths, the closed interface, the ops answered for the vif and the notices hold" ;;
esac
