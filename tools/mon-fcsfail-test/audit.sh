#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when one of the places that decide about frames with an FCS error in
# monitor mode stops using the rules of include/rtw_mon_flags.h (main.c tests
# the rules themselves):
#   1. recvbuf2recvframe() still lets the aggregate parser hand error frames
#      on in monitor mode: an interface that asked must get the ones the MAC
#      hands up;
#   2. rtw_mon_rx_to() asks rtw_mon_fcs_wanted() for the interface and for a
#      vif that is up, each with its own flag, the flags read once; the
#      monitor path asks it once for each frame, and the radiotap header and
#      rtw_recv_monitor() go by that answer, which reads no flag of its own:
#      a frame the interface does not take is counted as rx_skip_crc_err and
#      not handed to the interface (freed, or given to the vif where the vif
#      alone takes it); one with an FCS error a vif that is up does not take
#      is counted in the vif's own statistics (rx_crc_errors and rx_errors,
#      rtw_mon_vif_crc_err());
#   3. fill_radiotap_hdr() flags a frame with an FCS error as BADFCS whenever
#      it is delivered;
#   4. the flags come from cfg80211: both requests that can carry them read
#      them the way the kernel version passes them, and
#      rtw_cfg80211_mon_fcsfail() is called for the interface after its mode
#      is set and before the receive filters follow, for the vif when it is
#      added and when a request names it, and with "no monitor interface"
#      when the vif goes;
#      A mode set through the legacy wext ioctl (rtw_wx_set_mode(), in a
#      build with CONFIG_RTW_LEGACY_IOCTL) carries no monitor flags: it
#      applies the rule of a request without flags to the interface's flag,
#      with the mode before and after, between the new mode and its receive
#      filters (rtw_wx_mon_fcsfail());
#   5. nothing else writes the flags;
#   6. the MAC is asked for frames with an FCS error (RCR_ACRC32) by the rule
#      rtw_mon_accept_crc_err() and nowhere else: rtw_hal_mon_want_crc_err()
#      applies it to every interface with that interface's mode, its flags
#      and its interfaces that are up; the monitor receive filter takes the
#      bit only from it (hw_var_set_monitor(), which still asks for
#      ICV-error frames), and rtw_hal_mon_crc_err_update() adds or clears the
#      bit only while the monitor filter is the one in the MAC, so that the
#      filter saved for a station or an AP never holds it;
#   7. a change of the vif's flag, a new vif and a deleted vif ask the
#      command thread for that update by a request it collects
#      (rtw_cmd_request(): no allocation, so it cannot be lost); the
#      adapter's own interface gets it from the mode set that follows its
#      request;
#   8. an interface that is down takes no frames, so its flag asks the MAC
#      for none: "up" is the kernel's state of the netdev
#      (rtw_os_mon_ifaces_up(): the adapter's own netdev, read once under RCU,
#      since the command thread asks it of every adapter and a new interface
#      frees an adapter's old netdev after a grace period
#      (rtw_os_ndev_free()); and its vif's, through
#      rtw_cfg80211_mon_vif_running(), followed under RCU too), and each of the
#      four places where one of the two goes up or down queues the update:
#      netdev_open() when it succeeded, netdev_close(), the vif's open and
#      its stop;
#   9. ethtool -S reports the two flags by the rule rtw_mon_fcsfail_asked(),
#      each row with its own flag, read from the receive side of the
#      interface that is asked (rx), as a gauge; no other row reads them.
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
	halc=$root/hal/hal_com.c
	osi=$root/os_dep/linux/os_intfs.c
	init=$root/hal/rtl8814a/rtl8814a_hal_init.c
	wext=$root/os_dep/linux/ioctl_linux.c
	stats=$root/include/rtw_ethtool_stats.h
	cmd=$root/core/rtw_cmd.c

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

	# 2. per interface: asked once, in one place, and the delivery goes by the answer
	awk '/^u8 rtw_mon_rx_to\(_adapter \*padapter, bool bad_fcs\)$/ { p = 1; next }
	     p && /^\tu8 fcsfail = READ_ONCE\(padapter->recvpriv\.mon_fcsfail\);$/ { f = NR }
	     p && /mon_fcsfail/ { nf++ }
	     p && /^\tu8 to = 0;$/ { z = NR }
	     p && /^\tif \(rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs\)\)$/ { i = NR }
	     p && i && NR == i + 1 && /^\t\tto \|= RTW_MON_FCSFAIL_IF;$/ { i2 = NR }
	     p && /^\tif \(rtw_mon_vif_up\(padapter\) && rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\)\)$/ { v = NR }
	     p && v && NR == v + 1 && /^\t\tto \|= RTW_MON_FCSFAIL_VIF;$/ { v2 = NR }
	     p && /to (\|)?= / { nt++ }
	     p && /^\treturn to;$/ { r = NR }
	     p && /^}/ { exit }
	     END { exit !(f && nf == 1 && z && i > z && i2 && v > i2 && v2 && nt == 3 && r > v2) }' "$recv" || {
		echo "recv_linux.c: rtw_mon_rx_to() must read the flags once and name the interface and a vif that is up each by its own flag"
		bad=1
	}
	dirs=
	for d in core os_dep hal include; do
		[ -d "$root/$d" ] && dirs="$dirs $root/$d"
	done
	# shellcheck disable=SC2086
	all=$(grep -rhE 'rtw_mon_rx_to\(' $dirs); rc=$?
	[ $rc -le 1 ] || {
		echo "grep failed over the driver tree (rc $rc): the callers of rtw_mon_rx_to() are not known"
		return 1
	}
	n=$(printf '%s\n' "$all" | grep -Ev '^[[:space:]]*(/\*|\*)' | grep -Evc '^$|^u8 rtw_mon_rx_to\(_adapter \*padapter, bool bad_fcs\)$|^extern u8 rtw_mon_rx_to\(_adapter \*padapter, bool bad_fcs\);$|^	to = rtw_mon_rx_to\(padapter, rframe->u\.hdr\.attrib\.crc_err\);$')
	m=$(grep -c '^	to = rtw_mon_rx_to(padapter, rframe->u\.hdr\.attrib\.crc_err);$' "$core")
	f=$(grep -cE 'mon_fcsfail|rtw_mon_fcs_wanted\(' "$core")
	[ "$n" = 0 ] && [ "$m" = 1 ] && [ "$f" = 0 ] || {
		echo "rtw_recv.c: the monitor path must ask rtw_mon_rx_to() once for each frame, with its FCS, and read no flag of its own ($n unknown calls, $m calls, $f reads)"
		bad=1
	}
	awk '/^int rtw_recv_monitor\(/ { p = 1 }
	     p && /^\tbad_fcs = pattrib->crc_err;$/ { b = NR }
	     p && /mon_fcsfail|rtw_mon_fcs_wanted\(|rtw_mon_rx_to\(|rtw_mon_vif_up\(/ { ask++ }
	     p && /^\tif \(!\(to & RTW_MON_FCSFAIL_VIF\) && bad_fcs\)$/ { e = NR }
	     p && e && NR == e + 1 && /^\t\trtw_mon_vif_crc_err\(padapter\);$/ { x = NR }
	     p && /^\tif \(!\(to & RTW_MON_FCSFAIL_IF\)\) \{$/ { i = NR }
	     p && i && NR == i + 2 && /^\t\trtw_rx_drop\(precvpriv, RTW_RX_SKIP_CRC_ERR\);$/ { d = NR }
	     p && d && NR == d + 1 && /^\t\tif \(to & RTW_MON_FCSFAIL_VIF\)$/ { d1 = NR }
	     p && d1 && NR == d1 + 1 && /^\t\t\trtw_mon_vif_rx\(padapter, skb, len, true\);$/ { d2 = NR }
	     p && d2 && NR == d2 + 1 && /^\t\telse$/ { d3 = NR }
	     p && d3 && NR == d3 + 1 && /^\t\t\trtw_skb_free\(skb\);$/ { k = NR }
	     p && k && NR == k + 1 && /^\t\} else if \(rtw_netif_rx\(padapter->pnetdev, skb\) == NET_RX_SUCCESS\) \{$/ { r = NR }
	     p && /rtw_netif_rx\(padapter->pnetdev, skb\)/ { nr++ }
	     p && /^}/ { exit }
	     END { exit !(b && e > b && x && i > x && k && r && nr == 1 && !ask) }' "$recv" || {
		echo "recv_linux.c: rtw_recv_monitor() must go by the answer of rtw_mon_rx_to(): count the frame the interface does not take and give it only to a vif that takes it alone, and count the frame with an FCS error a vif does not take"
		bad=1
	}
	awk '/^static void rtw_mon_vif_crc_err\(_adapter \*padapter\)$/ { p = 1; next }
	     p && /^\trcu_read_lock\(\);$/ { l = NR }
	     p && /^\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);$/ { d = NR }
	     p && /^\tif \(mon && netif_running\(mon\)\) \{$/ { r = NR }
	     p && /^\t\tmon->stats\.rx_crc_errors\+\+;$/ { c = NR }
	     p && /^\t\tmon->stats\.rx_errors\+\+;$/ { e = NR }
	     p && /^\trcu_read_unlock\(\);$/ { u = NR }
	     p && /^}/ { exit }
	     END { exit !(l && d == l + 1 && r == d + 1 && c == r + 1 && e == c + 1 && u > e) }' "$recv" || {
		echo "recv_linux.c: rtw_mon_vif_crc_err() must count the frame as rx_crc_errors and rx_errors of a vif that is up, followed under RCU"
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

	# 4, the legacy wext ioctl: a mode set without flags
	awk '/^static void rtw_wx_mon_fcsfail\(_adapter \*padapter, bool monitor, bool was_monitor\)$/ { p = 1; next }
	     p && /^\tu8 next = cur & ~RTW_MON_FCSFAIL_IF;$/ { c = NR }
	     p && /^\tif \(rtw_mon_fcsfail_next\(cur & RTW_MON_FCSFAIL_IF, monitor, was_monitor, false, false\)\)$/ { r = NR }
	     p && /^\t\tnext \|= RTW_MON_FCSFAIL_IF;$/ { s = NR }
	     p && /^\tWRITE_ONCE\(precvpriv->mon_fcsfail, next\);$/ { w = NR }
	     p && /RTW_MON_FCSFAIL_VIF/ { v++ }
	     p && /^}/ { exit }
	     END { exit !(c && r > c && s == r + 1 && w == s + 1 && !v) }' "$wext" || {
		echo "ioctl_linux.c: rtw_wx_mon_fcsfail() must apply rtw_mon_fcsfail_next() for a request without flags to the interface's flag, and to no other"
		bad=1
	}
	awk '/^static int rtw_wx_set_mode\(/ { p = 1 }
	     p && /^\twas_monitor = MLME_IS_MONITOR\(padapter\);$/ { b = NR; nb++ }
	     p && /if \(rtw_set_802_11_infrastructure_mode\(padapter, networkType, 0\) == _FALSE\) \{/ { m = NR }
	     p && /^\trtw_wx_mon_fcsfail\(padapter, networkType == Ndis802_11Monitor, was_monitor\);$/ { f = NR; nf++ }
	     p && /rtw_setopmode_cmd\(padapter, networkType, RTW_CMDF_WAIT_ACK\);/ { o = NR }
	     p && /^}/ { exit }
	     END { exit !(b && nb == 1 && m == b + 1 && f > m && nf == 1 && o > f) }' "$wext" || {
		echo "ioctl_linux.c: rtw_wx_set_mode() must take the mode before it sets the new one, and set the interface's flag between the new mode and its receive filters"
		bad=1
	}
	n=$(grep -c 'rtw_wx_mon_fcsfail(' "$wext")
	[ "$n" = 2 ] || {
		echo "ioctl_linux.c: rtw_wx_mon_fcsfail() must be called by the mode set only ($n uses, want its definition and one call)"
		bad=1
	}
	n=$(grep -rh 'WRITE_ONCE(precvpriv->mon_fcsfail, next);' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -c .)
	[ "$n" = 2 ] || {
		echo "the flags are written in $n places, want 2: rtw_cfg80211_mon_fcsfail() and rtw_wx_mon_fcsfail()"
		bad=1
	}

	# 5. one writer, the reader of the receive path, the reader of the receive filter
	n=$(grep -rhE 'mon_fcsfail\b' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' |
		grep -Evc '^	u8 fcsfail = READ_ONCE\(padapter->recvpriv\.mon_fcsfail\);$|WRITE_ONCE\(precvpriv->mon_fcsfail, next\);|u8 cur = precvpriv->mon_fcsfail;|rtw_cfg80211_mon_fcsfail\(|rtw_wx_mon_fcsfail\(|rtw_mon_accept_crc_err\(MLME_IS_MONITOR\(iface\), READ_ONCE\(iface->recvpriv\.mon_fcsfail\),$')
	[ "$n" = 0 ] || {
		echo "the flags (recv_priv.mon_fcsfail) are used in $n place(s) the audit does not know"
		bad=1
	}

	# 6. the receive filter
	awk '/^bool rtw_hal_mon_want_crc_err\(_adapter \*adapter\)$/ { p = 1 }
	     p && /for \(i = 0; i < dvobj->iface_nums; i\+\+\) \{/ { l = NR }
	     p && /if \(iface && rtw_mon_accept_crc_err\(MLME_IS_MONITOR\(iface\), READ_ONCE\(iface->recvpriv\.mon_fcsfail\),$/ { r = NR }
	     p && r && NR == r + 1 && /^\t+ +rtw_os_mon_ifaces_up\(iface\)\)\)$/ { u = NR }
	     p && u && NR == u + 1 && /^\t\t\treturn true;$/ { t = NR }
	     p && /^\treturn false;$/ { f = NR }
	     p && /^}/ { exit }
	     END { exit !(l && r > l && u && t && f > t) }' "$halc" || {
		echo "hal_com.c: rtw_hal_mon_want_crc_err() must apply rtw_mon_accept_crc_err() to every interface, with its own mode, its flags and its interfaces that are up"
		bad=1
	}
	awk '/^void rtw_hal_mon_crc_err_update\(_adapter \*adapter\)$/ { p = 1 }
	     p && /if \(!hal->monitor_iface \|\| !rtw_is_hw_init_completed\(adapter\) \|\| RTW_CANNOT_RUN\(adapter\)$/ { g = NR }
	     p && g && !rt && /^\t\treturn;$/ { rt = NR }
	     p && /if \(rtw_hal_mon_want_crc_err\(adapter\)\)$/ { w = NR }
	     p && /rtw_hal_rcr_add\(adapter, RCR_ACRC32\);/ { a = NR }
	     p && /^\telse$/ { e = NR }
	     p && /rtw_hal_rcr_clear\(adapter, RCR_ACRC32\);/ { c = NR }
	     p && /^}/ { exit }
	     END { exit !(g && rt > g && w > rt && a == w + 1 && e == a + 1 && c == e + 1) }' "$halc" || {
		echo "hal_com.c: rtw_hal_mon_crc_err_update() must add or clear RCR_ACRC32 by rtw_hal_mon_want_crc_err(), and only while the monitor receive filter is set"
		bad=1
	}
	awk '/^static void hw_var_set_monitor\(/ { p = 1 }
	     p && /^\t\trcr_bits \|= RCR_AICV;$/ { i = NR }
	     p && /^\t\tif \(rtw_hal_mon_want_crc_err\(Adapter\)\)$/ { w = NR }
	     p && /^\t\t\trcr_bits \|= RCR_ACRC32;$/ { c = NR }
	     p && /rtw_hal_get_hwreg\(Adapter, HW_VAR_RCR, \(u8 \*\)&pHalData->rcr_backup\);/ { b = NR }
	     p && /rtw_hal_set_hwreg\(Adapter, HW_VAR_RCR, \(u8 \*\)&rcr_bits\);/ { s = NR }
	     p && /^}/ { exit }
	     END { exit !(i && w == i + 1 && c == w + 1 && b > c && s > b) }' "$init" || {
		echo "rtl8814a_hal_init.c: hw_var_set_monitor() must take RCR_ACRC32 only from rtw_hal_mon_want_crc_err()"
		bad=1
	}
	# Nowhere else, by place: every line of code that names RCR_ACRC32 in core/, os_dep/, hal/ and include/,
	# with its file and the function it is in (the two definitions of the bit and comment lines aside). The
	# known ones: the update adds and clears it, the monitor filter takes it, and the MP mode's SetPacketRx()
	# (core/rtw_mp.c, not built by default) sets it for its own receive test. The same text anywhere else,
	# or once more in one of these functions, is a place the audit does not know.
	want="core/rtw_mp.c:SetPacketRx hal/hal_com.c:rtw_hal_mon_crc_err_update hal/hal_com.c:rtw_hal_mon_crc_err_update hal/rtl8814a/rtl8814a_hal_init.c:hw_var_set_monitor "
	got=$(grep -rl 'RCR_ACRC32' "$root/core" "$root/os_dep" "$root/hal" "$root/include" 2>/dev/null | sort | while read -r f; do
		awk -v f="${f#"$root"/}" '
		     /^[A-Za-z_][A-Za-z0-9_ \t*]*\(/ && !/;[ \t]*$/ { s = $0; sub(/\(.*/, "", s); n = split(s, w, /[ \t*]+/); fn = w[n] }
		     /^}/ { fn = "" }
		     /RCR_ACRC32/ && !/^[ \t]*(\/\*|\*)/ && !/^#define[ \t]+RCR_ACRC32[ \t]/ { print f ":" (fn == "" ? "-" : fn) }' "$f"
	done | tr '\n' ' ')
	[ "$got" = "$want" ] || {
		echo "RCR_ACRC32 is used in a place the audit does not know (a station's or an AP's receive filter must never get it): $got"
		bad=1
	}

	# 7. the vif's changes reach the receive filter
	# as a request the thread collects (rtw_cmd_request()), which allocates nothing and so cannot be lost
	awk '/^void rtw_cfg80211_mon_crc_err_sync\(_adapter \*padapter\)$/ { p = 1 }
	     p && /^\trtw_cmd_request\(padapter, RTW_CMD_REQ_MON_CRC_ERR\);$/ { q = NR }
	     p && /^}/ { exit }
	     END { exit !q }' "$cfg" &&
	awk '/^static void rtw_cmd_run_requests\(_adapter \*padapter, struct cmd_priv \*pcmdpriv\)$/ { p = 1 }
	     p && /^\tif \(rtw_test_and_clear_bit\(RTW_CMD_REQ_MON_CRC_ERR, &pcmdpriv->requests\)\)$/ { a = NR }
	     p && a && NR == a + 1 && /^\t\trtw_hal_mon_crc_err_update\(padapter\);$/ { q = NR }
	     p && /^}/ { exit }
	     END { exit !q }' "$cmd" &&
	[ "$(grep -c 'RTW_CMD_REQ_MON_CRC_ERR' "$cfg")" = 1 ] && [ "$(grep -c 'rtw_hal_mon_crc_err_update(' "$cfg")" = 0 ] || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_mon_crc_err_sync() must ask the command thread for rtw_hal_mon_crc_err_update() by rtw_cmd_request(), and the thread must run it (rtw_cmd_run_requests())"
		bad=1
	}
	n=$(awk '/rtw_cfg80211_mon_fcsfail\((padapter|adapter), RTW_MON_FCSFAIL_VIF, (true, true, mntr_given, mntr|true, false, mntr_given, mntr|false, true, false, 0)\);/ { f = NR }
	     f && NR == f + 1 && /rtw_cfg80211_mon_crc_err_sync\((padapter|adapter)\);/ { n++ }
	     END { print n + 0 }' "$cfg")
	[ "$n" = 3 ] || {
		echo "ioctl_cfg80211.c: the update must be queued after the vif's flag is set by a request on it, by its add and by its delete ($n of 3)"
		bad=1
	}

	# 8. which interfaces are up, and the update when one goes up or down
	awk '/^unsigned int rtw_os_mon_ifaces_up\(_adapter \*adapter\)$/ { p = 1; next }
	     p && /^\trcu_read_lock\(\);$/ { l = NR }
	     p && l && NR == l + 1 && /^\tndev = READ_ONCE\(adapter->pnetdev\);$/ { r = NR }
	     p && r && NR == r + 1 && /^\tif \(ndev && netif_running\(ndev\)\)$/ { a = NR }
	     p && a && NR == a + 1 && /^\t\tup \|= RTW_MON_FCSFAIL_IF;$/ { b = NR }
	     p && b && NR == b + 1 && /^\trcu_read_unlock\(\);$/ { u = NR }
	     p && /pnetdev/ { m++ }
	     p && /^\tif \(rtw_cfg80211_mon_vif_running\(adapter\)\)$/ { c = NR }
	     p && c && NR == c + 1 && /^\t\tup \|= RTW_MON_FCSFAIL_VIF;$/ { d = NR }
	     p && /up \|=/ { n++ }
	     p && /^\treturn up;$/ { e = NR }
	     p && /^}/ { exit }
	     END { exit !(u && d > u && e > d && n == 2 && m == 1) }' "$osi" || {
		echo "os_intfs.c: rtw_os_mon_ifaces_up() must name the adapter's interface as up only when its netdev runs, that netdev read once under RCU, and the vif only when the vif runs"
		bad=1
	}
	awk '/^bool rtw_cfg80211_mon_vif_running\(_adapter \*padapter\)$/ { p = 1; next }
	     p && /^\trcu_read_lock\(\);$/ { l = NR }
	     p && /^\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);$/ { r = NR }
	     p && /^\trunning = mon && netif_running\(mon\);$/ { t = NR }
	     p && /^\trcu_read_unlock\(\);$/ { u = NR }
	     p && /^\treturn running;$/ { e = NR }
	     p && /^}/ { exit }
	     END { exit !(l && r == l + 1 && t == r + 1 && u == t + 1 && e > u) }' "$cfg" || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_mon_vif_running() must follow the vif under RCU and say whether its netdev runs"
		bad=1
	}
	awk '/^static int rtw_cfg80211_monitor_if_open\(struct net_device \*ndev\)$/ { p = 1; next }
	     p && /^\trtw_netif_start_queue\(ndev\);$/ { q = NR }
	     p && /^\trtw_cfg80211_mon_crc_err_sync\(padapter\);$/ { s = NR }
	     p && /^}/ { exit }
	     END { exit !(q && s > q) }' "$cfg" &&
	awk '/^static int rtw_cfg80211_monitor_if_close\(struct net_device \*ndev\)$/ { p = 1; next }
	     p && /^\trtw_cfg80211_mon_crc_err_sync\(padapter\);$/ { s = NR }
	     p && /^}/ { exit }
	     END { exit !s }' "$cfg" || {
		echo "ioctl_cfg80211.c: the vif's open and its stop must queue the update of the receive filter"
		bad=1
	}
	awk '/^int netdev_open\(struct net_device \*pnetdev\)$/ { p = 1; next }
	     p && /_exit_critical_mutex\(&\(adapter_to_dvobj\(padapter\)->hw_init_mutex\), NULL\);/ { x = NR }
	     p && /^\tif \(ret == 0\)$/ { c = NR }
	     p && c && NR == c + 1 && /^\t\trtw_cfg80211_mon_crc_err_sync\(padapter\);$/ { s = NR }
	     p && /rtw_cfg80211_mon_crc_err_sync\(/ { n++ }
	     p && /^}/ { exit }
	     END { exit !(x && c > x && s && n == 1) }' "$osi" &&
	awk '/^static int netdev_close\(struct net_device \*pnetdev\)$/ { p = 1; next }
	     p && /^\trtw_cfg80211_mon_crc_err_sync\(padapter\);$/ { s = NR; n++ }
	     p && /^\treturn 0;$/ { r = NR }
	     p && /^}/ { exit }
	     END { exit !(n == 1 && r > s) }' "$osi" || {
		echo "os_intfs.c: netdev_open(), when it succeeded and outside hw_init_mutex, and netdev_close() must queue the update of the receive filter"
		bad=1
	}
	m=$(grep -c 'rtw_cfg80211_mon_crc_err_sync(' "$cfg")
	k=$(grep -c 'rtw_cfg80211_mon_crc_err_sync(' "$osi")
	# the function is exported: every use in the driver, its declaration aside
	a=$(grep -rh 'rtw_cfg80211_mon_crc_err_sync(' "$root/core" "$root/os_dep" "$root/hal" "$root/include" 2>/dev/null |
		grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -Evc '^void rtw_cfg80211_mon_crc_err_sync\(_adapter \*padapter\);$')
	[ "$m" = 6 ] && [ "$k" = 2 ] && [ "$a" = 8 ] || {
		echo "the update of the receive filter is queued from a place the audit does not know (ioctl_cfg80211.c: $m uses of the function, want 6; os_intfs.c: $k, want 2; the whole driver: $a, want 8)"
		bad=1
	}

	# 9. what ethtool -S reports
	awk '/^RTW_STAT\(mon_fcsfail_if, gauge, interface, flag, policy, rtw_mon_fcsfail_asked\(READ_ONCE\(rx->mon_fcsfail\), RTW_MON_FCSFAIL_IF\)\)\t/ { i++ }
	     /^RTW_STAT\(mon_fcsfail_vif, gauge, interface, flag, policy, rtw_mon_fcsfail_asked\(READ_ONCE\(rx->mon_fcsfail\), RTW_MON_FCSFAIL_VIF\)\)\t/ { v++ }
	     /^RTW_STAT/ && /mon_fcsfail[^_]|RTW_MON_FCSFAIL|rtw_mon_fcs/ { n++ }
	     END { exit !(i == 1 && v == 1 && n == 2) }' "$stats" || {
		echo "rtw_ethtool_stats.h: mon_fcsfail_if and mon_fcsfail_vif must each report its own flag by rtw_mon_fcsfail_asked(), read from the interface that is asked, and no other row may read the flags"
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
	files="hal/rtl8814a/usb/usb_ops_linux.c os_dep/linux/recv_linux.c core/rtw_recv.c os_dep/linux/ioctl_cfg80211.c hal/hal_com.c hal/rtl8814a/rtl8814a_hal_init.c core/rtw_mp.c hal/hal_intf.c os_dep/linux/ioctl_linux.c os_dep/linux/os_intfs.c include/rtw_ethtool_stats.h core/rtw_cmd.c"
	neg() { # neg <name> <file> <perl substitution>: the audit must fail on the changed tree
		total=$((total + 1))
		rm -rf "$t/hal" "$t/os_dep" "$t/core" "$t/include"
		for f in $files; do mkdir -p "$t/$(dirname "$f")" && cp "$src/$f" "$t/$f" || exit 2; done
		perl -0pi -e "$3" "$t/$2"
		if cmp -s "$src/$2" "$t/$2"; then
			echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
		fi
		out=$(audit "$t" 2>&1) && { echo "SURVIVED $1"; fail=$((fail + 1)); return; }
		attrib "$1" "$(printf '%s\n' "$out" | head -1 | sed "s#$t#TMP#g")"
	}
	U=hal/rtl8814a/usb/usb_ops_linux.c
	neg "the parser keeps error frames from monitor mode" $U 's/\t\tmonitor \|\| padapter->registrypriv\.mp_mode != 0\);/\t\tpadapter->registrypriv.mp_mode != 0);/'
	neg "the parser hands error frames on by the flags, before the radiotap code" $U 's/\t\tmonitor \|\| padapter->registrypriv\.mp_mode != 0\);/\t\t(monitor \&\& READ_ONCE(precvpriv->mon_fcsfail)) || padapter->registrypriv.mp_mode != 0);/'
	R=os_dep/linux/recv_linux.c
	K=core/rtw_recv.c
	neg "the interface gets FCS-error frames only the vif asked for" $R 's/\tif \(rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs\)\)\n\t(\tto \|= RTW_MON_FCSFAIL_IF;)/$1/'
	neg "the interface is handed frames it does not take" $R 's/\tif \(!\(to & RTW_MON_FCSFAIL_IF\)\) \{/\tif (0) {/'
	neg "the vif gets FCS-error frames only the interface asked for" $R 's/ && rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\)\)/)/'
	neg "a vif that is down is named" $R 's/\tif \(rtw_mon_vif_up\(padapter\) && /\tif (/'
	neg "the vif is asked with the interface's flag" $R 's/rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\)/rtw_mon_fcs_wanted(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs)/'
	neg "the interface is asked with the vif's flag" $R 's/\tif \(rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs\)\)/\tif (rtw_mon_fcs_wanted(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs))/'
	neg "the vif's answer names the interface" $R 's/\t\tto \|= RTW_MON_FCSFAIL_VIF;/\t\tto |= RTW_MON_FCSFAIL_IF;/'
	neg "a frame the interface did not ask for is not counted" $R 's/\t\trtw_rx_drop\(precvpriv, RTW_RX_SKIP_CRC_ERR\);\n(\t\tif \(to & RTW_MON_FCSFAIL_VIF\)\n)/$1/'
	neg "a frame the interface did not ask for is leaked" $R 's/(\t\t\trtw_mon_vif_rx\(padapter, skb, len, true\);\n)\t\telse\n\t\t\trtw_skb_free\(skb\);\n/$1/'
	neg "a frame the vif alone asked for is freed" $R 's/(\t\tif \(to & RTW_MON_FCSFAIL_VIF\)\n)\t\t\trtw_mon_vif_rx\(padapter, skb, len, true\);\n\t\telse\n(\t\t\trtw_skb_free\(skb\);\n)/$2/'
	neg "the flags are read twice for one frame" $R 's/rtw_mon_fcs_wanted\(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs\)/rtw_mon_fcs_wanted(READ_ONCE(padapter->recvpriv.mon_fcsfail), RTW_MON_FCSFAIL_VIF, bad_fcs)/'
	neg "the delivery asks the flags itself" $R 's/(\tbad_fcs = pattrib->crc_err;\n)/$1\tto = rtw_mon_rx_to(padapter, bad_fcs);\n/'
	neg "the interfaces are asked twice for one frame" $K 's/(\tret = rtw_recv_monitor\(padapter, rframe, to, vif_skb\);)/\tto = rtw_mon_rx_to(padapter, rframe->u.hdr.attrib.crc_err);\n$1/'
	neg "the interfaces are asked as if every frame had a good FCS" $K 's/\tto = rtw_mon_rx_to\(padapter, rframe->u\.hdr\.attrib\.crc_err\);/\tto = rtw_mon_rx_to(padapter, false);/'
	neg "the monitor path reads the flags of its own" $K 's/(\tto = rtw_mon_rx_to\([^\n]*\n)/$1\tif (READ_ONCE(padapter->recvpriv.mon_fcsfail))\n\t\tto |= RTW_MON_FCSFAIL_IF;\n/'
	neg "an FCS-error frame the vif did not ask for is counted nowhere" $R 's/\tif \(!\(to & RTW_MON_FCSFAIL_VIF\) && bad_fcs\)\n\t\trtw_mon_vif_crc_err\(padapter\);\n//'
	neg "a frame the vif does not get counts as an FCS error whatever its FCS" $R 's/\tif \(!\(to & RTW_MON_FCSFAIL_VIF\) && bad_fcs\)/\tif (!(to \& RTW_MON_FCSFAIL_VIF))/'
	neg "the vif counts as FCS errors the frames it takes" $R 's/\tif \(!\(to & RTW_MON_FCSFAIL_VIF\) && bad_fcs\)/\tif ((to \& RTW_MON_FCSFAIL_VIF) \&\& bad_fcs)/'
	neg "a vif that is down counts FCS errors" $R 's/\tif \(mon && netif_running\(mon\)\) \{\n(\t\tmon->stats\.rx_crc_errors\+\+;)/\tif (mon) {\n$1/'
	neg "the vif's skipped frame is counted as a dropped one" $R 's/\t\tmon->stats\.rx_crc_errors\+\+;\n\t\tmon->stats\.rx_errors\+\+;/\t\tmon->stats.rx_dropped++;/'
	neg "the vif followed without RCU for its count" $R 's/\trcu_read_lock\(\);\n(\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);\n\tif \(mon && netif_running\(mon\)\) \{\n\t\tmon->stats\.rx_crc_errors)/$1/'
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
	neg "a new vif's flag does not reach the receive filter" $C 's/(RTW_MON_FCSFAIL_VIF, true, false, mntr_given, mntr\);\n)\t\t\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n/$1/'
	neg "a request on the vif does not reach the receive filter" $C 's/(RTW_MON_FCSFAIL_VIF, true, true, mntr_given, mntr\);\n)\t\t\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n/$1/'
	neg "a deleted vif leaves the receive filter open" $C 's/(RTW_MON_FCSFAIL_VIF, false, true, false, 0\);\n)\t\t\trtw_cfg80211_mon_crc_err_sync\(adapter\);\n/$1/'
	neg "the receive filter is written from the caller's thread" $C 's/\trtw_cmd_request\(padapter, RTW_CMD_REQ_MON_CRC_ERR\);/\trtw_hal_mon_crc_err_update(padapter);/'
	neg "the receive filter is written from the caller's thread as well" $C 's/(\trtw_cmd_request\(padapter, RTW_CMD_REQ_MON_CRC_ERR\);\n)/$1\trtw_hal_mon_crc_err_update(padapter);\n/'
	neg "the update is queued as a command an allocation can lose" $C 's/\trtw_cmd_request\(padapter, RTW_CMD_REQ_MON_CRC_ERR\);/\trtw_run_in_thread_cmd(padapter, rtw_cfg80211_mon_crc_err_cmd, padapter);/'
	neg "the thread never runs the request" core/rtw_cmd.c 's/\tif \(rtw_test_and_clear_bit\(RTW_CMD_REQ_MON_CRC_ERR, &pcmdpriv->requests\)\)\n\t\trtw_hal_mon_crc_err_update\(padapter\);\n//'
	H=hal/hal_com.c
	neg "a station's receive filter takes the bit when the vif carries the flag" $H 's/rtw_mon_accept_crc_err\(MLME_IS_MONITOR\(iface\), READ_ONCE\(iface->recvpriv\.mon_fcsfail\),/rtw_mon_accept_crc_err(true, READ_ONCE(iface->recvpriv.mon_fcsfail),/'
	neg "the receive filter takes every interface as up" $H 's/(\t+ +)rtw_os_mon_ifaces_up\(iface\)\)\)\n/$1RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF))\n/'
	neg "the receive filter asks which interfaces of the first adapter are up, for every adapter" $H 's/(\t+ +)rtw_os_mon_ifaces_up\(iface\)\)\)\n/$1rtw_os_mon_ifaces_up(adapter)))\n/'
	O=os_dep/linux/os_intfs.c
	neg "an interface that is down counts as up" $O 's/\tif \(ndev && netif_running\(ndev\)\)\n(\t\tup \|= RTW_MON_FCSFAIL_IF;)/\tif (ndev)\n$1/'
	neg "an interface that was opened for a request, and is down, counts as up" $O 's/\tif \(ndev && netif_running\(ndev\)\)\n(\t\tup \|= RTW_MON_FCSFAIL_IF;)/\tif (adapter->netif_up)\n$1/'
	neg "the vif that is up counts for the interface" $O 's/(\tif \(rtw_cfg80211_mon_vif_running\(adapter\)\)\n\t\tup \|= )RTW_MON_FCSFAIL_VIF;/$1RTW_MON_FCSFAIL_IF;/'
	neg "the interface that is up counts for the vif too" $O 's/(\tif \(ndev && netif_running\(ndev\)\)\n\t\tup \|= RTW_MON_FCSFAIL_IF);/$1 | RTW_MON_FCSFAIL_VIF;/'
	neg "another adapter's netdev followed without RCU" $O 's/\trcu_read_lock\(\);\n(\tndev = READ_ONCE\(adapter->pnetdev\);\n)/$1/'
	neg "another adapter's netdev followed past the grace period" $O 's/(\tif \(ndev && netif_running\(ndev\)\)\n\t\tup \|= RTW_MON_FCSFAIL_IF;\n)\trcu_read_unlock\(\);\n/\trcu_read_unlock();\n$1/'
	neg "another adapter's netdev read a second time" $O 's/\tif \(ndev && netif_running\(ndev\)\)\n(\t\tup \|= RTW_MON_FCSFAIL_IF;)/\tif (ndev \&\& netif_running(adapter->pnetdev))\n$1/'
	neg "another adapter's netdev read as the compiler likes" $O 's/\tndev = READ_ONCE\(adapter->pnetdev\);/\tndev = adapter->pnetdev;/'
	neg "the vif is never up for the receive filter" $O 's/\tif \(rtw_cfg80211_mon_vif_running\(adapter\)\)\n\t\tup \|= RTW_MON_FCSFAIL_VIF;\n//'
	neg "the interface going up does not reach the receive filter" $O 's/\tif \(ret == 0\)\n\t\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n//'
	neg "the update is queued for an open that failed" $O 's/\tif \(ret == 0\)\n(\t\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n)/$1/'
	neg "the update is queued with hw_init_mutex held" $O 's/(\t_exit_critical_mutex\(&\(adapter_to_dvobj\(padapter\)->hw_init_mutex\), NULL\);\n)(.*?)(\tif \(ret == 0\)\n\t\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n)/$3$1$2/s'
	neg "the interface going down leaves the MAC handing up FCS-error frames for it" $O 's/\t\/\* down: its request[^\n]*\n\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n//'
	neg "a vif that is down counts as up" $C 's/\trunning = mon && netif_running\(mon\);/\trunning = mon != NULL;/'
	neg "the vif followed without RCU for its state" $C 's/\trcu_read_lock\(\);\n(\tmon = rcu_dereference\(adapter_wdev_data\(padapter\)->pmon_ndev\);\n\trunning = )/$1/'
	neg "the vif going up does not reach the receive filter" $C 's/(\trtw_netif_start_queue\(ndev\);\n\n)\t\/\*[^\n]*\n\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n\n/$1/'
	neg "the vif going down leaves the MAC handing up FCS-error frames for it" $C 's/(\trtw_mon_pend_purge\(padapter, ndev\);\n\n)\t\/\*[^\n]*\n\trtw_cfg80211_mon_crc_err_sync\(padapter\);\n\n/$1/'
	neg "the update of the receive filter is queued from one more place" $C 's/(\trtw_netif_start_queue\(ndev\);\n)/$1\trtw_cfg80211_mon_crc_err_sync(padapter);\n/'
	neg "the update of the receive filter is queued from a file the audit does not read" hal/hal_intf.c 's/(\nuint rtw_hal_init\(_adapter \*padapter\)\n\{\n)/$1\trtw_cfg80211_mon_crc_err_sync(padapter);\n/'
	neg "the bit is added before the monitor filter is set (and saved for the station)" $H 's/if \(!hal->monitor_iface \|\| !rtw_is_hw_init_completed\(adapter\)/if (!rtw_is_hw_init_completed(adapter)/'
	neg "the bit is never cleared again" $H 's/\tif \(rtw_hal_mon_want_crc_err\(adapter\)\)\n\t\trtw_hal_rcr_add\(adapter, RCR_ACRC32\);\n\telse\n\t\trtw_hal_rcr_clear\(adapter, RCR_ACRC32\);\n/\tif (rtw_hal_mon_want_crc_err(adapter))\n\t\trtw_hal_rcr_add(adapter, RCR_ACRC32);\n/'
	neg "the bit is added whatever the flags say" $H 's/\tif \(rtw_hal_mon_want_crc_err\(adapter\)\)\n(\t\trtw_hal_rcr_add\(adapter, RCR_ACRC32\);\n)\telse\n\t\trtw_hal_rcr_clear\(adapter, RCR_ACRC32\);\n/$1/'
	I=hal/rtl8814a/rtl8814a_hal_init.c
	neg "monitor mode asks the MAC for FCS-error frames unasked" $I 's/\t\tif \(rtw_hal_mon_want_crc_err\(Adapter\)\)\n\t\t\trcr_bits \|= RCR_ACRC32;\n/\t\trcr_bits |= RCR_ACRC32;\n/'
	neg "monitor mode never asks the MAC for FCS-error frames" $I 's/\t\tif \(rtw_hal_mon_want_crc_err\(Adapter\)\)\n\t\t\trcr_bits \|= RCR_ACRC32;\n//'
	neg "monitor mode stops asking for ICV-error frames" $I 's/\t\trcr_bits \|= RCR_AICV;\n//'
	neg "a station's receive filter gets the bit" $I 's/(\t\trtw_hal_set_hwreg\(Adapter, HW_VAR_RCR, \(u8 \*\)&pHalData->rcr_backup\);\n)/\t\tpHalData->rcr_backup |= RCR_ACRC32;\n$1/'
	# the place, not the text: lines the audit knows, word for word, where it does not know them
	neg "the update's own line in another function of hal_com.c" $H 's/(\t\t\treturn true;\n\t\}\n)(\treturn false;\n\}\n\n\/\*\n \* The monitor flags changed)/$1\t\trtw_hal_rcr_add(adapter, RCR_ACRC32);\n$2/'
	neg "the MP mode's line in a function of the chip's code" $I 's/(static void hw_var_set_monitor\()/static void a_station_path(PADAPTER Adapter)\n{\n\t\tpHalData->ReceiveConfig |= RCR_ACRC32;\n}\n\n$1/'
	neg "the bit added in a file that holds none today" hal/hal_intf.c 's/\A/static void a_station_path(_adapter *adapter)\n{\n\t\trtw_hal_rcr_add(adapter, RCR_ACRC32);\n}\n\n/'
	neg "the MP mode's line outside SetPacketRx()" core/rtw_mp.c 's/(void SetPacketRx\()/static void a_station_path(PADAPTER pAdapter)\n{\n\t\tpHalData->ReceiveConfig |= RCR_ACRC32;\n}\n\n$1/'
	W=os_dep/linux/ioctl_linux.c
	neg "a mode set through wext leaves the interface's flag as it was" $W 's/\n\t\/\* before the receive filters of the new mode are set \*\/\n\trtw_wx_mon_fcsfail\(padapter, networkType == Ndis802_11Monitor, was_monitor\);\n//'
	neg "an interface that leaves monitor mode through wext keeps the flag" $W 's/rtw_wx_mon_fcsfail\(padapter, networkType == Ndis802_11Monitor, was_monitor\);/rtw_wx_mon_fcsfail(padapter, true, was_monitor);/'
	neg "an interface that becomes a monitor through wext gets the old flag back" $W 's/rtw_wx_mon_fcsfail\(padapter, networkType == Ndis802_11Monitor, was_monitor\);/rtw_wx_mon_fcsfail(padapter, networkType == Ndis802_11Monitor, true);/'
	neg "the mode before is taken after the new one is set" $W 's/\twas_monitor = MLME_IS_MONITOR\(padapter\);\n(\tif \(rtw_set_802_11_infrastructure_mode\(padapter, networkType, 0\) == _FALSE\) \{\n\n\t\tret = -EPERM;\n\t\tgoto exit;\n\n\t\}\n)/$1\twas_monitor = MLME_IS_MONITOR(padapter);\n/'
	neg "the wext mode set writes the flag after the receive filters" $W 's/\n\t\/\* before the receive filters of the new mode are set \*\/\n(\trtw_wx_mon_fcsfail\(padapter, networkType == Ndis802_11Monitor, was_monitor\);\n)\n(\trtw_setopmode_cmd\(padapter, networkType, RTW_CMDF_WAIT_ACK\);\n)/\n$2$1/'
	neg "the wext mode set writes the vif's flag" $W 's/\tu8 next = cur & ~RTW_MON_FCSFAIL_IF;\n/\tu8 next = cur \& ~RTW_MON_FCSFAIL_VIF;\n/'
	neg "the wext mode set takes flags it was not given" $W 's/monitor, was_monitor, false, false\)\)/monitor, was_monitor, true, true))/'
	neg "the flag is written from one more place of the wext code" $W 's/(static int rtw_wx_get_mode\()/static void elsewhere(struct recv_priv *precvpriv, u8 next)\n{\n\tWRITE_ONCE(precvpriv->mon_fcsfail, next);\n}\n\n$1/'
	S=include/rtw_ethtool_stats.h
	neg "ethtool -S reports the interface by the vif's flag" $S 's/(RTW_STAT\(mon_fcsfail_if,[^\n]*)RTW_MON_FCSFAIL_IF\)\)/$1RTW_MON_FCSFAIL_VIF))/'
	neg "ethtool -S reports the vif by the interface's flag" $S 's/(RTW_STAT\(mon_fcsfail_vif,[^\n]*)RTW_MON_FCSFAIL_VIF\)\)/$1RTW_MON_FCSFAIL_IF))/'
	neg "ethtool -S reports the flags of the primary adapter on every interface" $S 's/(RTW_STAT\(mon_fcsfail_if,[^\n]*)READ_ONCE\(rx->mon_fcsfail\)/$1READ_ONCE(dev_rx->mon_fcsfail)/'
	neg "ethtool -S reports the vif's flag of the primary adapter on every interface" $S 's/(RTW_STAT\(mon_fcsfail_vif,[^\n]*)READ_ONCE\(rx->mon_fcsfail\)/$1READ_ONCE(dev_rx->mon_fcsfail)/'
	neg "ethtool -S reports both flags as one number, without the rule" $S 's/(RTW_STAT\(mon_fcsfail_if,[^\n]*policy, )rtw_mon_fcsfail_asked\(READ_ONCE\(rx->mon_fcsfail\), RTW_MON_FCSFAIL_IF\)\)/$1READ_ONCE(rx->mon_fcsfail))/'
	neg "ethtool -S reports a flag as a running count" $S 's/RTW_STAT\(mon_fcsfail_vif, gauge,/RTW_STAT(mon_fcsfail_vif, counter,/'
	neg "ethtool -S reports the vif's flag as the device's" $S 's/RTW_STAT\(mon_fcsfail_vif, gauge, interface,/RTW_STAT(mon_fcsfail_vif, gauge, device,/'
	neg "ethtool -S does not report the vif's flag" $S 's/RTW_STAT\(mon_fcsfail_vif,[^\n]*\n//'
	neg "ethtool -S does not report the interface's flag" $S 's/RTW_STAT\(mon_fcsfail_if,[^\n]*\n//'
	neg "a third row reads the flags" $S 's/(RTW_STAT\(mon_fcsfail_vif,[^\n]*\n)/$1RTW_STAT(mon_fcsfail, gauge, interface, state, policy, READ_ONCE(rx->mon_fcsfail))\t\/* both *\/\n/'
	neg "the flags are written elsewhere, by a statement that starts with a dereference" os_dep/linux/os_intfs.c 's/\z/\nstatic void elsewhere(struct recv_priv *precvpriv)\n{\n\t*&precvpriv->mon_fcsfail = 0;\n}\n/'
	echo "mon-fcsfail-test: $((total - fail)) of $total negative tests fail the audit"
	if [ -n "${SELFTEST_WRITE:-}" ]; then
		mv "$here/selftest.expected.new" "$here/selftest.expected"
		return 0
	fi
	[ "$fail" -eq 0 ]
}

case ${1:-} in
--selftest) selftest ;;
*) audit "${ROOT:-$here/../..}" && echo "mon-fcsfail-test: the receive path, the radiotap flag and the cfg80211 requests use the rules" ;;
esac
