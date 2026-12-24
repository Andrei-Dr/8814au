#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the monitor delivery path stops using the rule of
# include/rtw_mon_ampdu.h the way main.c tests it:
#   1. fill_radiotap_hdr() describes the frame to the rule from the frame's
#      own RX descriptor and PHY status: whether it has a PHY status, whether
#      that gave a bandwidth, whether it is aggregated, whether its FCS is
#      wrong, its transmitter address, channel (the one its USB transfer
#      completed on, rtw_mon_rx_ch(); a frame whose channel was changed
#      before its delivery is counted, once), rate and scrambler seed, and
#      its own bandwidth and signal only when it has a PHY status with a
#      bandwidth;
#   2. it takes the frame through the rule once, with the states of all the
#      adapter's interfaces (rtw_mon_ampdu_step_all()), told which of them
#      take it, and a radiotap header takes bandwidth, signal, the per-chain
#      signals, the A-MPDU mark, the A-MPDU reference and the channel from
#      the rule's result for its interface (rtw_mon_rtap_rule()) and from
#      nowhere else;
#   3. the states have one writer: nothing else in the driver names them;
#   4. the frame is counted by the class the rule gave it on the adapter's
#      interface, once, where that interface takes it; the counters are
#      written by that count and read by ethtool -S only, and each row of
#      rtw_ethtool_stats.h reads the counter of its own name, of the
#      interface that is asked; the counters of the rows a debug build only
#      has move in a debug build only;
#   5. a match gets the fields of the first MPDU only when the user asked:
#      the rule is told the module parameter rtw_mon_ampdu_reuse, which is
#      off by default, cannot be written after the load, and is read nowhere
#      else;
#   6. each step runs on the states of the frame's monitor session
#      (rtw_mon_ampdu_step_all() begins them, the number read after a read
#      barrier), and every boundary of a session changes the number before
#      it changes the mode: a mode change, open and close of either kind of
#      interface, and rtw_reset_drv_sw();
#   7. a frame is counted only once nothing but the stack stands between it
#      and the interfaces: after its radiotap header is pushed, with the
#      stopping adapter tested before; a frame dropped after the step is
#      told to the rule of each interface that was to take it, and the vif's
#      frame that could not be allocated to the vif's
#      (rtw_mon_ampdu_undelivered());
#   8. the interfaces that take the frame are asked once (rtw_mon_rx_to()),
#      and the rule and the delivery both go by that answer; the skb carries
#      the header of the adapter's interface, or the vif's where the vif
#      alone takes the frame; where both take it the vif gets a clone when
#      the two rules gave one header, and a copy with its own header,
#      taken before the other header goes in, when they did not.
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
	core=$root/core/rtw_recv.c
	hdr=$root/include/rtw_recv.h
	stats=$root/include/rtw_ethtool_stats.h
	osi=$root/os_dep/linux/os_intfs.c

	# 1. the frame, as the rule is told of it
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\t_rtw_memset\(&mf, 0, sizeof\(mf\)\);$/ { z = NR }
	     p && /^\tmf\.physt = pattrib->physt \? 1 : 0;$/ { a = NR }
	     p && /^\tmf\.bw_known = pattrib->bw < CHANNEL_WIDTH_MAX;$/ { b = NR }
	     p && /^\tmf\.paggr = pattrib->paggr \? 1 : 0;$/ { c = NR }
	     p && /^\tmf\.crc_err = pattrib->crc_err \? 1 : 0;$/ { x = NR }
	     p && /^\tmf\.ta = ta;$/ { d = NR }
	     p && /^\tmf\.ch = rtw_mon_rx_ch\(xfer_ch, cur_ch\);$/ { e = NR }
	     p && /^\tmf\.rate = pattrib->data_rate;$/ { f = NR }
	     p && /^\tmf\.scrambler = pattrib->scrambler;$/ { g = NR }
	     p && /^\tif \(mf\.physt && mf\.bw_known\) \{$/ { h = NR }
	     p && /^\t\tmf\.phy\.bw = pattrib->bw;$/ { i = NR }
	     p && /^\t\tmf\.phy\.signal = pattrib->phy_info\.recv_signal_power;$/ { j = NR }
	     p && /^\t\tmf\.phy\.chain_mask = rtw_chain_signal_pick\(pattrib->data_rate,$/ { k = NR }
	     p && /pattrib->phy_info\.rx_pwr, mf\.phy\.chain_signal\);$/ { l = NR }
	     p && /rtw_mon_ampdu_step_all\(/ { s = NR }
	     p && /mf\./ { n++ }
	     p && /^}/ { exit }
	     END { exit !(z && a > z && b == a + 1 && c == b + 1 && x == c + 1 && d == x + 1 && e == d + 1 && f == e + 1 && g == f + 1 &&
			  h == g + 1 && i == h + 1 && j == i + 1 && k > j && l == k + 2 && s > l && n == 13) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must tell the rule of the frame from the frame's own descriptor and PHY status, and of its own bandwidth and signal only when it has them"
		bad=1
	}
	n=$(awk '/^static sint fill_radiotap_hdr\(/ { p = 1 } p && /^\tconst u8 \*ta = rtw_rx_frame_ta\(skb->data, skb->len\);$/ { n++ } p && /^}/ { exit } END { print n + 0 }' "$core")
	m=$(awk '/^static sint fill_radiotap_hdr\(/ { p = 1 } p && /^\tu8 cur_ch = rtw_get_oper_ch\(padapter\);$/ { n++ } p && /^}/ { exit } END { print n + 0 }' "$core")
	x=$(awk '/^static sint fill_radiotap_hdr\(/ { p = 1 } p && /^\tu8 xfer_ch = GET_PRIMARY_ADAPTER\(padapter\)->recvpriv\.rx_walk_ch;$/ { n++ } p && /^}/ { exit } END { print n + 0 }' "$core")
	[ "$n" = 1 ] && [ "$m" = 1 ] && [ "$x" = 1 ] || {
		echo "rtw_recv.c: fill_radiotap_hdr() must take the transmitter address from the frame, and the channel from the frame's transfer and, where that has none, from the adapter ($n, $m, $x; want 1, 1, 1)"
		bad=1
	}
	# a frame whose channel was changed between its transfer and its delivery is counted once, where it goes on to the interfaces
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\tmemcpy\(ptr, hdr_buf, rt_len\);$/ { m = NR }
	     p && /^\tif \(rtw_mon_rx_ch_moved\(xfer_ch, cur_ch\)\)$/ { a = NR; na++ }
	     p && a && NR == a + 1 && /^\t\tatomic64_inc\(&precvpriv->mon_ch_changed\);$/ { b = NR }
	     p && /^\treturn _SUCCESS;$/ { r = NR }
	     p && /mon_ch_changed/ { nc++ }
	     p && /rtw_mon_rx_ch_moved\(/ { nm++ }
	     p && /^}/ { exit }
	     END { exit !(m && a > m && na == 1 && b && r > b && nc == 1 && nm == 1) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must count a frame whose channel was changed between its transfer and its delivery once (rx_mon_ch_changed), by rtw_mon_rx_ch_moved(), after its radiotap header is pushed"
		bad=1
	}

	# 2. one step for all the states, and what a radiotap header takes from an interface's result
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\trtw_mon_ampdu_step_all\(precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\), &mf, to,$/ { s = NR; ns++ }
	     p && s && NR == s + 1 && /^\t\t\t       rtw_mon_ampdu_reuse != 0, mo, mc\);$/ { s2 = NR }
	     p && !/^\t( \*|\/\*)/ && /rtw_mon_ampdu_step(_all)?\(/ { na++ }
	     p && /^\trtap\.rate = pattrib->data_rate;$/ { r = NR }
	     p && /^\t\trtw_mon_rtap_rule\(&rtap, &mo\[RTW_MON_AMPDU_VIF\]\);$/ { v = NR }
	     p && v && NR == v + 1 && /^\t\trt_len = rtw_rx_rtap_build\(&rtap, hdr_buf\);$/ { vb = NR }
	     p && /^\trtw_mon_rtap_rule\(&rtap, &mo\[hdr_if\]\);$/ { m = NR }
	     p && m && NR == m + 1 && /^\trt_len = rtw_rx_rtap_build\(&rtap, hdr_buf\);$/ { mb = NR }
	     p && /rtw_mon_rtap_rule\(/ { nr++ }
	     p && /rtw_rx_rtap_build\(/ { nb++ }
	     p && /rtap\.(have_bw|in_ampdu|bw|signal|chain_mask|chain_signal|have_signal|ampdu_ref|chan_freq|chan_band)( =| \|=|,)/ { nw++ }
	     p && v && /rtap\.[a-z_]+( =| \|=|,)/ { late++ }
	     p && /^}/ { exit }
	     END { exit !(s && ns == 1 && s2 && na == 1 && r > s2 && v > r && vb && m > vb && mb && nr == 2 && nb == 2 && !nw && !late) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must take the frame through rtw_mon_ampdu_step_all() once, with the states of all the interfaces and the ones that take it, and give each header what its interface's rule gave (rtw_mon_rtap_rule()), from nowhere else"
		bad=1
	}
	awk '/^static void rtw_mon_rtap_rule\(struct rtw_rx_rtap \*rtap, const struct rtw_mon_ampdu_out \*mo\)$/ { p = 1; next }
	     p && /^\trtap->have_bw = mo->have_phy;$/ { a = NR }
	     p && /^\trtap->in_ampdu = mo->in_ampdu;$/ { b = NR }
	     p && /^\trtap->bw = mo->phy\.bw;$/ { c = NR }
	     p && /^\trtap->signal = mo->phy\.signal;$/ { d = NR }
	     p && /^\trtap->chain_mask = mo->phy\.chain_mask;$/ { e = NR }
	     p && /^\t_rtw_memcpy\(rtap->chain_signal, mo->phy\.chain_signal, RTW_RX_RTAP_CHAINS\);$/ { f = NR }
	     p && /^\trtap->have_signal = rtap->have_bw && rtap->signal < 0;$/ { g = NR }
	     p && /^\trtap->ampdu_ref = mo->ref;$/ { h = NR }
	     p && /^\trtap->chan_freq = rtw_ch2freq\(mo->ch\);$/ { i = NR }
	     p && /^\trtap->chan_band = rtap->chan_freq >= 5000 \? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;$/ { j = NR }
	     p && /rtap->[a-z_]+( =| \|=|,)/ { nw++ }
	     p && /^}/ { exit }
	     END { exit !(a && b == a + 1 && c == b + 1 && d == c + 1 && e == d + 1 && f == e + 1 && g > f && h == g + 1 &&
			  i > h && j == i + 1 && nw == 10) }' "$core" || {
		echo "rtw_recv.c: rtw_mon_rtap_rule() must give radiotap bandwidth, signal, the per-chain signals, the A-MPDU mark and reference, the channel and the band of that channel from the rule's result, and nothing else"
		bad=1
	}
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /BUILD_BUG_ON\(RTW_RX_RTAP_CHAINS != RTW_MON_AMPDU_CHAINS\);/ { a = NR }
	     p && /BUILD_BUG_ON\(ETH_ALEN != RTW_MON_AMPDU_ALEN\);/ { b = NR }
	     p && /^}/ { exit }
	     END { exit !(a && b) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must hold the rule's sizes to radiotap's chains and to an address"
		bad=1
	}

	# 3. one writer: every line of code in the driver that names the state
	dirs=
	for d in core os_dep hal include; do
		[ -d "$root/$d" ] && dirs="$dirs $root/$d"
	done
	# shellcheck disable=SC2086
	all=$(grep -rhE '\bmon_ampdu\b' $dirs); rc=$?
	[ $rc -le 1 ] || {
		echo "grep failed over the driver tree (rc $rc): the count of uses is not known"
		return 1
	}
	n=$(printf '%s\n' "$all" | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -Evc '^$|^	struct rtw_mon_ampdu mon_ampdu\[RTW_MON_AMPDU_IFS\];$|^	rtw_mon_ampdu_step_all\(precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\), &mf, to,$|^			rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[RTW_MON_AMPDU_VIF\], mc\[RTW_MON_AMPDU_VIF\]\);$|^			rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[i\], mc\[i\]\);$')
	k=$(grep -c '^	struct rtw_mon_ampdu mon_ampdu\[RTW_MON_AMPDU_IFS\];$' "$hdr")
	[ "$n" = 0 ] && [ "$k" = 1 ] || {
		echo "the states (recv_priv.mon_ampdu) are used in $n place(s) the audit does not know, or are not a member of recv_priv once ($k)"
		bad=1
	}

	# 4. the counters: one writer, one reader, and each row its own counter
	awk '/^static inline void rtw_mon_ampdu_count\(struct recv_priv \*recvpriv, enum rtw_mon_ampdu_class c\)$/ { p = 1; next }
	     p && /^\tunsigned int which = rtw_mon_ampdu_counted\(c\);$/ { a = NR }
	     p && /^#ifndef CONFIG_PROC_DEBUG$/ { x = NR }
	     p && x && NR == x + 2 && /^\twhich &= ~RTW_MON_AMPDU_CNT_DEBUG;$/ { y = NR }
	     p && y && NR == y + 1 && /^#endif$/ { z = NR }
	     p && /which (&|\|)?=/ { nw++ }
	     p && /^#/ { np++ }
	     p && /^\tfor \(i = 0; which; i\+\+, which >>= 1\) \{$/ { b = NR }
	     p && b && NR == b + 1 && /^\t\tif \(which & 1\)$/ { c = NR }
	     p && c && NR == c + 1 && /^\t\t\tatomic64_add\(1, &recvpriv->mon_ampdu_cnt\[i\]\);$/ { d = NR }
	     p && /^}/ { exit }
	     END { exit !(a && x > a && y && z && b == z + 1 && c && d && nw == 2 && np == 2) }' "$hdr" || {
		echo "rtw_recv.h: rtw_mon_ampdu_count() must add one to each counter rtw_mon_ampdu_counted() names for the class, and to no other, and to the counters of the debug build's rows in a debug build only"
		bad=1
	}
	# shellcheck disable=SC2086
	all=$(grep -rhE 'mon_ampdu_cnt\b|rtw_mon_ampdu_count\(|rtw_mon_ampdu_read\(' $dirs); rc=$?
	[ $rc -le 1 ] || {
		echo "grep failed over the driver tree (rc $rc): the uses of the counters are not known"
		return 1
	}
	code=$(printf '%s\n' "$all" | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))')
	w=$(printf '%s\n' "$code" | grep -Ec '(->|[[:space:]])mon_ampdu_cnt\[')
	c=$(printf '%s\n' "$code" | grep -c 'rtw_mon_ampdu_count(')
	r=$(printf '%s\n' "$code" | grep -c 'rtw_mon_ampdu_read(')
	k=$(grep -c '^	atomic64_t	mon_ampdu_cnt\[RTW_MON_AMPDU_CNT_NUM\];$' "$hdr")
	g=$(grep -c '^	return (u64)atomic64_read(&recvpriv->mon_ampdu_cnt\[which\]);$' "$hdr")
	[ "$w" = 3 ] && [ "$c" = 2 ] && [ "$r" = 7 ] && [ "$k" = 1 ] && [ "$g" = 1 ] || {
		echo "the counters (recv_priv.mon_ampdu_cnt) are used in a place the audit does not know: named in $w lines (want 3: the member, the count, the read), counted from $c (want 2: rtw_mon_ampdu_count() and its one call), read from $r (want 7: rtw_mon_ampdu_read() and the six rows)"
		bad=1
	}
	for pair in head:HEAD:PPDUs:air hit:HIT:MPDUs:air orphan:ORPHAN:MPDUs:air orphan_burst:ORPHAN_BURST:PPDUs:air; do
		name=rx_mon_ampdu_${pair%%:*}; rest=${pair#*:}; id=${rest%%:*}; rest=${rest#*:}; unit=${rest%%:*}; dom=${rest#*:}
		n=$(grep -c "^RTW_STAT($name, counter, interface, $unit, $dom, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_$id))	" "$stats")
		m=$(grep -c "^RTW_STAT($name," "$stats")
		[ "$n" = 1 ] && [ "$m" = 1 ] || {
			echo "rtw_ethtool_stats.h: $name must be one row, a counter of the interface that is asked, in $unit, read from RTW_MON_AMPDU_CNT_$id"
			bad=1
		}
	done
	for pair in physt_nobw:PHYST_NOBW nophyst_single:NOPHYST_SINGLE; do
		name=rx_mon_${pair%%:*}; id=${pair#*:}
		n=$(awk -v want="RTW_STAT($name, counter, interface, frames, firmware, rtw_mon_ampdu_read(rx, RTW_MON_AMPDU_CNT_$id))" '
		     /^#ifdef CONFIG_PROC_DEBUG$/ { dbg = 1 } /^#endif$/ { dbg = 0 }
		     dbg && index($0, want "\t") == 1 { n++ }
		     END { print n + 0 }' "$stats")
		m=$(grep -c "^RTW_STAT($name," "$stats")
		[ "$n" = 1 ] && [ "$m" = 1 ] || {
			echo "rtw_ethtool_stats.h: $name must be one row of the debug build, a counter of the interface that is asked, read from RTW_MON_AMPDU_CNT_$id"
			bad=1
		}
	done

	# 5. the parameter: off unless asked, fixed at the load, one reader
	a=$(grep -c '^int rtw_mon_ampdu_reuse;$' "$osi")
	b=$(grep -c '^module_param(rtw_mon_ampdu_reuse, int, 0444);$' "$osi")
	# shellcheck disable=SC2086
	all=$(grep -rhE '\brtw_mon_ampdu_reuse\b' $dirs); rc=$?
	[ $rc -le 1 ] || {
		echo "grep failed over the driver tree (rc $rc): the uses of the parameter are not known"
		return 1
	}
	n=$(printf '%s\n' "$all" | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -Evc '^$|^int rtw_mon_ampdu_reuse;$|^module_param\(rtw_mon_ampdu_reuse, int, 0444\);$|^MODULE_PARM_DESC\(rtw_mon_ampdu_reuse, |^extern int rtw_mon_ampdu_reuse;$|^			       rtw_mon_ampdu_reuse != 0, mo, mc\);$|^RTW_STAT\(rx_mon_ampdu_orphan, ')
	[ "$a" = 1 ] && [ "$b" = 1 ] && [ "$n" = 0 ] || {
		echo "the parameter rtw_mon_ampdu_reuse must be defined once without a value (off: $a), read-only after the load ($b), and used by the rule's one call only ($n other uses)"
		bad=1
	}

	# 6. sessions: each frame's step runs on the state of its session, and every boundary of one starts a new one
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\tsmp_rmb\(\);$/ { r = NR; nr++ }
	     p && /rtw_mon_ampdu_begin\(/ { nb++ }
	     p && /mon_ampdu_session/ { ns++ }
	     p && /^\trtw_mon_ampdu_step_all\(precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\), &mf, to,$/ { s = NR }
	     # between the barrier and the step: comments and size checks only
	     p && r && !s && NR > r && !/^\t( \*|\/\*)/ && !/^\tBUILD_BUG_ON\(/ && !/rtw_mon_ampdu_step_all\(/ { other++ }
	     p && /^}/ { exit }
	     END { exit !(nr == 1 && !nb && ns == 1 && s > r && !other) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must step the states on the session it reads after a read barrier, once, with nothing read between (rtw_mon_ampdu_step_all() begins them)"
		bad=1
	}
	awk '/^static inline void rtw_mon_ampdu_new_session\(struct recv_priv \*recvpriv\)$/ { p = 1; next }
	     p && /^\tatomic_inc\(&recvpriv->mon_ampdu_session\);$/ { a = NR }
	     p && a && NR == a + 1 && /^\tsmp_mb\(\);$/ { b = NR }
	     p && /^}/ { exit }
	     END { exit !(a && b) }' "$hdr" || {
		echo "rtw_recv.h: rtw_mon_ampdu_new_session() must change the session number, then a full barrier"
		bad=1
	}
	k=$(grep -c '^	atomic_t	mon_ampdu_session;$' "$hdr")
	[ "$k" = 1 ] || {
		echo "rtw_recv.h: the session number must be a member of recv_priv once ($k)"
		bad=1
	}
	ios=$root/core/rtw_ioctl_set.c
	for fn in "$ios:^u8 rtw_set_802_11_infrastructure_mode\\(" "$osi:^int netdev_open\\(struct net_device \\*pnetdev\\)$" \
		  "$osi:^static int netdev_close\\(struct net_device \\*pnetdev\\)$" "$osi:^int netdev_vir_if_open\\(struct net_device \\*pnetdev\\)$" \
		  "$osi:^static int netdev_vir_if_close\\(struct net_device \\*pnetdev\\)$" "$osi:^u8 rtw_reset_drv_sw\\(_adapter \\*padapter\\)$"; do
		f=${fn%%:*} start=${fn#*:}
		# ENVIRON: awk -v would take the backslashes of the pattern for escapes
		n=$(START=$start awk '$0 ~ ENVIRON["START"] { p = 1 }
			p && /^\t+rtw_mon_ampdu_new_session\(&padapter->recvpriv\);$/ { n++; if (!m) s = 1 }
			p && /set_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);/ { m = 1 }
			p && /^}/ { exit }
			END { print (n == 1 && s) ? 1 : 0 }' "$f")
		[ "$n" = 1 ] || {
			echo "${f##*/}: the function at /$start/ must begin a monitor session once, before it sets monitor mode"
			bad=1
		}
	done

	# 7. a frame is counted only on its way to the interfaces; one dropped after the step is told to the rule
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /rtw_mon_ampdu_step_all\(/ { s = NR }
	     p && /^\tmemcpy\(ptr, hdr_buf, rt_len\);$/ { m = NR }
	     p && /^\tif \(to & RTW_MON_FCSFAIL_IF\)$/ { i = NR }
	     p && i && NR == i + 1 && /^\t\trtw_mon_ampdu_count\(precvpriv, mc\[RTW_MON_AMPDU_IF\]\);$/ { c = NR }
	     p && /rtw_mon_ampdu_count\(/ { nc++ }
	     p && /^\treturn _SUCCESS;$/ { r = NR; nr++ }
	     p && /^undelivered:$/ { u = NR }
	     p && u && /^\tfor \(i = 0; i < RTW_MON_AMPDU_IFS; i\+\+\) \{$/ { l = NR }
	     p && l && NR == l + 1 && /^\t\tif \(to & \(1u << i\)\)$/ { t = NR }
	     p && t && NR == t + 1 && /^\t\t\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[i\], mc\[i\]\);$/ { d = NR }
	     p && d && NR == d + 2 && /^\treturn _FAIL;$/ { e = NR }
	     p && /^\t\t\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[RTW_MON_AMPDU_VIF\], mc\[RTW_MON_AMPDU_VIF\]\);$/ { nv++ }
	     p && /rtw_mon_ampdu_undelivered\(/ { nu++ }
	     p && /return _FAIL;/ { nf++ }
	     p && /goto undelivered;/ { ng++ }
	     p && /^}/ { exit }
	     END { exit !(s && m > s && c > m && nc == 1 && nr == 1 && r == c + 1 && u > r && d && e && nv == 2 && nu == 3 && nf == 1 && ng == 2) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must count the frame once, where the adapter's interface takes it, after its radiotap header is pushed, and tell the rule of each interface of every drop after the step"
		bad=1
	}
	awk '/^int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)$/ { p = 1 }
	     p && /^\tif \(RTW_CANNOT_RUN\(padapter\)\) \{$/ { k = NR; nk++ }
	     p && /^\tto = rtw_mon_rx_to\(padapter, rframe->u\.hdr\.attrib\.crc_err\);$/ { t = NR }
	     p && /(^|[^_])to = / { nt++ }
	     p && /^\tif \(fill_radiotap_hdr\(padapter, rframe, \(u8 \*\)pskb, to, &vif_skb\) == _FAIL\) \{$/ { f = NR }
	     p && /^\tret = rtw_recv_monitor\(padapter, rframe, to, vif_skb\);$/ { r = NR }
	     p && /RTW_CANNOT_RUN/ { nc++ }
	     p && /^}/ { exit }
	     END { exit !(nk == 1 && nc == 1 && t > k && nt == 1 && f > t && r > f) }' "$core" || {
		echo "rtw_recv.c: recv_frame_monitor() must test the stopping adapter once, then ask once which interfaces take the frame, before the radiotap header and its count, and deliver by that answer"
		bad=1
	}

	# 8. which header each interface gets, and the vif's frame
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\tconst u8 both = RTW_MON_FCSFAIL_IF \| RTW_MON_FCSFAIL_VIF;$/ { b = NR }
	     p && /^\t\*vif_skb = NULL;$/ { z = NR }
	     p && /goto undelivered;/ && !g { g = NR }
	     p && /^\tBUILD_BUG_ON\(\(1u << RTW_MON_AMPDU_IF\) != RTW_MON_FCSFAIL_IF\);$/ { bi = NR }
	     p && /^\tBUILD_BUG_ON\(\(1u << RTW_MON_AMPDU_VIF\) != RTW_MON_FCSFAIL_VIF\);$/ { bv = NR }
	     p && /^\tvif_hdr = \(to & both\) == both && !rtw_mon_ampdu_out_eq\(&mo\[RTW_MON_AMPDU_IF\], &mo\[RTW_MON_AMPDU_VIF\]\);$/ { h = NR }
	     p && /vif_hdr = / { nh++ }
	     p && h && NR == h + 1 && /^\tif \(vif_hdr\) \{$/ { h1 = NR }
	     p && h1 && NR == h1 + 1 && /^\t\trtw_mon_rtap_rule\(&rtap, &mo\[RTW_MON_AMPDU_VIF\]\);$/ { h2 = NR }
	     p && h2 && NR == h2 + 2 && /^\t\tcopy = skb_copy_expand\(skb, rt_len, 0, GFP_ATOMIC\);$/ { h4 = NR }
	     p && h4 && NR == h4 + 1 && /^\t\tif \(copy\)$/ { h5 = NR }
	     p && h5 && NR == h5 + 1 && /^\t\t\tmemcpy\(skb_push\(copy, rt_len\), hdr_buf, rt_len\);$/ { h6 = NR }
	     p && h6 && NR == h6 + 1 && /^\t\telse$/ { h7 = NR }
	     p && h7 && NR == h7 + 1 && /rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[RTW_MON_AMPDU_VIF\]/ { h8 = NR }
	     p && /^\thdr_if = \(to & RTW_MON_FCSFAIL_IF\) \|\| !\(to & RTW_MON_FCSFAIL_VIF\) \? RTW_MON_AMPDU_IF : RTW_MON_AMPDU_VIF;$/ { i = NR }
	     p && /hdr_if = / { ni++ }
	     p && /^\tmemcpy\(ptr, hdr_buf, rt_len\);$/ { m = NR }
	     p && m && NR == m + 3 && /^\tif \(vif_hdr\) \{$/ { w = NR }
	     p && w && NR == w + 1 && /^\t\t\*vif_skb = copy;$/ { w1 = NR }
	     p && w1 && NR == w1 + 1 && /^\t\} else if \(\(to & both\) == both\) \{$/ { w2 = NR }
	     p && w2 && NR == w2 + 1 && /^\t\t\*vif_skb = skb_clone\(skb, GFP_ATOMIC\);$/ { w3 = NR }
	     p && w3 && NR == w3 + 1 && /^\t\tif \(!\*vif_skb\)$/ { w4 = NR }
	     p && w4 && NR == w4 + 1 && /rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[RTW_MON_AMPDU_VIF\]/ { w5 = NR }
	     p && /\*vif_skb = / { nv++ }
	     p && /^undelivered:$/ { u = NR }
	     p && u && /^\tif \(copy\)$/ { f = NR }
	     p && f && NR == f + 1 && /^\t\tdev_kfree_skb_any\(copy\);$/ { f1 = NR }
	     p && /^}/ { exit }
	     END { exit !(b && z && z < g && bi && bv && h && nh == 1 && h8 && i > h8 && ni == 1 && m > i && w5 && nv == 3 && f1) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must push the adapter's interface's header, or the vif's where the vif alone takes the frame, and where both take it give the vif a clone when the rules gave one header and a copy with its own, taken before the other goes in, when they did not"
		bad=1
	}
	awk '/^int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)$/ { p = 1 }
	     p && /^#else$/ { e = NR }
	     p && e && NR == e + 1 && /^\tif \(\(to & \(RTW_MON_FCSFAIL_IF \| RTW_MON_FCSFAIL_VIF\)\) == \(RTW_MON_FCSFAIL_IF \| RTW_MON_FCSFAIL_VIF\)\)$/ { a = NR }
	     p && a && NR == a + 1 && /^\t\tvif_skb = skb_clone\(pskb, GFP_ATOMIC\);$/ { c = NR }
	     p && c && NR == c + 1 && /^#endif$/ { d = NR }
	     p && /vif_skb = / { nv++ }
	     p && /^}/ { exit }
	     END { exit !(d && nv == 2) }' "$core" || {
		echo "rtw_recv.c: recv_frame_monitor() without a radiotap header must give the vif a clone where both interfaces take the frame, and only there"
		bad=1
	}
	return $bad
}

selftest() {
	t=$(mktemp -d) || exit 2
	trap 'rm -rf "$t"' EXIT
	fail=0 total=0
	src=$here/../..
	files="core/rtw_recv.c core/rtw_ioctl_set.c include/rtw_recv.h include/rtw_ethtool_stats.h os_dep/linux/recv_linux.c os_dep/linux/os_intfs.c"
	neg() { # neg <name> <file> <perl substitution>: the audit must fail on the changed tree
		total=$((total + 1))
		rm -rf "$t/core" "$t/include" "$t/os_dep"
		for f in $files; do mkdir -p "$t/$(dirname "$f")" && cp "$src/$f" "$t/$f" || exit 2; done
		perl -0pi -e "$3" "$t/$2"
		if cmp -s "$src/$2" "$t/$2"; then
			echo "STALE    $1: the pattern does not match $2"; fail=$((fail + 1)); return
		fi
		# caught only with a failure line of the audit (a rule it names: "<file>: ..." or "the
		# counters|parameter|states ..."); a grep that failed, or any other failure, is ABORTED
		out=$(audit "$t" 2>&1); rc=$?
		if [ "$rc" = 0 ]; then
			echo "SURVIVED $1"; fail=$((fail + 1))
		elif ! printf '%s\n' "$out" | grep -q '^grep failed ' &&
		     printf '%s\n' "$out" | grep -Eq '^([a-z_0-9]+\.[ch]: |the (counters|parameter|states) )'; then
			:
		else
			echo "ABORTED  $1 (rc $rc, no failure line of the audit: $(printf '%s\n' "$out" | head -1))"; fail=$((fail + 1))
		fi
	}
	# the scratch copy itself must pass, or every negative test would look caught
	for f in $files; do mkdir -p "$t/$(dirname "$f")" && cp "$src/$f" "$t/$f" || exit 2; done
	audit "$t" >/dev/null 2>&1 || { echo "the unchanged scratch copy fails the audit"; exit 2; }
	C=core/rtw_recv.c
	neg "every frame is told to the rule as one with a PHY status" $C 's/\tmf\.physt = pattrib->physt \? 1 : 0;/\tmf.physt = 1;/'
	neg "the bandwidth counts as known whatever the decode gave" $C 's/\tmf\.bw_known = pattrib->bw < CHANNEL_WIDTH_MAX;/\tmf.bw_known = 1;/'
	neg "every frame is told to the rule as aggregated" $C 's/\tmf\.paggr = pattrib->paggr \? 1 : 0;/\tmf.paggr = 1;/'
	neg "the rule is not told whether the FCS is wrong" $C 's/\tmf\.crc_err = pattrib->crc_err \? 1 : 0;\n//'
	neg "the rule is not told the transmitter address" $C 's/\tmf\.ta = ta;\n//'
	neg "the rule is not told the channel" $C 's/\tmf\.ch = rtw_mon_rx_ch\(xfer_ch, cur_ch\);\n//'
	neg "the rule is told the channel of the delivery, not of the frame's transfer" $C 's/\tmf\.ch = rtw_mon_rx_ch\(xfer_ch, cur_ch\);/\tmf.ch = cur_ch;/'
	neg "the rule is told the transfer's channel alone: a transfer without one names channel 0" $C 's/\tmf\.ch = rtw_mon_rx_ch\(xfer_ch, cur_ch\);/\tmf.ch = xfer_ch;/'
	neg "the transfer's channel is read from the interface's own receive state, which no walk writes" $C 's/\tu8 xfer_ch = GET_PRIMARY_ADAPTER\(padapter\)->recvpriv\.rx_walk_ch;/\tu8 xfer_ch = padapter->recvpriv.rx_walk_ch;/'
	neg "the transfer's channel is the channel of the delivery" $C 's/\tu8 xfer_ch = GET_PRIMARY_ADAPTER\(padapter\)->recvpriv\.rx_walk_ch;/\tu8 xfer_ch = rtw_get_oper_ch(padapter);/'
	MOVED='\tif \(rtw_mon_rx_ch_moved\(xfer_ch, cur_ch\)\)\n\t\tatomic64_inc\(&precvpriv->mon_ch_changed\);\n'
	neg "a frame whose channel was changed is not counted" $C "s/$MOVED//"
	neg "every frame is counted as one whose channel was changed" $C 's/\tif \(rtw_mon_rx_ch_moved\(xfer_ch, cur_ch\)\)\n(\t\tatomic64_inc\(&precvpriv->mon_ch_changed\);\n)/$1/'
	neg "a frame whose channel was changed is counted before its radiotap header is pushed" $C "s/$MOVED//; s/(\\trtap\\.rate = pattrib->data_rate;\\n)/\$1\\tif (rtw_mon_rx_ch_moved(xfer_ch, cur_ch))\\n\\t\\tatomic64_inc(\\&precvpriv->mon_ch_changed);\\n/"
	neg "a frame whose channel was changed is counted twice" $C "s/($MOVED)/\$1\$1/"
	neg "the rule is told the channel in place of the rate" $C 's/\tmf\.rate = pattrib->data_rate;/\tmf.rate = cur_ch;/'
	neg "the rule is not told the scrambler seed" $C 's/\tmf\.scrambler = pattrib->scrambler;\n//'
	neg "a frame without a PHY status is given a signal of its own" $C 's/\tif \(mf\.physt && mf\.bw_known\) \{\n(\t\tmf\.phy\.bw = pattrib->bw;)/\t{\n$1/'
	neg "the frame is described on top of what the stack held" $C 's/\t_rtw_memset\(&mf, 0, sizeof\(mf\)\);\n//'
	STEP='\trtw_mon_ampdu_step_all\(precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\), &mf, to,\n\t\t\t       rtw_mon_ampdu_reuse != 0, mo, mc\);\n'
	COUNT='\tif \(to & RTW_MON_FCSFAIL_IF\)\n\t\trtw_mon_ampdu_count\(precvpriv, mc\[RTW_MON_AMPDU_IF\]\);\n'
	neg "the frame is not taken through the rule" $C "s/$STEP//"
	neg "the frame is taken through the rule twice" $C "s/($STEP)/\$1\$1/"
	neg "the rule runs on the states of the primary adapter" $C 's/rtw_mon_ampdu_step_all\(precvpriv->mon_ampdu,/rtw_mon_ampdu_step_all(adapter_to_dvobj(padapter)->padapters[0]->recvpriv.mon_ampdu,/'
	neg "the rule is not told which interfaces take the frame" $C 's/(\(&precvpriv->mon_ampdu_session\), &mf, )to,/$1RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF,/'
	neg "the frame is taken through the rule and not counted" $C "s/$COUNT//"
	neg "the frame is counted on the primary adapter" $C 's/rtw_mon_ampdu_count\(precvpriv, mc\[RTW_MON_AMPDU_IF\]\);/rtw_mon_ampdu_count(\&adapter_to_dvobj(padapter)->padapters[0]->recvpriv, mc[RTW_MON_AMPDU_IF]);/'
	neg "the frame is counted by another class than the rule gave" $C 's/rtw_mon_ampdu_count\(precvpriv, mc\[RTW_MON_AMPDU_IF\]\);/rtw_mon_ampdu_count(precvpriv, RTW_MON_AMPDU_HIT);/'
	neg "the frame is counted by the vif's class" $C 's/rtw_mon_ampdu_count\(precvpriv, mc\[RTW_MON_AMPDU_IF\]\);/rtw_mon_ampdu_count(precvpriv, mc[RTW_MON_AMPDU_VIF]);/'
	neg "a frame the adapter's interface does not take is counted" $C 's/\tif \(to & RTW_MON_FCSFAIL_IF\)\n\t(\trtw_mon_ampdu_count\()/$1/'
	neg "the frame is counted before its radiotap header is pushed" $C "s/$COUNT//; s/(\\trt_len = rtw_rx_rtap_build\\(&rtap, hdr_buf\\);\\n\\n)/\$1\\trtw_mon_ampdu_count(precvpriv, mc[RTW_MON_AMPDU_IF]);\\n/"
	neg "a frame without room for its radiotap header is dropped behind the rule's back" $C 's/(headroom is too small\.\\n", __FILE__, __LINE__, __func__\);\n)\t\tgoto undelivered;/$1\t\treturn _FAIL;/'
	neg "a dropped first MPDU leaves its A-MPDU open" $C 's/\t\t\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[i\], mc\[i\]\);\n//'
	neg "the rule is told of a drop on the states of the primary adapter" $C 's/rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[i\], mc\[i\]\);/rtw_mon_ampdu_undelivered(\&adapter_to_dvobj(padapter)->padapters[0]->recvpriv.mon_ampdu[i], mc[i]);/'
	neg "a vif's copy there was no memory for leaves its A-MPDU open in the vif's state" $C 's/\t\telse\n\t\t\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[RTW_MON_AMPDU_VIF\], mc\[RTW_MON_AMPDU_VIF\]\);\n//'
	neg "a vif's clone there was no memory for leaves its A-MPDU open in the vif's state" $C 's/\t\tif \(!\*vif_skb\)\n\t\t\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[RTW_MON_AMPDU_VIF\], mc\[RTW_MON_AMPDU_VIF\]\);\n//'
	neg "a vif's clone there was no memory for is told to the adapter's interface's state" $C 's/(\t\tif \(!\*vif_skb\)\n\t\t\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu\[)RTW_MON_AMPDU_VIF\], mc\[RTW_MON_AMPDU_VIF\]/$1RTW_MON_AMPDU_IF], mc[RTW_MON_AMPDU_IF]/'
	neg "the vif's header is made from the adapter's interface's result" $C 's/\t\trtw_mon_rtap_rule\(&rtap, &mo\[RTW_MON_AMPDU_VIF\]\);/\t\trtw_mon_rtap_rule(\&rtap, \&mo[RTW_MON_AMPDU_IF]);/'
	neg "the skb always carries the adapter's interface's header" $C 's/\trtw_mon_rtap_rule\(&rtap, &mo\[hdr_if\]\);/\trtw_mon_rtap_rule(\&rtap, \&mo[RTW_MON_AMPDU_IF]);/'
	neg "the skb carries the vif's header wherever the vif takes the frame" $C 's/\thdr_if = [^\n]*;/\thdr_if = (to \& RTW_MON_FCSFAIL_VIF) ? RTW_MON_AMPDU_VIF : RTW_MON_AMPDU_IF;/'
	neg "the vif shares the adapter's interface's header where the rules gave two" $C 's/\tvif_hdr = [^\n]*;/\tvif_hdr = false;/'
	neg "the vif gets a copy wherever both take the frame" $C 's/(\tvif_hdr = \(to & both\) == both) && !rtw_mon_ampdu_out_eq\([^\n]*\);/$1;/'
	neg "the vif gets a copy where it does not take the frame" $C 's/\tvif_hdr = \(to & both\) == both && /\tvif_hdr = /'
	neg "the vif gets a clone where it does not take the frame" $C 's/\t\} else if \(\(to & both\) == both\) \{/\t} else if (to \& RTW_MON_FCSFAIL_IF) {/'
	neg "the vif's copy is taken after the other header went in" $C 's/(\tif \(vif_hdr\) \{\n\t\trtw_mon_rtap_rule.*?\n\t\}\n)(.*?\tmemcpy\(ptr, hdr_buf, rt_len\);\n)/$2$1/s'
	neg "the vif's copy is allocated by the guess of the context" $C 's/copy = skb_copy_expand\(skb, rt_len, 0, GFP_ATOMIC\);/copy = skb_copy_expand(skb, rt_len, 0, GFP_KERNEL);/'
	neg "the vif's clone is allocated by the guess of the context" $C 's/\*vif_skb = skb_clone\(skb, GFP_ATOMIC\);/*vif_skb = rtw_skb_clone(skb);/'
	neg "the vif's copy leaks where the frame is dropped" $C 's/\tif \(copy\)\n\t\tdev_kfree_skb_any\(copy\);\n//'
	neg "the vif's frame is left unset where the frame is dropped" $C 's/\t\*vif_skb = NULL;\n//'
	neg "the vif's copy is not handed on" $C 's/\t\t\*vif_skb = copy;\n/\t\tdev_kfree_skb_any(copy);\n/'
	neg "the interface bits of the rule are not held to the flags'" $C 's/\tBUILD_BUG_ON\(\(1u << RTW_MON_AMPDU_VIF\) != RTW_MON_FCSFAIL_VIF\);\n//'
	neg "the interfaces are asked a second time for the delivery" $C 's/(\t\/\* consumes rframe[^\n]*\n)/\tto = rtw_mon_rx_to(padapter, rframe->u.hdr.attrib.crc_err);\n$1/'
	neg "the delivery does not go by the rule's answer" $C 's/\tret = rtw_recv_monitor\(padapter, rframe, to, vif_skb\);/\tret = rtw_recv_monitor(padapter, rframe, RTW_MON_FCSFAIL_IF, vif_skb);/'
	neg "the radiotap header does not go by the delivery's answer" $C 's/fill_radiotap_hdr\(padapter, rframe, \(u8 \*\)pskb, to, &vif_skb\)/fill_radiotap_hdr(padapter, rframe, (u8 *)pskb, RTW_MON_FCSFAIL_IF, \&vif_skb)/'
	neg "without a radiotap header the vif gets a clone whatever it takes" $C 's/\tif \(\(to & \(RTW_MON_FCSFAIL_IF \| RTW_MON_FCSFAIL_VIF\)\) == \(RTW_MON_FCSFAIL_IF \| RTW_MON_FCSFAIL_VIF\)\)\n\t(\tvif_skb = skb_clone\(pskb, GFP_ATOMIC\);)/$1/'
	neg "without a radiotap header the vif gets nothing" $C 's/(#else\n)\tif \(\(to & \(RTW_MON_FCSFAIL_IF \| RTW_MON_FCSFAIL_VIF\)\)[^\n]*\n\t\tvif_skb = skb_clone\(pskb, GFP_ATOMIC\);\n/$1/'
	neg "a stopping adapter is tested after the rule counted the frame" $C 's/(\tif \(RTW_CANNOT_RUN\(padapter\)\) \{\n\t\tret = _FAIL;\n\t\trtw_rx_drop\(&padapter->recvpriv, RTW_RX_DROP_MON_STOPPED\);\n[^\n]*\n\t\tgoto exit;\n\t\}\n)//; s/(\t\/\* consumes rframe[^\n]*\n)/\tif (RTW_CANNOT_RUN(padapter)) {\n\t\tret = _FAIL;\n\t\trtw_rx_drop(\&padapter->recvpriv, RTW_RX_DROP_MON_STOPPED);\n\t\trtw_free_recvframe(rframe, pfree_recv_queue);\n\t\tgoto exit;\n\t}\n$1/'
	neg "a frame the stack refused is counted a second time" $C 's/(int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)\n\{\n)/$1\trtw_mon_ampdu_count(\&padapter->recvpriv, RTW_MON_AMPDU_ORPHAN);\n/'
	H=include/rtw_recv.h
	neg "the count moves every counter" $H 's/\t\tif \(which & 1\)\n(\t\t\tatomic64_add\(1, &recvpriv->mon_ampdu_cnt\[i\]\);)/$1/'
	neg "the count moves the first counter whatever the class" $H 's/atomic64_add\(1, &recvpriv->mon_ampdu_cnt\[i\]\);/atomic64_add(1, \&recvpriv->mon_ampdu_cnt[0]);/'
	neg "the count does not go by the rule" $H 's/\tunsigned int which = rtw_mon_ampdu_counted\(c\);/\tunsigned int which = 1u << c;/'
	neg "the counters of the debug build move in every build" $H 's/\twhich &= ~RTW_MON_AMPDU_CNT_DEBUG;\n//'
	neg "the counters of the debug build move in no build" $H 's/#ifndef CONFIG_PROC_DEBUG\n(\t\/\*[^\n]*\n\twhich &= ~RTW_MON_AMPDU_CNT_DEBUG;\n)#endif\n/$1/'
	neg "the counters of the debug build move only where their rows are not" $H 's/#ifndef CONFIG_PROC_DEBUG\n(\t\/\*[^\n]*\n\twhich &= ~RTW_MON_AMPDU_CNT_DEBUG;)/#ifdef CONFIG_PROC_DEBUG\n$1/'
	neg "a counter of every build is taken for one of the debug build" $H 's/\twhich &= ~RTW_MON_AMPDU_CNT_DEBUG;/\twhich \&= ~(RTW_MON_AMPDU_CNT_DEBUG | 1u);/'
	neg "a counter is reset from another file" os_dep/linux/recv_linux.c 's/\A/static void elsewhere(struct recv_priv *precvpriv)\n{\n\tatomic64_set(\&precvpriv->mon_ampdu_cnt[0], 0);\n}\n\n/'
	O=os_dep/linux/os_intfs.c
	neg "a match gets the first MPDU's fields by default" $O 's/^int rtw_mon_ampdu_reuse;$/int rtw_mon_ampdu_reuse = 1;/m'
	neg "the parameter can be written while frames flow" $O 's/^module_param\(rtw_mon_ampdu_reuse, int, 0444\);$/module_param(rtw_mon_ampdu_reuse, int, 0644);/m'
	neg "the rule is told to reuse whatever the parameter says" $C 's/rtw_mon_ampdu_reuse != 0, mo, mc\);/true, mo, mc);/'
	neg "the rule is told to reuse unless the parameter is set" $C 's/rtw_mon_ampdu_reuse != 0, mo, mc\);/rtw_mon_ampdu_reuse == 0, mo, mc);/'
	neg "the parameter is read a second time, for another decision" $C 's/(\trtap\.rate = pattrib->data_rate;\n)/$1\tif (rtw_mon_ampdu_reuse)\n\t\trtap.in_ampdu = mf.paggr;\n/'
	S=include/rtw_ethtool_stats.h
	neg "ethtool -S reports the first MPDUs as matches" $S 's/(RTW_STAT\(rx_mon_ampdu_hit,[^\n]*RTW_MON_AMPDU_CNT_)HIT\)\)/$1HEAD))/'
	neg "ethtool -S reports the orphans as runs of them" $S 's/(RTW_STAT\(rx_mon_ampdu_orphan,[^\n]*RTW_MON_AMPDU_CNT_)ORPHAN\)\)/$1ORPHAN_BURST))/'
	neg "ethtool -S reports the runs as orphans" $S 's/(RTW_STAT\(rx_mon_ampdu_orphan_burst,[^\n]*RTW_MON_AMPDU_CNT_)ORPHAN_BURST\)\)/$1ORPHAN))/'
	neg "ethtool -S reports the first MPDUs of the primary adapter on every interface" $S 's/(RTW_STAT\(rx_mon_ampdu_head,[^\n]*)rtw_mon_ampdu_read\(rx,/$1rtw_mon_ampdu_read(dev_rx,/'
	neg "the first MPDUs are called a count of the device" $S 's/RTW_STAT\(rx_mon_ampdu_head, counter, interface,/RTW_STAT(rx_mon_ampdu_head, counter, device,/'
	neg "the runs of orphans are counted in MPDUs" $S 's/RTW_STAT\(rx_mon_ampdu_orphan_burst, counter, interface, PPDUs,/RTW_STAT(rx_mon_ampdu_orphan_burst, counter, interface, MPDUs,/'
	neg "ethtool -S does not report the orphans" $S 's/RTW_STAT\(rx_mon_ampdu_orphan,[^\n]*\n//'
	neg "the orphans are reported twice" $S 's/(RTW_STAT\(rx_mon_ampdu_orphan,[^\n]*\n)/$1$1/'
	neg "the two counters of the debug build are each other's" $S 's/(RTW_STAT\(rx_mon_physt_nobw,[^\n]*RTW_MON_AMPDU_CNT_)PHYST_NOBW\)\)/$1NOPHYST_SINGLE))/'
	neg "a counter of the debug build is in every build" $S 's/(RTW_STAT\(rx_mon_nophyst_single,[^\n]*\n)(#endif\n)/$2$1/'
	neg "radiotap takes a bandwidth that is not the rule's" $C 's/\trtap->bw = mo->phy\.bw;/\trtap->bw = 0;/'
	neg "radiotap takes the signal from the frame, rule or not" $C 's/(\trtw_mon_rtap_rule\(&rtap, &mo\[hdr_if\]\);\n)/$1\trtap.signal = pattrib->phy_info.recv_signal_power;\n/'
	neg "radiotap marks every frame as known" $C 's/\trtap->have_bw = mo->have_phy;/\trtap->have_bw = 1;/'
	neg "radiotap marks every frame with a PHY status as part of an A-MPDU that was seen" $C 's/\trtap->in_ampdu = mo->in_ampdu;/\trtap->in_ampdu = mo->have_phy;/'
	neg "the per-chain signals are not taken from the rule" $C 's/\t_rtw_memcpy\(rtap->chain_signal, mo->phy\.chain_signal, RTW_RX_RTAP_CHAINS\);\n//'
	neg "the chain mask is not the rule's" $C 's/\trtap->chain_mask = mo->phy\.chain_mask;/\trtap->chain_mask = 0xf;/'
	neg "radiotap takes the channel the path is on, not the rule's" $C 's/(\trtw_mon_rtap_rule\(&rtap, &mo\[hdr_if\]\);\n)/$1\trtap.chan_freq = rtw_ch2freq(cur_ch);\n/'
	neg "the vif's header takes the channel the frame was described with, not the rule's" $C 's/(\t\trtw_mon_rtap_rule\(&rtap, &mo\[RTW_MON_AMPDU_VIF\]\);\n)/$1\t\trtap.chan_freq = rtw_ch2freq(mf.ch);\n/'
	neg "the channel is not the rule's" $C 's/\trtap->chan_freq = rtw_ch2freq\(mo->ch\);/\trtap->chan_freq = rtw_ch2freq(1);/'
	neg "the band is not the channel's" $C 's/\trtap->chan_band = rtap->chan_freq >= 5000 \? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;/\trtap->chan_band = RTW_RTAP_CHAN_2GHZ;/'
	neg "the channel is overwritten later in the function" $C 's/(\trtap\.rate = pattrib->data_rate;\n)/$1\trtap.chan_freq = rtw_ch2freq(cur_ch);\n/'
	neg "the A-MPDU reference is read from the state, not from the rule's result" $C 's/(\trtw_mon_rtap_rule\(&rtap, &mo\[hdr_if\]\);\n)/$1\trtap.ampdu_ref = precvpriv->mon_ampdu[RTW_MON_AMPDU_IF].ref;\n/'
	neg "the A-MPDU reference is not the rule's" $C 's/\trtap->ampdu_ref = mo->ref;/\trtap->ampdu_ref = 0;/'
	neg "a field of the rule is overwritten later in the function" $C 's/(\trtap\.rate = pattrib->data_rate;\n)/$1\trtap.signal = pattrib->phy_info.recv_signal_power;\n/'
	neg "the rule's helper writes a field that is not the rule's" $C 's/(\trtap->signal = mo->phy\.signal;\n)/$1\trtap->rate = 0;\n/'
	neg "the state is reset from another function of rtw_recv.c" $C 's/(int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)\n\{\n)/$1\tpadapter->recvpriv.mon_ampdu[0].valid = 0;\n/'
	neg "the state is written from another file" os_dep/linux/recv_linux.c 's/\A/static void elsewhere(struct recv_priv *precvpriv)\n{\n\tprecvpriv->mon_ampdu[0].valid = 0;\n}\n\n/'
	neg "the sizes of the rule are not held to radiotap's" $C 's/\t\tBUILD_BUG_ON\(RTW_RX_RTAP_CHAINS != RTW_MON_AMPDU_CHAINS\);\n//'
	neg "the state is used elsewhere, by a statement that starts with a dereference" core/rtw_recv.c 's/\z/\nstatic void elsewhere(struct recv_priv *precvpriv)\n{\n\t*&precvpriv->mon_ampdu[0].valid = 0;\n}\n/'
	neg "a frame of a new session finds the A-MPDU of the one before" $C 's/\(u32\)atomic_read\(&precvpriv->mon_ampdu_session\), &mf, to,/0, \&mf, to,/'
	BAR='(is read after the monitor mode this frame was taken for\.\n\t \*\/\n)\tsmp_rmb\(\);\n'
	neg "the session number is read without the barrier after the mode" $C "s/$BAR/\$1/"
	neg "the session number is read before the barrier" $C "s/$BAR(.*?)(\\trtw_mon_ampdu_step_all\\([^\\n]*\\n[^\\n]*\\n)/\$1\$2\$3\\tsmp_rmb();\\n/s"
	neg "the states are begun on their own as well" $C "s/($BAR)/\$1\\trtw_mon_ampdu_begin(\\&precvpriv->mon_ampdu[0], (u32)atomic_read(\\&precvpriv->mon_ampdu_session));\\n/"
	neg "the session state is written from another place" $C 's/(int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)\n\{\n)/$1\trtw_mon_ampdu_begin(\&padapter->recvpriv.mon_ampdu[0], 0);\n/'
	neg "a new session number is not ordered before the mode" $H 's/(\tatomic_inc\(&recvpriv->mon_ampdu_session\);\n)\tsmp_mb\(\);\n/$1/'
	neg "a new session does not change the number" $H 's/\tatomic_inc\(&recvpriv->mon_ampdu_session\);\n//'
	I=core/rtw_ioctl_set.c
	neg "a mode change begins no session" $I 's/\t\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n//'
	neg "a mode change begins its session after it set monitor mode" $I 's/\t\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n//; s/(\t\t\tset_fwstate\(pmlmepriv, WIFI_MONITOR_STATE\);\n)/$1\t\trtw_mon_ampdu_new_session(\&padapter->recvpriv);\n/'
	neg "up begins no session" $O 's/\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n(\t_enter_critical_mutex_lock\(&\(adapter_to_dvobj\(padapter\)->hw_init_mutex\), NULL\);\n#ifdef CONFIG_NEW_NETDEV_HDL)/$1/'
	neg "up of a second interface begins no session" $O 's/\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n(\t_enter_critical_mutex_lock\(&\(adapter_to_dvobj\(padapter\)->hw_init_mutex\), NULL\);\n\tret = _netdev_vir_if_open)/$1/'
	neg "down ends no session" $O 's/(\tRTW_INFO\(FUNC_NDEV_FMT" , bup=%d\\n", FUNC_NDEV_ARG\(pnetdev\), padapter->bup\);\n[^\n]*\n)\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n(#ifndef CONFIG_PLATFORM_INTEL_BYT)/$1$2/'
	neg "down of a second interface ends no session" $O 's/\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n(\n\tif \(pnetdev\)\n\t\trtw_netif_stop_queue)/$1/'
	neg "a reset of the driver's state begins no session" $O 's/(\tpadapter->recvpriv\.rx_pkts = 0;\n)\trtw_mon_ampdu_new_session\(&padapter->recvpriv\);\n/$1/'
	echo "mon-ampdu-test: $((total - fail)) of $total negative tests fail the audit"
	[ "$fail" -eq 0 ]
}

case ${1:-} in
--selftest) selftest ;;
*) audit "${ROOT:-$here/../..}" && echo "mon-ampdu-test: the monitor delivery path uses the rule, and nothing else writes its state" ;;
esac
