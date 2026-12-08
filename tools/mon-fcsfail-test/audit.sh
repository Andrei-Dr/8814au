#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when one of the places that decide about frames with an FCS error in
# monitor mode stops using the rules of include/rtw_mon_flags.h (main.c tests
# the rules themselves):
#   1. recvbuf2recvframe() still lets the aggregate parser hand error frames
#      on in monitor mode: the radiotap code must see them (it keeps the
#      signal of an A-MPDU's first MPDU for the rest), and an interface that
#      asked must get them;
#   2. rtw_recv_monitor() asks rtw_mon_fcs_wanted() for the interface and for
#      the vif, each with its own flag, the flags read once; a frame the
#      interface did not ask for is counted as rx_skip_crc_err and freed, not
#      handed to the stack;
#   3. fill_radiotap_hdr() flags a frame with an FCS error as BADFCS whenever
#      it is delivered;
#   4. the flags come from cfg80211: both requests that can carry them read
#      them the way the kernel version passes them, and
#      rtw_cfg80211_mon_fcsfail() is called for the interface after its mode
#      is set and before the receive filters follow, for the vif when it is
#      added and when a request names it, and with "no monitor interface"
#      when the vif goes;
#   5. nothing else writes the flags.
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
	usb=$root/hal/rtl8814a/usb/usb_ops_linux.c
	recv=$root/os_dep/linux/recv_linux.c
	core=$root/core/rtw_recv.c
	cfg=$root/os_dep/linux/ioctl_cfg80211.c

	# 1. the parser's switches
	awk '/^int recvbuf2recvframe\(/ { p = 1 }
	     p && /monitor = MLME_IS_MONITOR\(padapter\) \? 1 : 0;/ { m = NR }
	     p && /rtl8814a_rx_agg_init\(&agg, pbuf, transfer_len, fcs_len, monitor,$/ { i = NR }
	     p && /^\t\tmonitor \|\| padapter->registrypriv\.mp_mode != 0\);$/ { c = NR }
	     p && /^}/ { exit }
	     END { exit !(m && i == m + 1 && c == i + 1) }' "$usb" || {
		echo "usb_ops_linux.c: recvbuf2recvframe() must let the parser hand error frames on in monitor mode"
		bad=1
	}

	# 2. per interface
	awk '/^int rtw_recv_monitor\(/ { p = 1 }
	     p && /bad_fcs = pattrib->crc_err;/ { b = NR }
	     p && /fcsfail = READ_ONCE\(precvpriv->mon_fcsfail\);/ { f = NR; nf++ }
	     p && /mon_vif = rtw_mon_vif_up\(padapter\) && rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\);/ { v = NR }
	     p && /if \(!rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs\)\) \{$/ { i = NR }
	     p && /rtw_rx_drop\(precvpriv, RTW_RX_SKIP_CRC_ERR\);/ { d = NR }
	     p && /rtw_skb_free\(skb\);/ { k = NR }
	     p && /\} else if \(rtw_netif_rx\(padapter->pnetdev, skb\) == NET_RX_SUCCESS\) \{$/ { r = NR }
	     p && /rtw_netif_rx\(padapter->pnetdev, skb\)/ { nr++ }
	     p && /^}/ { exit }
	     END { exit !(b && f > b && nf == 1 && v > f && i > v && d > i && k == d + 1 && r == k + 1 && nr == 1) }' "$recv" || {
		echo "recv_linux.c: rtw_recv_monitor() must give a frame with an FCS error only to the interface and the vif that asked, and count and free the one the interface did not ask for"
		bad=1
	}

	# 3. the radiotap flag
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\tif \(pattrib->crc_err\)$/ { c = NR }
	     p && /^\t\trtap\.flags \|= IEEE80211_RADIOTAP_F_BADFCS;$/ { s = NR }
	     p && /^}/ { exit }
	     END { exit !(c && s == c + 1) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must flag a frame with an FCS error as BADFCS"
		bad=1
	}

	# 4. the flags of a request, in both places that can carry them
	n=$(awk '/^#if \(LINUX_VERSION_CODE >= KERNEL_VERSION\(4, 12, 0\)\)$/ { a = NR }
	     a && NR == a + 1 && /^\tif \(params && \(params->flags & MONITOR_FLAG_CHANGED\)\) \{$/ { b = NR }
	     b && NR == b + 1 && /^\t\tmntr_given = true;$/ { c = NR }
	     c && NR == c + 1 && /^\t\tmntr = params->flags;$/ { d = NR }
	     d && NR == d + 2 && /^#else$/ { e = NR }
	     e && NR == e + 1 && /^\tif \(flags\) \{$/ { f = NR }
	     f && NR == f + 2 && /^\t\tmntr = \*flags;$/ { n++; a = b = c = d = e = f = 0 }
	     END { print n + 0 }' "$cfg")
	[ "$n" = 2 ] || {
		echo "ioctl_cfg80211.c: the change and the add of an interface must each read the monitor flags of the request ($n of 2)"
		bad=1
	}
	awk '/^static void rtw_cfg80211_mon_fcsfail\(/ { p = 1 }
	     p && /if \(rtw_mon_fcsfail_next\(cur & who, monitor, was_monitor, given, mntr & MONITOR_FLAG_FCSFAIL\)\)$/ { r = NR }
	     p && /^\t\tnext \|= who;$/ { s = NR }
	     p && /WRITE_ONCE\(precvpriv->mon_fcsfail, next\);/ { w = NR }
	     p && /^}/ { exit }
	     END { exit !(r && s == r + 1 && w > s) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_mon_fcsfail() must apply rtw_mon_fcsfail_next() to the interface it is called for"
		bad=1
	}
	awk '/^static int cfg80211_rtw_change_iface\(/ { p = 1 }
	     p && /rtw_cfg80211_mon_fcsfail\(padapter, RTW_MON_FCSFAIL_VIF, true, true, mntr_given, mntr\);/ { v = NR }
	     p && /if \(rtw_set_802_11_infrastructure_mode\(padapter, networkType, 0\) == _FALSE\) \{/ { m = NR }
	     p && /rtw_cfg80211_mon_fcsfail\(padapter, RTW_MON_FCSFAIL_IF, type == NL80211_IFTYPE_MONITOR,$/ { i = NR }
	     p && i && NR == i + 1 && /^\t\t\t\t old_type == NL80211_IFTYPE_MONITOR, mntr_given, mntr\);$/ { j = NR }
	     p && /rtw_setopmode_cmd\(padapter, networkType, RTW_CMDF_WAIT_ACK\);/ { o = NR }
	     p && /netdev_open\(ndev\)/ && !n { n = NR }
	     p && /^}/ { exit }
	     END { exit !(v && v < n && m > n && i > m && j && o > j) }' "$cfg" || {
		echo "ioctl_cfg80211.c: cfg80211_rtw_change_iface() must set the flag of the vif for a request on the vif, and of the interface between its new mode and its receive filters"
		bad=1
	}
	n=$(grep -c 'rtw_cfg80211_mon_fcsfail(padapter, RTW_MON_FCSFAIL_VIF, true, false, mntr_given, mntr);' "$cfg")
	m=$(grep -c 'rtw_cfg80211_mon_fcsfail(adapter, RTW_MON_FCSFAIL_VIF, false, true, false, 0);' "$cfg")
	a=$(grep -c 'rtw_cfg80211_mon_fcsfail(' "$cfg")
	[ "$n" = 1 ] && [ "$m" = 2 ] && [ "$a" = 6 ] || {
		echo "ioctl_cfg80211.c: the vif's flag must be set when it is added (once: $n), cleared where it goes (twice: $m), and set nowhere else (6 uses of the function: $a)"
		bad=1
	}

	# 5. one writer, the two readers of the receive path
	n=$(grep -rhE 'mon_fcsfail\b' "$root/core" "$root/os_dep" "$root/hal/rtl8814a" 2>/dev/null | grep -Ev '^[[:space:]]*(/\*|\*)' |
		grep -Evc 'fcsfail = READ_ONCE\(precvpriv->mon_fcsfail\);|WRITE_ONCE\(precvpriv->mon_fcsfail, next\);|u8 cur = precvpriv->mon_fcsfail;|rtw_cfg80211_mon_fcsfail\(')
	[ "$n" = 0 ] || {
		echo "the flags (recv_priv.mon_fcsfail) are used in $n place(s) the audit does not know"
		bad=1
	}
	return $bad
}

