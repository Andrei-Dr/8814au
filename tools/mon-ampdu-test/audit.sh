#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the monitor delivery path stops using the rule of
# include/rtw_mon_ampdu.h the way main.c tests it:
#   1. fill_radiotap_hdr() describes the frame to the rule from the frame's
#      own RX descriptor and PHY status: whether it has a PHY status, whether
#      that gave a bandwidth, whether it is aggregated, whether its FCS is
#      wrong, its transmitter address, channel, rate and scrambler seed, and
#      its own bandwidth and signal only when it has a PHY status with a
#      bandwidth;
#   2. it takes the frame through the rule once, with the interface's state,
#      and the radiotap header takes bandwidth, signal, the per-chain signals,
#      the A-MPDU mark, the A-MPDU reference and the channel from the rule's
#      result and from nowhere else;
#   3. the state has one writer: nothing else in the driver names it;
#   4. the frame is counted by the class the rule gave it, once, on the
#      interface whose state the rule ran on; the counters are written by
#      that count and read by ethtool -S only, and each row of
#      rtw_ethtool_stats.h reads the counter of its own name, of the
#      interface that is asked; the counters of the rows a debug build only
#      has move in a debug build only;
#   5. a match gets the fields of the first MPDU only when the user asked:
#      the rule is told the module parameter rtw_mon_ampdu_reuse, which is
#      off by default, cannot be written after the load, and is read nowhere
#      else;
#   6. each step runs on the state of the frame's monitor session
#      (rtw_mon_ampdu_begin(), the number read after a read barrier), and
#      every boundary of a session changes the number before it changes the
#      mode: a mode change, open and close of either kind of interface, and
#      rtw_reset_drv_sw();
#   7. a frame is counted only once nothing but the stack stands between it
#      and the interfaces: after its radiotap header is pushed, with the
#      stopping adapter tested before; a frame dropped after the step is
#      told to the rule (rtw_mon_ampdu_undelivered()).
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
	     p && /^\tmf\.ch = cur_ch;$/ { e = NR }
	     p && /^\tmf\.rate = pattrib->data_rate;$/ { f = NR }
	     p && /^\tmf\.scrambler = pattrib->scrambler;$/ { g = NR }
	     p && /^\tif \(mf\.physt && mf\.bw_known\) \{$/ { h = NR }
	     p && /^\t\tmf\.phy\.bw = pattrib->bw;$/ { i = NR }
	     p && /^\t\tmf\.phy\.signal = pattrib->phy_info\.recv_signal_power;$/ { j = NR }
	     p && /^\t\tmf\.phy\.chain_mask = rtw_chain_signal_pick\(pattrib->data_rate,$/ { k = NR }
	     p && /pattrib->phy_info\.rx_pwr, mf\.phy\.chain_signal\);$/ { l = NR }
	     p && /rtw_mon_ampdu_step\(/ { s = NR }
	     p && /mf\./ { n++ }
	     p && /^}/ { exit }
	     END { exit !(z && a > z && b == a + 1 && c == b + 1 && x == c + 1 && d == x + 1 && e == d + 1 && f == e + 1 && g == f + 1 &&
			  h == g + 1 && i == h + 1 && j == i + 1 && k > j && l == k + 2 && s > l && n == 13) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must tell the rule of the frame from the frame's own descriptor and PHY status, and of its own bandwidth and signal only when it has them"
		bad=1
	}
	n=$(awk '/^static sint fill_radiotap_hdr\(/ { p = 1 } p && /^\tconst u8 \*ta = rtw_rx_frame_ta\(skb->data, skb->len\);$/ { n++ } p && /^}/ { exit } END { print n + 0 }' "$core")
	m=$(awk '/^static sint fill_radiotap_hdr\(/ { p = 1 } p && /^\tu8 cur_ch = rtw_get_oper_ch\(padapter\);$/ { n++ } p && /^}/ { exit } END { print n + 0 }' "$core")
	[ "$n" = 1 ] && [ "$m" = 1 ] || {
		echo "rtw_recv.c: fill_radiotap_hdr() must take the transmitter address from the frame and the channel from the adapter ($n, $m; want 1, 1)"
		bad=1
	}

	# 2. one step, and what the radiotap header takes from it
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\tmc = rtw_mon_ampdu_step\(&precvpriv->mon_ampdu, &mf, rtw_mon_ampdu_reuse != 0, &mo\);$/ { s = NR; ns++ }
	     p && /rtw_mon_ampdu_step\(/ { na++ }
	     p && /^\trtap\.have_bw = mo\.have_phy;$/ { a = NR }
	     p && /^\trtap\.in_ampdu = mo\.in_ampdu;$/ { b = NR }
	     p && /^\trtap\.bw = mo\.phy\.bw;$/ { c = NR }
	     p && /^\trtap\.signal = mo\.phy\.signal;$/ { d = NR }
	     p && /^\trtap\.chain_mask = mo\.phy\.chain_mask;$/ { e = NR }
	     p && /^\t_rtw_memcpy\(rtap\.chain_signal, mo\.phy\.chain_signal, RTW_RX_RTAP_CHAINS\);$/ { f = NR }
	     p && /^\trtap\.have_signal = rtap\.have_bw && rtap\.signal < 0;$/ { g = NR }
	     p && /^\trtap\.ampdu_ref = mo\.ref;$/ { h = NR }
	     p && /rtap\.(have_bw|in_ampdu|bw|signal|chain_mask|chain_signal|have_signal|ampdu_ref)( =|,)/ { nw++ }
	     p && /^}/ { exit }
	     END { exit !(s && ns == 1 && na == 1 && a == s + 1 && b == a + 1 && c == b + 1 && d == c + 1 && e == d + 1 && f == e + 1 &&
			  g > f && h == g + 1 && nw == 8) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must take the frame through rtw_mon_ampdu_step() once, with the interface's state, and give radiotap what the rule gave, from nowhere else"
		bad=1
	}
	n=$(awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
		 p && /rtw_mon_ampdu_step\(/ { s = NR }
		 p && s && /^\trtap\.chan_freq = rtw_ch2freq\(mo\.ch\);$/ { a++ }
		 p && /rtap\.chan_freq( =|,)/ { b++ }
		 p && /^\trtap\.chan_band = rtap\.chan_freq >= 5000 \? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;$/ { c++ }
		 p && /rtap\.chan_band( =|,)/ { d++ }
		 p && /^}/ { exit }
		 END { print a + 0, b + 0, c + 0, d + 0 }' "$core")
	[ "$n" = "1 1 1 1" ] || {
		echo "rtw_recv.c: fill_radiotap_hdr() must give radiotap the rule's channel, after the step, and the band of that channel, from nowhere else ($n; want 1 1 1 1)"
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
	n=$(printf '%s\n' "$all" | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -Evc '^$|^	struct rtw_mon_ampdu mon_ampdu;$|^	mc = rtw_mon_ampdu_step\(&precvpriv->mon_ampdu, &mf, rtw_mon_ampdu_reuse != 0, &mo\);$|^	rtw_mon_ampdu_begin\(&precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\)\);$|^	rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu, mc\);$')
	k=$(grep -c '^	struct rtw_mon_ampdu mon_ampdu;$' "$hdr")
	[ "$n" = 0 ] && [ "$k" = 1 ] || {
		echo "the state (recv_priv.mon_ampdu) is used in $n place(s) the audit does not know, or is not a member of recv_priv once ($k)"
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
	n=$(printf '%s\n' "$all" | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -Evc '^$|^int rtw_mon_ampdu_reuse;$|^module_param\(rtw_mon_ampdu_reuse, int, 0444\);$|^MODULE_PARM_DESC\(rtw_mon_ampdu_reuse, |^extern int rtw_mon_ampdu_reuse;$|^	mc = rtw_mon_ampdu_step\(&precvpriv->mon_ampdu, &mf, rtw_mon_ampdu_reuse != 0, &mo\);$|^RTW_STAT\(rx_mon_ampdu_orphan, ')
	[ "$a" = 1 ] && [ "$b" = 1 ] && [ "$n" = 0 ] || {
		echo "the parameter rtw_mon_ampdu_reuse must be defined once without a value (off: $a), read-only after the load ($b), and used by the rule's one call only ($n other uses)"
		bad=1
	}

	# 6. sessions: each frame's step runs on the state of its session, and every boundary of one starts a new one
	awk '/^static sint fill_radiotap_hdr\(/ { p = 1 }
	     p && /^\tsmp_rmb\(\);$/ { r = NR }
	     p && /^\trtw_mon_ampdu_begin\(&precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\)\);$/ { b = NR; nb++ }
	     p && /rtw_mon_ampdu_step\(/ { s = NR }
	     p && /^}/ { exit }
	     END { exit !(nb == 1 && r && b == r + 1 && s > b) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must begin the state on the session it reads after a read barrier, once, before the step"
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
	     p && /rtw_mon_ampdu_step\(/ { s = NR }
	     p && /^\tmemcpy\(ptr, hdr_buf, rt_len\);$/ { m = NR }
	     p && /^\trtw_mon_ampdu_count\(precvpriv, mc\);$/ { c = NR; nc++ }
	     p && /^\treturn _SUCCESS;$/ { r = NR; nr++ }
	     p && /^undelivered:$/ { u = NR }
	     p && u && NR == u + 2 && /^\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu, mc\);$/ { d = NR }
	     p && d && NR == d + 1 && /^\treturn _FAIL;$/ { e = NR }
	     p && /return _FAIL;/ { nf++ }
	     p && /goto undelivered;/ { ng++ }
	     p && /^}/ { exit }
	     END { exit !(s && m > s && nc == 1 && c == m + 3 && nr == 1 && r == c + 1 && u > r && d && e && nf == 1 && ng == 2) }' "$core" || {
		echo "rtw_recv.c: fill_radiotap_hdr() must count the frame once, after its radiotap header is pushed, and tell the rule of every drop after the step"
		bad=1
	}
	awk '/^int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)$/ { p = 1 }
	     p && /^\tif \(RTW_CANNOT_RUN\(padapter\)\) \{$/ { k = NR; nk++ }
	     p && /fill_radiotap_hdr\(padapter, rframe, / { f = NR }
	     p && /^\tret = rtw_recv_monitor\(padapter, rframe\);$/ { r = NR }
	     p && /RTW_CANNOT_RUN/ { nc++ }
	     p && /^}/ { exit }
	     END { exit !(nk == 1 && nc == 1 && f > k && r > f) }' "$core" || {
		echo "rtw_recv.c: recv_frame_monitor() must test the stopping adapter once, before the radiotap header and its count"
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
		if audit "$t" >/dev/null 2>&1; then echo "SURVIVED $1"; fail=$((fail + 1)); fi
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
	neg "the rule is not told the channel" $C 's/\tmf\.ch = cur_ch;\n//'
	neg "the rule is told the channel in place of the rate" $C 's/\tmf\.rate = pattrib->data_rate;/\tmf.rate = cur_ch;/'
	neg "the rule is not told the scrambler seed" $C 's/\tmf\.scrambler = pattrib->scrambler;\n//'
	neg "a frame without a PHY status is given a signal of its own" $C 's/\tif \(mf\.physt && mf\.bw_known\) \{\n(\t\tmf\.phy\.bw = pattrib->bw;)/\t{\n$1/'
	neg "the frame is described on top of what the stack held" $C 's/\t_rtw_memset\(&mf, 0, sizeof\(mf\)\);\n//'
	neg "the frame is not taken through the rule" $C 's/\tmc = rtw_mon_ampdu_step\(&precvpriv->mon_ampdu, &mf, rtw_mon_ampdu_reuse != 0, &mo\);\n//'
	neg "the frame is taken through the rule twice" $C 's/(\tmc = rtw_mon_ampdu_step\(&precvpriv->mon_ampdu, &mf, rtw_mon_ampdu_reuse != 0, &mo\);\n)/$1$1/'
	neg "the rule runs on the state of the primary adapter" $C 's/rtw_mon_ampdu_step\(&precvpriv->mon_ampdu, &mf, rtw_mon_ampdu_reuse != 0, &mo\);/rtw_mon_ampdu_step(\&adapter_to_dvobj(padapter)->padapters[0]->recvpriv.mon_ampdu, \&mf, rtw_mon_ampdu_reuse != 0, \&mo);/'
	neg "the frame is taken through the rule and not counted" $C 's/\trtw_mon_ampdu_count\(precvpriv, mc\);\n//'
	neg "the frame is counted on the primary adapter" $C 's/rtw_mon_ampdu_count\(precvpriv, mc\);/rtw_mon_ampdu_count(\&adapter_to_dvobj(padapter)->padapters[0]->recvpriv, mc);/'
	neg "the frame is counted by another class than the rule gave" $C 's/rtw_mon_ampdu_count\(precvpriv, mc\);/rtw_mon_ampdu_count(precvpriv, RTW_MON_AMPDU_HIT);/'
	neg "the frame is counted before its radiotap header is pushed" $C 's/\trtw_mon_ampdu_count\(precvpriv, mc\);\n//; s/(\trt_len = rtw_rx_rtap_build\(&rtap, hdr_buf\);\n)/$1\trtw_mon_ampdu_count(precvpriv, mc);\n/'
	neg "a frame without room for its radiotap header is dropped behind the rule's back" $C 's/(headroom is too small\.\\n", __FILE__, __LINE__, __func__\);\n)\t\tgoto undelivered;/$1\t\treturn _FAIL;/'
	neg "a dropped first MPDU leaves its A-MPDU open" $C 's/\trtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu, mc\);\n//'
	neg "the rule is told of a drop on the state of the primary adapter" $C 's/rtw_mon_ampdu_undelivered\(&precvpriv->mon_ampdu, mc\);/rtw_mon_ampdu_undelivered(\&adapter_to_dvobj(padapter)->padapters[0]->recvpriv.mon_ampdu, mc);/'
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
	neg "the rule is told to reuse whatever the parameter says" $C 's/&mf, rtw_mon_ampdu_reuse != 0, &mo\);/\&mf, true, \&mo);/'
	neg "the rule is told to reuse unless the parameter is set" $C 's/&mf, rtw_mon_ampdu_reuse != 0, &mo\);/\&mf, rtw_mon_ampdu_reuse == 0, \&mo);/'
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
	neg "radiotap takes the frame's own bandwidth, not the rule's" $C 's/\trtap\.bw = mo\.phy\.bw;/\trtap.bw = mf.phy.bw;/'
	neg "radiotap takes the signal from the frame, rule or not" $C 's/\trtap\.signal = mo\.phy\.signal;/\trtap.signal = pattrib->phy_info.recv_signal_power;/'
	neg "radiotap marks every frame as known" $C 's/\trtap\.have_bw = mo\.have_phy;/\trtap.have_bw = 1;/'
	neg "radiotap marks every aggregated frame as part of an A-MPDU that was seen" $C 's/\trtap\.in_ampdu = mo\.in_ampdu;/\trtap.in_ampdu = mf.paggr;/'
	neg "the per-chain signals are not taken from the rule" $C 's/\t_rtw_memcpy\(rtap\.chain_signal, mo\.phy\.chain_signal, RTW_RX_RTAP_CHAINS\);\n//'
	neg "the chain mask is the frame's own" $C 's/\trtap\.chain_mask = mo\.phy\.chain_mask;/\trtap.chain_mask = mf.phy.chain_mask;/'
	neg "radiotap takes the channel the path is on, not the rule's" $C 's/\trtap\.chan_freq = rtw_ch2freq\(mo\.ch\);/\trtap.chan_freq = rtw_ch2freq(cur_ch);/'
	neg "radiotap takes the channel the frame was described with, not the rule's" $C 's/\trtap\.chan_freq = rtw_ch2freq\(mo\.ch\);/\trtap.chan_freq = rtw_ch2freq(mf.ch);/'
	neg "the band is the adapter's, not the channel's" $C 's/\trtap\.chan_band = rtap\.chan_freq >= 5000 \? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;/\trtap.chan_band = pHalData->current_band_type == BAND_ON_5G ? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;/'
	neg "the channel is overwritten later in the function" $C 's/(\trtap\.rate = pattrib->data_rate;\n)/$1\trtap.chan_freq = rtw_ch2freq(cur_ch);\n/'
	neg "the A-MPDU reference is read from the state, not from the rule's result" $C 's/\trtap\.ampdu_ref = mo\.ref;/\trtap.ampdu_ref = precvpriv->mon_ampdu.ref;/'
	neg "a field of the rule is overwritten later in the function" $C 's/(\trtap\.rate = pattrib->data_rate;\n)/$1\trtap.signal = pattrib->phy_info.recv_signal_power;\n/'
	neg "the state is reset from another function of rtw_recv.c" $C 's/(int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)\n\{\n)/$1\tpadapter->recvpriv.mon_ampdu.valid = 0;\n/'
	neg "the state is written from another file" os_dep/linux/recv_linux.c 's/\A/static void elsewhere(struct recv_priv *precvpriv)\n{\n\tprecvpriv->mon_ampdu.valid = 0;\n}\n\n/'
	neg "the sizes of the rule are not held to radiotap's" $C 's/\t\tBUILD_BUG_ON\(RTW_RX_RTAP_CHAINS != RTW_MON_AMPDU_CHAINS\);\n//'
	neg "the state is used elsewhere, by a statement that starts with a dereference" core/rtw_recv.c 's/\z/\nstatic void elsewhere(struct recv_priv *precvpriv)\n{\n\t*&precvpriv->mon_ampdu.valid = 0;\n}\n/'
	neg "a frame of a new session finds the A-MPDU of the one before" $C 's/\trtw_mon_ampdu_begin\(&precvpriv->mon_ampdu, \(u32\)atomic_read\(&precvpriv->mon_ampdu_session\)\);\n//'
	neg "the session number is read without the barrier after the mode" $C 's/\tsmp_rmb\(\);\n(\trtw_mon_ampdu_begin\()/$1/'
	neg "the state is begun after the step" $C 's/(\trtw_mon_ampdu_begin\([^\n]*\n)([^\n]*\n)(\tmc = rtw_mon_ampdu_step[^\n]*\n)/$2$3$1/'
	neg "the session state is written from another place" $C 's/(int recv_frame_monitor\(_adapter \*padapter, union recv_frame \*rframe\)\n\{\n)/$1\trtw_mon_ampdu_begin(\&padapter->recvpriv.mon_ampdu, 0);\n/'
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