selftest() {
	t=$(mktemp -d) || exit 2
	trap 'rm -rf "$t"' EXIT
	fail=0 total=0
	src=$here/../..
	files="hal/rtl8814a/usb/usb_ops_linux.c os_dep/linux/recv_linux.c core/rtw_recv.c os_dep/linux/ioctl_cfg80211.c"
	neg() { # neg <name> <file> <perl substitution>: the audit must fail on the changed tree
		total=$((total + 1))
		rm -rf "$t/hal" "$t/os_dep" "$t/core"
		for f in $files; do mkdir -p "$t/$(dirname "$f")" && cp "$src/$f" "$t/$f" || exit 2; done
		perl -0pi -e "$3" "$t/$2"
		if cmp -s "$src/$2" "$t/$2"; then
			echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
		fi
		if audit "$t" >/dev/null 2>&1; then echo "SURVIVED $1"; fail=$((fail + 1)); fi
	}
	U=hal/rtl8814a/usb/usb_ops_linux.c
	neg "the parser keeps error frames from monitor mode" $U 's/\t\tmonitor \|\| padapter->registrypriv\.mp_mode != 0\);/\t\tpadapter->registrypriv.mp_mode != 0);/'
	neg "the parser hands error frames on by the flags, before the radiotap code" $U 's/\t\tmonitor \|\| padapter->registrypriv\.mp_mode != 0\);/\t\t(monitor \&\& READ_ONCE(precvpriv->mon_fcsfail)) || padapter->registrypriv.mp_mode != 0);/'
	R=os_dep/linux/recv_linux.c
	neg "the interface gets FCS-error frames only the vif asked for" $R 's/\tif \(!rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs\)\) \{\n.*?\n\t\} else if \(rtw_netif_rx/\tif (rtw_netif_rx/s'
	neg "the vif gets FCS-error frames only the interface asked for" $R 's/ && rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\);/;/'
	neg "the vif is asked with the interface's flag" $R 's/rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\)/rtw_mon_fcs_wanted(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs)/'
	neg "the interface is asked with the vif's flag" $R 's/if \(!rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs\)\) \{/if (!rtw_mon_fcs_wanted(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs)) {/'
	neg "a frame the interface did not ask for is not counted" $R 's/\t\trtw_rx_drop\(precvpriv, RTW_RX_SKIP_CRC_ERR\);\n(\t\trtw_skb_free\(skb\);)/$1/'
	neg "a frame the interface did not ask for is leaked" $R 's/(\t\trtw_rx_drop\(precvpriv, RTW_RX_SKIP_CRC_ERR\);\n)\t\trtw_skb_free\(skb\);\n/$1/'
	neg "the flags are read twice for one frame" $R 's/rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\);/rtw_mon_fcs_wanted(READ_ONCE(precvpriv->mon_fcsfail), RTW_MON_FCSFAIL_VIF, bad_fcs);/'
	K=core/rtw_recv.c
	neg "a delivered FCS-error frame is not flagged BADFCS" $K 's/\tif \(pattrib->crc_err\)\n\t\trtap\.flags \|= IEEE80211_RADIOTAP_F_BADFCS;\n//'
	C=os_dep/linux/ioctl_cfg80211.c
	neg "flags are taken as given when the request carries none" $C 's/if \(params && \(params->flags & MONITOR_FLAG_CHANGED\)\) \{/if (params) {/'
	neg "the rule is given another flag" $C 's/mntr & MONITOR_FLAG_FCSFAIL\)\)/mntr \& MONITOR_FLAG_PLCPFAIL))/'
	neg "the flag of the interface is never set" $C 's/\n\t\/\* before the receive filters of the new mode are set \*\/\n\trtw_cfg80211_mon_fcsfail\(padapter, RTW_MON_FCSFAIL_IF, type == NL80211_IFTYPE_MONITOR,\n\t\t\t\t old_type == NL80211_IFTYPE_MONITOR, mntr_given, mntr\);\n//'
	neg "the interface keeps the flag when it leaves monitor mode" $C 's/RTW_MON_FCSFAIL_IF, type == NL80211_IFTYPE_MONITOR,/RTW_MON_FCSFAIL_IF, true,/'
	neg "the flag of the interface is set after the receive filters" $C 's/(\n\t\/\* before the receive filters of the new mode are set \*\/\n\trtw_cfg80211_mon_fcsfail\(padapter, RTW_MON_FCSFAIL_IF, type == NL80211_IFTYPE_MONITOR,\n\t\t\t\t old_type == NL80211_IFTYPE_MONITOR, mntr_given, mntr\);\n)(\n\trtw_setopmode_cmd\(padapter, networkType, RTW_CMDF_WAIT_ACK\);\n)/$2$1/'
	neg "a request on the vif sets the interface's flag" $C 's/rtw_cfg80211_mon_fcsfail\(padapter, RTW_MON_FCSFAIL_VIF, true, true, mntr_given, mntr\);/rtw_cfg80211_mon_fcsfail(padapter, RTW_MON_FCSFAIL_IF, true, true, mntr_given, mntr);/'
	neg "a new vif gets no flags" $C 's/\t\t\t\/\* a new vif: the flags it is given, or none \*\/\n\t\t\trtw_cfg80211_mon_fcsfail\(padapter, RTW_MON_FCSFAIL_VIF, true, false, mntr_given, mntr\);\n//'
	neg "a new vif inherits the flag of the one before" $C 's/RTW_MON_FCSFAIL_VIF, true, false, mntr_given, mntr\);/RTW_MON_FCSFAIL_VIF, true, true, mntr_given, mntr);/'
	neg "a deleted vif leaves its flag" $C 's/\t\t\t\/\* its monitor flags go with it \*\/\n\t\t\trtw_cfg80211_mon_fcsfail\(adapter, RTW_MON_FCSFAIL_VIF, false, true, false, 0\);\n//'
	neg "the flags are written without the rule" $C 's/(\t\tnext \|= who;\n\tWRITE_ONCE\(precvpriv->mon_fcsfail, next\);\n)/$1\tprecvpriv->mon_fcsfail |= who;\n/'
	echo "mon-fcsfail-test: $((total - fail)) of $total negative tests fail the audit"
	[ "$fail" -eq 0 ]
}

case ${1:-} in
--selftest) selftest ;;
*) audit "${ROOT:-$here/../..}" && echo "mon-fcsfail-test: the receive path, the radiotap flag and the cfg80211 requests use the rules" ;;
esac
