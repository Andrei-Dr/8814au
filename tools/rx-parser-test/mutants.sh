#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one guard at a time from a scratch
# copy of the parser, rebuild, and require the test run to fail (a failed
# check or a sanitizer report). A mutant that survives means that guard is
# not tested; a pattern that no longer matches the source is an error too,
# so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${PARSER_INC:-../../include}
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep/linux}
hal=${HALCOM:-../../hal}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
iters=${MUTANT_ITERS:-3000}
# MUTANT_ONLY=<text>: run only the entries whose name holds it (a new guard's
# own mutants, in seconds); the full list stays the proof
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line:
#  - the tests' (t.h:17 prints "FAIL <file>:<line>: <check>: ..."; the file is
#    a path for test_txkey.c, which is built from the scratch copy);
#  - the source checks' (nokey_sites.awk:34, ibss_sites.awk:34,
#    grpmic_sites.awk:34, key_sites.awk:73 and Makefile:66 print
#    "FAIL <name>-sites: ..."; the rules of "make wiring" in the Makefile,
#    call_sites.awk:18 and br_sites.awk:31 print "wiring: ...");
#  - a sanitizer report: the tests are built with -fsanitize (Makefile:31),
#    and many mutants here remove a length or bound check, which only the
#    address sanitizer sees on the exact-length buffers of t.h:42
MV_FAIL='^FAIL [^:]+:[0-9]+: |^FAIL (nokey|ibss|grpmic|key|pn)-sites: |^wiring: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# The scratch copy: every header the tests include and every source file the
# build or the source checks ("make wiring") read.
scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtl8814a_rxparse.h "$inc"/rtw_rx_frame.h "$inc"/rtw_rx_mon_walk.h "$inc"/rtw_rx_radiotap.h "$inc"/rtw_rx_quality.h "$inc"/rtw_rx_pn.h "$inc"/rtw_tx_key.h "$inc"/rtw_rx_msdu.h "$inc"/rtw_rx_ie.h "$inc"/rtl8814a_recv.h "$inc"/rtw_rx_agg.h "$inc"/rtw_pppoe_tag.h "$inc"/rtw_br_frame.h "$inc"/rtw_pmf.h "$inc"/rtw_memneq.h "$inc"/wlan_bssdef.h "$inc"/rtw_security.h "$inc"/wifi.h "$inc"/ieee80211.h "$inc"/basic_types.h "$inc"/rtw_ht.h "$inc"/rtw_vht.h "$inc"/rtw_rf.h "$inc"/osdep_service.h "$core"/rtw_security.c "$core"/rtw_ieee80211.c "$core"/rtw_vht.c "$core"/rtw_recv.c "$core"/rtw_br_ext.c "$core"/rtw_mlme_ext.c "$core"/rtw_xmit.c "$core"/rtw_sta_mgt.c "$core"/rtw_debug.c "$core"/rtw_mlme.c "$core"/rtw_cmd.c "$core"/rtw_ioctl_set.c "$core"/rtw_tdls.c "$core"/rtw_ap.c "$osdep"/ioctl_cfg80211.c "$osdep"/ioctl_linux.c "$osdep"/mlme_linux.c "$osdep"/usb_ops_linux.c test_txkey.c "$tmp"/ || exit 2
	mkdir "$tmp"/cmn_info && cp "$inc"/cmn_info/rtw_sta_info.h "$tmp"/cmn_info/ || exit 2
	cp "$osdep"/recv_linux.c "$hal"/hal_com.c "$tmp"/ || exit 2
}
# a removed guard may leave a variable unused: warnings are not the point here
build() {
	rm -f ccmp_extract.h getters_extract.h wep_extract.h keys_extract.h bip_extract.h michael_extract.h mic_hdr_extract.h
	make -s OUT="$tmp/t" PARSER_INC="$tmp" CORE="$tmp" TXKEY_SRC="$tmp/test_txkey.c" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1
}
# the source checks of "make check" count as part of the run
passes() {
	make -s CORE="$tmp" OSDEP="$tmp" HALCOM="$tmp" wiring >"$tmp/run.log" 2>&1 &&
	sh -c '"$0" "$1" >>"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null
}

# The copy as it stands has to pass before anything is removed from it: a
# copy that fails by itself (a file the checks read and the copy lacks) would
# count every mutant as killed.
scratch
if ! build || ! passes; then
	echo "the scratch copy fails without a mutation (see $tmp/build.log and $tmp/run.log): no mutant below would prove anything"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	case $file in test_*.c) orig=$file ;; ioctl_cfg80211.c|ioctl_linux.c|mlme_linux.c|recv_linux.c|usb_ops_linux.c) orig=$osdep/$file ;; hal_com.c) orig=$hal/$file ;; *.c) orig=$core/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	if ! build; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

P=rtl8814a_rxparse.h
mutant "length chain not checked against the transfer" $P \
	's/pkt_len == 0 \|\| pkt_offset > agg->remain/pkt_len == 0/'
mutant "zero length accepted" $P \
	's/pkt_len == 0 \|\| pkt_offset > agg->remain/pkt_offset > agg->remain/'
mutant "remainder of one descriptor parsed" $P \
	's/agg->remain <= RTL8814A_RXD_SIZE/agg->remain < RTL8814A_RXD_SIZE/'
mutant "step past the transfer not clamped" $P \
	's/if \(step >= agg->remain\) \{\n\t\tagg->remain = 0;\n\t\} else \{\n(\t\tagg->pos \+= step;\n\t\tagg->remain -= step;\n)\t\}/$1/'
mutant "step not padded to 8 bytes" $P \
	's/step = \(pkt_offset \+ 7\) & ~7u;/step = pkt_offset;/'
mutant "driver-info size not checked" $P \
	's/if \(drvinfo_sz != 0 && drvinfo_sz != RTL8814A_RX_PHYST_SIZE\)\n\t\treturn RTL8814A_RX_BAD_DRVINFO;\n//'
mutant "oversize length accepted" $P \
	's/if \(pkt_len > RTL8814A_RX_MAX_PKT_LEN\)\n\t\treturn RTL8814A_RX_BAD_LEN;\n//'
mutant "rate not checked" $P \
	's/if \(pkt->rate > RTL8814A_RX_RATE_MAX\)\n\t\t\treturn RTL8814A_RX_BAD_RATE;\n//'
mutant "PHY status without driver info accepted" $P \
	's/if \(\(dw0 & \(1u << 26\)\) && drvinfo_sz == 0\)\n\t\t\treturn RTL8814A_RX_BAD_PHYST;\n//'
mutant "error frames handed on unasked" $P \
	's/if \(!agg->pass_errors \|\| pkt->is_c2h \|\| pkt_len < min_len\)/if (pkt->is_c2h || pkt_len < min_len)/'
mutant "short error frames handed on" $P \
	's/if \(!agg->pass_errors \|\| pkt->is_c2h \|\| pkt_len < min_len\)/if (!agg->pass_errors || pkt->is_c2h)/'
mutant "corrupt firmware reports handed on" $P \
	's/if \(!agg->pass_errors \|\| pkt->is_c2h \|\| pkt_len < min_len\)/if (!agg->pass_errors || pkt_len < min_len)/'
mutant "runt not dropped" $P \
	's/if \(pkt_len < min_len\)\n\t\t\treturn RTL8814A_RX_RUNT;\n//'
mutant "transfer behind a full one walked" $P \
	's/\tint goes_on = \*prev_full;\n/\tint goes_on = 0;\n/'
mutant "full transfer not noted" $P \
	's/\*prev_full = len >= buf_len;/*prev_full = 0;/'
mutant "transfer behind a short one skipped" $P \
	's/\*prev_full = len >= buf_len;/*prev_full = 1;/'
mutant "transfer one byte short of the buffer taken for full" $P \
	's/\*prev_full = len >= buf_len;/*prev_full = len + 1 >= buf_len;/'
mutant "pipe state kept across an initialization of the chip" $P \
	's/static inline void rtl8814a_rx_xfer_restart\(u8 \*prev_full\)\n\{\n\t\*prev_full = 0;/static inline void rtl8814a_rx_xfer_restart(u8 *prev_full)\n{\n\t(void)prev_full;/'
mutant "initialization of the chip marks the pipe full" $P \
	's/static inline void rtl8814a_rx_xfer_restart\(u8 \*prev_full\)\n\{\n\t\*prev_full = 0;/static inline void rtl8814a_rx_xfer_restart(u8 *prev_full)\n{\n\t*prev_full = 1;/'
mutant "end of an exact fit counted as a lost transfer" $P \
	's/return goes_on == RTL8814A_RX_XFER_FULL && len >= RTL8814A_RXD_SIZE;/return goes_on == RTL8814A_RX_XFER_FULL;/'
mutant "lost transfer not counted" $P \
	's/return goes_on == RTL8814A_RX_XFER_FULL && len >= RTL8814A_RXD_SIZE;/return 0;/'
mutant "lost transfer of one descriptor not counted" $P \
	's/return goes_on == RTL8814A_RX_XFER_FULL && len >= RTL8814A_RXD_SIZE;/return goes_on == RTL8814A_RX_XFER_FULL \&\& len > RTL8814A_RXD_SIZE;/'
mutant "walked transfer counted as lost" $P \
	's/return goes_on == RTL8814A_RX_XFER_FULL && len >= RTL8814A_RXD_SIZE;/return len >= RTL8814A_RXD_SIZE;/'
mutant "transfer skipped behind a cut counted as lost behind a full one" $P \
	's/return goes_on == RTL8814A_RX_XFER_FULL && len >= RTL8814A_RXD_SIZE;/return goes_on \&\& len >= RTL8814A_RXD_SIZE;/'
mutant "error after some bytes came not taken for a cut" $P \
	's/\tif \(len \|\| overran\)\n\t\t\*prev_full = RTL8814A_RX_XFER_CUT;/\tif (overran)\n\t\t*prev_full = RTL8814A_RX_XFER_CUT;/'
mutant "bytes the host dropped not taken for a cut" $P \
	's/\tif \(len \|\| overran\)\n\t\t\*prev_full = RTL8814A_RX_XFER_CUT;/\tif (len)\n\t\t*prev_full = RTL8814A_RX_XFER_CUT;/'
mutant "error with nothing delivered taken for a cut" $P \
	's/\tif \(len \|\| overran\)\n\t\t\*prev_full = RTL8814A_RX_XFER_CUT;/\t(void)len;\n\t(void)overran;\n\t*prev_full = RTL8814A_RX_XFER_CUT;/'
mutant "error with nothing delivered clears the state" $P \
	's/\tif \(len \|\| overran\)\n\t\t\*prev_full = RTL8814A_RX_XFER_CUT;/\t*prev_full = len || overran ? RTL8814A_RX_XFER_CUT : 0;/'
mutant "cut not marked" $P \
	's/\tif \(len \|\| overran\)\n\t\t\*prev_full = RTL8814A_RX_XFER_CUT;/\t(void)prev_full;\n\t(void)len;\n\t(void)overran;/'
mutant "cut marked as a full transfer" $P \
	's/\t\t\*prev_full = RTL8814A_RX_XFER_CUT;/\t\t*prev_full = RTL8814A_RX_XFER_FULL;/'
mutant "one bulk-in completion handler leaves an errored transfer's state alone" usb_ops_linux.c \
	's/\tgoes_on = usb_rx_xfer_done\(precvpriv, purb\);\n/\tgoes_on = purb->status ? 0 : rtl8814a_rx_xfer_goes_on(\&precvpriv->rx_urb_prev_full, purb->actual_length, purb->transfer_buffer_length);\n/'
mutant "RX buffer for minimal memory use ends inside a bus packet" rtl8814a_recv.h \
	's/#define MAX_RECVBUF_SZ \(4096\) \/\* 4K \*\//#define MAX_RECVBUF_SZ (4000)/'
mutant "RX buffer for minimal memory use holds less than before" rtl8814a_recv.h \
	's/#define MAX_RECVBUF_SZ \(4096\) \/\* 4K \*\//#define MAX_RECVBUF_SZ (3072)/'
mutant "runt minimum ignores the FCS" $P \
	's/min_len = RTL8814A_RX_MIN_FRAME_LEN \+ agg->fcs_len;/min_len = RTL8814A_RX_MIN_FRAME_LEN;/'
mutant "runt minimum assumes an FCS" $P \
	's/min_len = RTL8814A_RX_MIN_FRAME_LEN \+ agg->fcs_len;/min_len = RTL8814A_RX_MIN_FRAME_LEN + RTL8814A_RX_FCS_LEN;/'
mutant "FCS not stripped" $P \
	's/if \(!agg->keep_fcs\)\n\t\t\tpkt_len -= agg->fcs_len;\n//'
mutant "payload offset ignores the shift" $P \
	's/pkt->data = desc \+ RTL8814A_RXD_SIZE \+ drvinfo_sz \+ shift_sz;/pkt->data = desc + RTL8814A_RXD_SIZE + drvinfo_sz;/'
mutant "payload offset ignores the driver info" $P \
	's/pkt->data = desc \+ RTL8814A_RXD_SIZE \+ drvinfo_sz \+ shift_sz;/pkt->data = desc + RTL8814A_RXD_SIZE + shift_sz;/'

mutant "PHY status count: frames without one counted" $P \
	's/if \(pkt->phy_status\)\n\t\tst->physt\+\+;/st->physt++;/'
mutant "shift count: frames without one counted" $P \
	's/if \(pkt->shift_sz\) \{\n\t\tst->shift\+\+;/{\n\t\tst->shift++;/'
mutant "PHY status with shift: counted without a PHY status" $P \
	's/if \(pkt->phy_status\)\n\t\t\tst->physt_shift\+\+;/st->physt_shift++;/'

mutant "C2H: empty report accepted" $P \
	's/if \(len <= RTL8814A_C2H_HDR_SIZE \|\| len > RTL8814A_C2H_MAX_LEN\)/if (len > RTL8814A_C2H_MAX_LEN)/'
mutant "C2H: oversize report accepted" $P \
	's/if \(len <= RTL8814A_C2H_HDR_SIZE \|\| len > RTL8814A_C2H_MAX_LEN\)/if (len <= RTL8814A_C2H_HDR_SIZE)/'
mutant "C2H: per-ID minimum not applied" $P \
	's/if \(c2h->plen < rtl8814a_c2h_min_plen\(c2h->id\)\)\n\t\treturn RTL8814A_C2H_SHORT;\n//'
mutant "C2H: RA report minimum too small" $P \
	's/return 4;\t\/\* rate, MAC ID, -, state \*\//return 3;/'
mutant "C2H: TX report minimum too small" $P \
	's/return 6;\t\/\* MAC ID, TX ok, TX fail, initial rate \*\//return 5;/'
mutant "C2H: TX statistics minimum too small" $P \
	's/return 5;\t\/\* index, packets, retries \*\//return 4;/'
mutant "C2H: debug code minimum too small" $P \
	's/return 12;\t\/\* function, number, five 16-bit values \*\//return 11;/'
mutant "trace: text not bounded by the report" $P \
	's/while \(n < left && n < room - 1\) \{/while (n < room - 1) {/'
mutant "trace: text not bounded by the buffer" $P \
	's/while \(n < left && n < room - 1\) \{/while (n < left) {/'
mutant "trace: report without text walked" $P \
	's/if \(room == 0 \|\| \*off >= len \|\| len - \*off <= 3\)/if (room == 0 || *off >= len)/'
mutant "trace: next message past the report" $P \
	's/ && left - n >= 2 && text\[n\] != /  \&\& text[n] != /'

# rtw_xmit.c is read by "make wiring" only: the last look of a key hand-over
X=rtw_xmit.c
mutant "key hand-over: the station returned after the wait is not looked up under the locks" $X \
	's/\treturn rtw_tx_key_lock_sta\(adapter, sta, addr, session\);/\tspin_lock_bh(\&adapter->stapriv.sta_hash_lock);\n\tspin_lock(\&sx->tx_key_lock);\n\treturn sta;/'
mutant "key hand-over: the look under the locks goes by the address alone" $X \
	's/\tif \(rtw_get_stainfo_locked\(stapriv, addr\) != sta\n\t    \|\| !rtw_sta_session_same\(sta->session, session\)\) \{/\tif (rtw_get_stainfo_locked(stapriv, addr) != sta) {/'
mutant "key hand-over: the key lock is taken after the hash lock is let go" $X \
	's/(\t\tspin_unlock_bh\(&stapriv->sta_hash_lock\);\n\t\treturn NULL;\n\t\}\n)\tspin_lock\(&sta->sta_xmitpriv\.tx_key_lock\);/$1\tspin_unlock_bh(\&stapriv->sta_hash_lock);\n\tspin_lock_bh(\&sta->sta_xmitpriv.tx_key_lock);/'

mutant "key hand-over: a command's key goes to the MAC without a look at its association" $X \
	's/rtw_tx_key_cmd_takes\(sx->tx_key_gen, cmd_gen, has_session, rtw_sta_session_same\(sta->session, session\)\)/rtw_tx_key_cmd_current(sx->tx_key_gen, cmd_gen)/'
mutant "key hand-over: the look at the command's association is made outside the hash lock" $X \
	's/(void rtw_tx_key_in_hw\(.*?)\tspin_lock_bh\(&stapriv->sta_hash_lock\);\n\tspin_lock\(&sx->tx_key_lock\);/$1\tspin_lock_bh(\&sx->tx_key_lock);/s'

# rtw_recv.c, for "make wiring": the receive replay state of a pairwise key
RV=rtw_recv.c
mutant "replay install: the state is written at the first look, before the fragments are dropped" $RV \
	's/(\treplaced = rtw_sta_session_is_locked\(pstapriv, sta, session\) && key->installed;\n)/$1\trtw_rx_key_set(key, 0, 0, rsc);\n/'
mutant "replay install: software decryption does not take the new pairwise key over" $RV \
	's/\t\trtw_rx_key_sw_take\(key, sta\);\n//'
mutant "replay install: software decryption takes the key over after the hash lock is let go" $RV \
	's/(\t\trtw_rx_key_sw_take\(key, sta\);\n)(\t\trtw_rx_key_guard_arm\([^\n]*\n\t\}\n\t_exit_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);\n)/$2\trtw_rx_key_sw_take(key, sta);\n/'
mutant "replay install: software decryption takes the key over before the fragments are dropped" $RV \
	's/(\treplaced = rtw_sta_session_is_locked\(pstapriv, sta, session\) && key->installed;\n)/$1\trtw_rx_key_sw_take(key, sta);\n/'
mutant "replay install: the state is written without the second look" $RV \
	's/\tthere = rtw_sta_session_is_locked\(pstapriv, sta, session\);\n\tif \(there\) \{\n\t\tcipher = sta->dot118021XPrivacy;/\tthere = _TRUE;\n\tif (there) {\n\t\tcipher = sta->dot118021XPrivacy;/'

# rtw_sta_mgt.c is read by "make wiring" only: the cipher a set-key request stores for a key that is not pairwise
S=rtw_sta_mgt.c
mutant "cipher set: the cipher is stored outside the key lock" $S \
	's/\t\tspin_lock\(&psta->sta_xmitpriv\.tx_key_lock\);\n(\t\tif \(cipher\)\n\t\t\tpsta->dot118021XPrivacy = \*cipher;\n)\t\tspin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);\n/$1/'
mutant "cipher set: the store of a cipher opens the station's 802.1X port" $S \
	's/(\t\tif \(cipher\)\n\t\t\tpsta->dot118021XPrivacy = \*cipher;\n)(\t\tspin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)/\t\tpsta->ieee8021x_blocked = _FALSE;\n$1$2/'
mutant "cipher set: the cipher is stored after the key lock is let go" $S \
	's/(\t\tif \(cipher\)\n\t\t\tpsta->dot118021XPrivacy = \*cipher;\n)(\t\tspin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)/$2$1/'
mutant "key removed: the association is looked at outside the lock a session ends under" $S \
	's/\t_enter_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);\n(\tthere = rtw_sta_session_is_locked\(pstapriv, psta, session\);\n)\t_exit_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);\n\n(\treturn rtw_sta_key_removal_done\(made, there\);)/$1\n$2/'
mutant "key removed: a removal is answered by its command alone" $S \
	's/\treturn rtw_sta_key_removal_done\(made, there\);/\treturn made;/'

# The same for the source checks of the set-key handlers (make pn-sites
# key-sites), which no host test compiles: one step of a key install changed
# in a scratch copy, and the checks must fail.
site_scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$osdep"/ioctl_cfg80211.c "$osdep"/ioctl_linux.c "$tmp"/ || exit 2
}
site_scratch
if ! make -s OSDEP="$tmp" pn-sites key-sites >"$tmp/run.log" 2>&1; then
	echo "the scratch copy of the set-key handlers fails without a mutation (see $tmp/run.log)"
	exit 2
fi
site_mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	site_scratch
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$osdep/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	make -s OSDEP="$tmp" pn-sites key-sites >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

H=rtw_rx_frame.h
mutant "management frame with the Order bit given a 24-byte header" $H \
	's/\t\tif \(h->order\)\n\t\t\th->hdrlen \+= RTW_RX_HTC_LEN;\n//'
mutant "HT Control strip that moves part of the management header" $H \
	's/memmove\(f \+ RTW_RX_HTC_LEN, f, RTW_RX_HDR_A3\);/memmove(f + RTW_RX_HTC_LEN, f, RTW_RX_HDR_A2);/'
mutant "Order bit left on a management frame without its HT Control" $H \
	's/f\[1\] &= \(u8\)~RTW_RX_FC1_ORDER;//'
mutant "header: frames shorter than an ACK classified" $H \
	's/if \(len < RTW_RX_HDR_MIN\)\n\t\treturn RTW_RX_HDR_SHORT;\n//'
mutant "header: version not checked" $H \
	's/if \(RTW_RX_FC_VERSION\(f\) != 0\)\n\t\treturn RTW_RX_HDR_VERSION;\n//'
mutant "header: control frame length not checked" $H \
	's/if \(len < h->hdrlen\)\n\t\t\treturn RTW_RX_HDR_SHORT;\n//'
mutant "header: BAR as short as other control frames" $H \
	's/h->hdrlen = RTW_RX_HDR_A2 \+ 4;/h->hdrlen = RTW_RX_HDR_A2;/'
mutant "header: control wrapper given a transmitter" $H \
	's/h->stype == RTW_RX_STYPE_ACK \|\| h->stype == RTW_RX_STYPE_CTS\n\t\t\t\|\| h->stype == RTW_RX_STYPE_CTRL_WRAPPER\)/h->stype == RTW_RX_STYPE_ACK || h->stype == RTW_RX_STYPE_CTS)/'
mutant "header: management fixed fields not required" $H \
	's/if \(len < \(u32\)h->hdrlen \+ rtw_rx_mgmt_fixed_len\(h->stype\)\)\n\t\t\treturn RTW_RX_HDR_MGMT_SHORT;\n//'
mutant "header: management header not required" $H \
	's/h->hdrlen \+= RTW_RX_HTC_LEN;\n\t\tif \(len < RTW_RX_HDR_A3\)\n\t\t\treturn RTW_RX_HDR_SHORT;\n\t\tif \(len < \(u32\)h->hdrlen \+/h->hdrlen += RTW_RX_HTC_LEN;\n\t\tif (len < (u32)h->hdrlen +/'
mutant "header: address 4 not counted" $H \
	's/h->hdrlen \+= 6;\t\t\/\* address 4 \*\///'
mutant "header: QoS control not counted" $H \
	's/h->hdrlen \+= 2;\t\t\/\* QoS control \*\///'
mutant "header: HT control not counted" $H \
	's/if \(h->order\)\n\t\t\t\th->hdrlen \+= 4;\n//'
mutant "header: HT control counted without QoS" $H \
	's/(\t\tif \(h->qos\) \{\n\t\t\th->hdrlen \+= 2;[^\n]*\n(?:[^\n]*\n)\t\t\tif \(h->order\)\n\t\t\t\th->hdrlen \+= 4;\n\t\t\})/$1\n\t\tif (!h->qos \&\& h->order)\n\t\t\th->hdrlen += 4;/'
mutant "header: IV and ICV of a protected frame not required" $H \
	's/\(u32\)h->hdrlen \+ \(h->prot \? 8 : 0\)/(u32)h->hdrlen/'
mutant "header: data header not required" $H \
	's/if \(len < \(u32\)h->hdrlen \+ \(h->prot \? 8 : 0\)\)\n\t\t\treturn RTW_RX_HDR_DATA_SHORT;\n//'
mutant "header: management frame from a group address taken" $H \
	's/return RTW_RX_HDR_MGMT_SHORT;\n\t\tif \(rtw_rx_ta_is_group\(f\)\)\n\t\t\treturn RTW_RX_HDR_GROUP_TA;\n/return RTW_RX_HDR_MGMT_SHORT;\n/'
mutant "header: data frame from a group address taken" $H \
	's/return RTW_RX_HDR_DATA_SHORT;\n\t\tif \(rtw_rx_ta_is_group\(f\)\)\n\t\t\treturn RTW_RX_HDR_GROUP_TA;\n/return RTW_RX_HDR_DATA_SHORT;\n/'
mutant "header: group bit read from address 1" $H \
	's/return f\[RTW_RX_HDR_MIN\] & 0x01;/return f[4] \& 0x01;/'
mutant "accessor: transmitter address of a short frame" $H \
	's/if \(len < RTW_RX_HDR_A2\)\n\t\treturn NULL;\n//'
mutant "accessor: transmitter address of an ACK" $H \
	's/if \(stype == RTW_RX_STYPE_ACK \|\| stype == RTW_RX_STYPE_CTS\n\t\t\t\|\| stype == RTW_RX_STYPE_CTRL_WRAPPER\)\n\t\t\treturn NULL;\n//'
mutant "accessor: BSSID of a short frame" $H \
	's/if \(len < RTW_RX_HDR_A3\)\n\t\treturn NULL;\n\ttype = /type = /'
mutant "accessor: BSSID of a control frame" $H \
	's/if \(type != RTW_RX_FTYPE_MGMT && type != RTW_RX_FTYPE_DATA\)\n\t\treturn NULL;\n//'
mutant "action: action code of a one-byte body read" $H \
	's/return body_len >= 2 && body_len >= rtw_rx_action_min_body/return body_len >= rtw_rx_action_min_body/'
mutant "action: fixed part of the category not required" $H \
	's/return body_len >= 2 && body_len >= rtw_rx_action_min_body\(body\[0\], body\[1\]\);/return body_len >= 2;/'
mutant "action: radio measurement request one byte short" $H \
	's/return 10;\t\/\* request: repetitions;/return 9;\t\/* request: repetitions;/'
mutant "action: radio measurement report one byte short" $H \
	's/return 8;\t\/\* report: a measurement report/return 7;\t\/* report: a measurement report/'
mutant "action: link measurement request one byte short" $H \
	's/return 5;\t\/\* link measurement request:/return 4;\t\/* link measurement request:/'
mutant "action: link measurement report one byte short" $H \
	's/return 11;\t\/\* link measurement report:/return 10;\t\/* link measurement report:/'
mutant "action: radio measurement without its own case" $H \
	's/\tcase 5:\t\t\/\* radio measurement: dialog token, then per action \*\/\n(?:[^\n]*\n){9}//'

R=rtw_rx_radiotap.h
mutant "radiotap: RX flags not aligned" $R \
	's/\t\/\* RX flags: u16 \*\/\n\tlen = \(len \+ 1\) & ~1u;\n/\t\/* RX flags: u16 *\/\n/'
mutant "radiotap: A-MPDU status not aligned" $R \
	's/len = \(len \+ 3\) & ~3u;\n//'
# The VHT field's alignment is not mutated: with the fields in front of it today it
# always starts at an even offset, so removing the alignment changes no output.
mutant "radiotap: no extension bit before the chain words" $R \
	's/\tif \(left\)\n\t\tpresent \|= \(1u << RTW_RTAP_EXT\) \| \(1u << RTW_RTAP_NAMESPACE\);\n//'
mutant "radiotap: last chain word announces another" $R \
	's/if \(--left\)\n/--left;\n/'
mutant "radiotap: common antenna field kept with chains" $R \
	's/if \(!chains\) \{\n\t\tpresent \|= 1u << RTW_RTAP_ANTENNA;/{\n\t\tpresent |= 1u << RTW_RTAP_ANTENNA;/'
mutant "radiotap: chain bits past the fourth counted" $R \
	's/u8 chains = in->chain_mask & \(\(1u << RTW_RX_RTAP_CHAINS\) - 1\);/u8 chains = in->chain_mask;/'
mutant "radiotap: chain antenna index wrong" $R \
	's/buf\[len\+\+\] = \(u8\)i;/buf[len++] = 0;/'
mutant "radiotap: signal emitted when unknown" $R \
	's/if \(in->have_signal\) \{/if (in->have_bw) {/'
mutant "radiotap: presence words not counted in the length" $R \
	's/len = 4 \+ 4 \* words;/len = 8;/'
mutant "radiotap: HT bandwidth claimed for 80 MHz" $R \
	's/if \(in->have_bw && in->bw <= RTW_RTAP_BW_40\) \{/if (in->have_bw) {/'

N=rtw_rx_pn.h
mutant "replay: the last accepted number accepted again" $N \
	's/return pn >= st->next\[slot\];/return pn + 1 >= st->next[slot];/'
mutant "replay: a commit leaves its own number acceptable" $N \
	's/st->next\[slot\] = pn \+ 1;/st->next[slot] = pn;/'
mutant "replay: a new key ignores its receive sequence counter" $N \
	's/return \(tkip && rsc == 0\) \? 0 : rsc \+ 1;/return (tkip \&\& rsc == 0) ? 0 : 1;/'
mutant "replay: a new key accepts its receive sequence counter" $N \
	's/return \(tkip && rsc == 0\) \? 0 : rsc \+ 1;/return (tkip \&\& rsc == 0) ? 0 : rsc;/'
mutant "replay: packet number 0 accepted on a new CCMP key" $N \
	's/return \(tkip && rsc == 0\) \? 0 : rsc \+ 1;/return (rsc == 0) ? 0 : rsc + 1;/'
mutant "replay: sequence counter 0 refused on a new TKIP key" $N \
	's/return \(tkip && rsc == 0\) \? 0 : rsc \+ 1;/return rsc + 1;/'
mutant "replay: a key installation resets one slot only" $N \
	's/for \(i = 0; i < RTW_RX_PN_SLOTS; i\+\+\)\n\t\tst->next\[i\] = next;/st->next[0] = next;/'
mutant "replay: CCMP packet number read through the reserved byte" $N \
	's/return \(u64\)h\[0\] \| \(\(u64\)h\[1\] << 8\) \| \(\(u64\)h\[4\] << 16\)/return (u64)h[0] | ((u64)h[1] << 8) | ((u64)h[2] << 16)/'
mutant "replay: TKIP sequence counter bytes in CCMP order" $N \
	's/return \(u64\)h\[2\] \| \(\(u64\)h\[0\] << 8\)/return (u64)h[0] | ((u64)h[1] << 8)/'
mutant "replay: highest number misses the last slot" $N \
	's/for \(i = 0; i < RTW_RX_PN_SLOTS; i\+\+\)\n\t\tif \(st->next\[i\] > max\)/for (i = 0; i < RTW_RX_PN_SLOTS - 1; i++)\n\t\tif (st->next[i] > max)/'
mutant "replay: highest number is the next one expected" $N \
	's/return max \? max - 1 : 0;/return max;/'
mutant "replay: CCMP header written without the extended IV bit" $N \
	's/h\[3\] = \(u8\)\(0x20 \| \(\(keyid & 3\) << 6\)\);/h[3] = (u8)((keyid \& 3) << 6);/'
mutant "replay: TID not masked" $N \
	's/return qos \? \(tid & 0xf\) : RTW_RX_PN_SLOT_NONQOS;/return qos ? tid : RTW_RX_PN_SLOT_NONQOS;/'
mutant "replay: non-QoS data shares a TID slot" $N \
	's/return qos \? \(tid & 0xf\) : RTW_RX_PN_SLOT_NONQOS;/return qos ? (tid \& 0xf) : 0;/'
mutant "replay: CCMP fragments with a gap in the numbers accepted" $N \
	's/return ccmp \? pn == prev \+ 1 : pn > prev;/return pn > prev;/'
mutant "replay: TKIP fragment with the same counter accepted" $N \
	's/return ccmp \? pn == prev \+ 1 : pn > prev;/return ccmp ? pn == prev + 1 : pn >= prev;/'
mutant "rekey: a replacement takes over when it is handed over" $N \
	's/\} else if \(!key->installed\) \{/} else if (1) {/'
mutant "rekey: an overtaken or repeated command switches" $N \
	's/return gen && key->pending && key->gen == gen;/return gen \&\& key->pending;/'
mutant "rekey: a finished replacement is due again" $N \
	's/return gen && key->pending && key->gen == gen;/return gen \&\& key->gen == gen;/'
mutant "rekey: generation wraps to 0" $N \
	's/if \(\+\+key->gen == 0\)\n\t\t\tkey->gen = 1;/++key->gen;/'
mutant "rekey: not blocked while the hardware key is written" $N \
	's/if \(rtw_rx_key_switch_due\(key, gen\)\)\n\t\tkey->rekeying = 1;//'
mutant "rekey: blocked by a command that carries no replacement" $N \
	's/if \(rtw_rx_key_switch_due\(key, gen\)\)\n\t\tkey->rekeying = 1;/key->rekeying = 1;/'
mutant "rekey: still blocked after the switch" $N \
	's/\tkey->pending = 0;\n\tkey->rekeying = 0;\n/\tkey->pending = 0;\n/'
mutant "rekey: the replacement still waits after the switch" $N \
	's/\tkey->pending = 0;\n\tkey->rekeying = 0;\n/\tkey->rekeying = 0;\n/'
mutant "park: a frame the MAC decrypted waits and is released unchecked" $N \
	's/return station && !group && verified_cipher && !decrypted && wpa_psk && !key_ready;/return station \&\& !group \&\& verified_cipher \&\& wpa_psk \&\& !key_ready;/'
mutant "park: a cipher without a verified software path waits" $N \
	's/return station && !group && verified_cipher && !decrypted && wpa_psk && !key_ready;/return station \&\& !group \&\& !decrypted \&\& wpa_psk \&\& !key_ready;/'
mutant "park: still parked when the key is there" $N \
	's/return station && !group && verified_cipher && !decrypted && wpa_psk && !key_ready;/return station \&\& !group \&\& verified_cipher \&\& !decrypted \&\& wpa_psk;/'
mutant "park: group-addressed frames wait" $N \
	's/return station && !group && verified_cipher && !decrypted && wpa_psk && !key_ready;/return station \&\& verified_cipher \&\& !decrypted \&\& wpa_psk \&\& !key_ready;/'
mutant "park: released into whatever station the address finds" $N \
	's/return parked && parked == hashed;/return parked \&\& hashed;/'
mutant "park: released although the station is gone" $N \
	's/return parked && parked == hashed;/return parked != NULL;/'
mutant "park: a frame without a station released" $N \
	's/return parked && parked == hashed;/return parked == hashed;/'
mutant "key ID: a unicast frame is taken whatever key ID it names" $N \
	's/return pairwise && keyid != 0;/return 0;/'
mutant "key ID: a WEP, unprotected or group-addressed frame is refused for its key ID" $N \
	's/return pairwise && keyid != 0;/return keyid != 0;/'
mutant "key ID: every unicast CCMP or TKIP frame refused" $N \
	's/return pairwise && keyid != 0;/return pairwise;/'
mutant "key ID: key ID 1 taken" $N \
	's/return pairwise && keyid != 0;/return pairwise \&\& keyid > 1;/'
mutant "key ID: only key ID 3 refused" $N \
	's/return pairwise && keyid != 0;/return pairwise \&\& keyid == 3;/'
mutant "key ID: only key IDs 1 and 3 refused" $N \
	's/return pairwise && keyid != 0;/return pairwise \&\& (keyid \& 1);/'
mutant "rekey: the old state survives the switch" $N \
	's/\trtw_rx_pn_reset\(&key->pn, key->pending_tkip, key->pending_rsc\);\n\tkey->pn.next\[RTW_RX_PN_SLOT_MGMT\] = mgmt;\n//'
mutant "rekey: the switch forgets the cipher of the new key" $N \
	's/rtw_rx_pn_reset\(&key->pn, key->pending_tkip, key->pending_rsc\);/rtw_rx_pn_reset(\&key->pn, 0, key->pending_rsc);/'
mutant "rekey: a key without packet numbers leaves a replacement waiting" $N \
	's/\t\tkey->installed = 0;\n\t\tkey->pending = 0;\n/\t\tkey->installed = 0;\n/'
mutant "rekey: a key taken away stays blocked" $N \
	's/\t\tkey->pending = 0;\n\t\tkey->rekeying = 0;\n\t\tkey->guard = 0;\n\t\} else if/\t\tkey->pending = 0;\n\t\tkey->guard = 0;\n\t} else if/'
mutant "rekey: a first key inherits a block" $N \
	's/\t\tkey->installed = 1;\n\t\tkey->rekeying = 0;\n/\t\tkey->installed = 1;\n/'
mutant "guard: a key taken away keeps its guard time" $N \
	's/\t\tkey->rekeying = 0;\n\t\tkey->guard = 0;\n\t\} else if/\t\tkey->rekeying = 0;\n\t} else if/'
mutant "guard: a first key keeps a guard time" $N \
	's/\t\tkey->rekeying = 0;\n\t\tkey->guard = 0;\n\t\} else \{/\t\tkey->rekeying = 0;\n\t} else {/'
mutant "guard: no guard time after a switch" $N \
	's/\tkey->guard = 1;\n//'
mutant "guard: a first key forgets its first number" $N \
	's/\t\tkey->first = key->pn.next\[0\];\n\t\tkey->installed = 1;/\t\tkey->installed = 1;/'
mutant "guard: no guard time for a first key" $N \
	's/\tkey->guard_end = guard_end;\n\tkey->guard = 1;\n\}/\tkey->guard_end = guard_end;\n}/'
mutant "guard: a first key's guard time has no end" $N \
	's/\tkey->guard_end = guard_end;\n\tkey->guard = 1;\n\}/\tkey->guard = 1;\n}/'
mutant "guard: a guard time without a key" $N \
	's/if \(!key->installed \|\| key->pending\)/if (key->pending)/'
mutant "guard: a first key's guard time while a replacement waits" $N \
	's/if \(!key->installed \|\| key->pending\)/if (!key->installed)/'
mutant "handover: only the last byte of a key is compared" $N \
	's/diff \|= \(u8\)\(a\[i\] \^ b\[i\]\);/diff = (u8)(a[i] ^ b[i]);/'
mutant "handover: the last byte of a key is not compared" $N \
	's/for \(i = 0; i < len; i\+\+\)\n\t\tdiff/for (i = 0; i + 1 < len; i++)\n\t\tdiff/'
mutant "handover: every key is the key in place" $N \
	's/return diff == 0;/return 1;/'
mutant "handover: the same bytes under another cipher are the key in place" $N \
	's/if \(cipher_in_place == cipher && same_bytes\)/if (same_bytes)/'
mutant "handover: another key of the same cipher is the key in place" $N \
	's/if \(cipher_in_place == cipher && same_bytes\)/if (cipher_in_place == cipher)/'
mutant "handover: a key after none is the key in place" $N \
	's/\tif \(!in_place\)\n\t\treturn RTW_KEY_FIRST;\n//'
mutant "handover: a key taken away is a key" $N \
	's/\tif \(!has_key\)\n\t\treturn RTW_KEY_REMOVE;\n//'
mutant "guard: the window starts at 1 for every key" $N \
	's/key->first = rtw_rx_pn_first\(key->pending_tkip, key->pending_rsc\);/key->first = 1;/'
mutant "guard: the window starts at the counter handed over" $N \
	's/key->first = rtw_rx_pn_first\(key->pending_tkip, key->pending_rsc\);/key->first = key->pending_rsc;/'
mutant "guard: the end of the guard time is not kept" $N \
	's/\tkey->guard_end = guard_end;\n//'
mutant "guard: the guard time never ends" $N \
	's/\tif \(now >= key->guard_end\) \{\n\t\tkey->guard = 0;\n\t\treturn 0;\n\t\}\n//'
mutant "guard: the guard time ends a tick late" $N \
	's/if \(now >= key->guard_end\)/if (now > key->guard_end)/'
mutant "guard: the clock is compared in 32 bits" $N \
	's/if \(now >= key->guard_end\)/if ((u32)now >= (u32)key->guard_end)/'
mutant "guard: an ended guard time can reopen" $N \
	's/\tif \(now >= key->guard_end\) \{\n\t\tkey->guard = 0;\n\t\treturn 0;\n\t\}/\tif (now >= key->guard_end)\n\t\treturn 0;/'
mutant "guard: software-verified frames judged by their number" $N \
	's/return hw_decrypted && pn - key->first >= RTW_RX_KEY_GUARD_PNS;/return pn - key->first >= RTW_RX_KEY_GUARD_PNS;/'
mutant "guard: the window is one number too wide" $N \
	's/pn - key->first >= RTW_RX_KEY_GUARD_PNS;/pn - key->first > RTW_RX_KEY_GUARD_PNS;/'
mutant "guard: the window is one number too narrow" $N \
	's/pn - key->first >= RTW_RX_KEY_GUARD_PNS;/pn - key->first >= RTW_RX_KEY_GUARD_PNS - 1;/'
mutant "guard: numbers below the first are inside the window" $N \
	's/pn - key->first >= RTW_RX_KEY_GUARD_PNS;/pn >= key->first + RTW_RX_KEY_GUARD_PNS;/'
mutant "guard: nothing is a leftover" $N \
	's/return hw_decrypted && pn - key->first >= RTW_RX_KEY_GUARD_PNS;/return 0;/'
mutant "rekey: the key after one without packet numbers waits" $N \
	's/\t\tkey->installed = 0;\n\t\tkey->pending = 0;\n/\t\tkey->pending = 0;\n/'
mutant "rekey: the management slot waits for the hardware" $N \
	's/\t\tkey->pn.next\[RTW_RX_PN_SLOT_MGMT\] = rtw_rx_pn_first\(tkip, rsc\);\n//'
mutant "rekey: the switch takes the management slot back" $N \
	's/\tkey->pn.next\[RTW_RX_PN_SLOT_MGMT\] = mgmt;\n//'

M=rtw_rx_msdu.h
mutant "gate: EAPOL to another station passes" $M \
	's/\t\treturn RTW_RX_GATE_EAPOL_DA;\n/\t\treturn RTW_RX_GATE_PASS;\n/'
mutant "gate: EAPOL to the PAE group address refused" $M \
	's/if \(rtw_rx_addr_equal\(eth, own\) \|\| rtw_rx_addr_equal\(eth, pae_group\)\)/if (rtw_rx_addr_equal(eth, own))/'
mutant "gate: EAPOL to this station refused" $M \
	's/if \(rtw_rx_addr_equal\(eth, own\) \|\| rtw_rx_addr_equal\(eth, pae_group\)\)/if (rtw_rx_addr_equal(eth, pae_group))/'
mutant "gate: half of the EtherType compared" $M \
	's/if \(eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\)\) \{/if (eth[12] == (RTW_RX_ETH_P_PAE >> 8)) {/'
mutant "gate: closed port passes" $M \
	's/\tif \(!port_open\)\n\t\treturn RTW_RX_GATE_PORT;\n//'
mutant "gate: plaintext passes on a link with a key" $M \
	's/\tif \(!is_protected && key_set\)\n\t\treturn RTW_RX_GATE_PLAIN;\n//'
mutant "gate: plaintext refused on an open link" $M \
	's/if \(!is_protected && key_set\)/if (!is_protected)/'
mutant "gate: protected frames refused on a link with a key" $M \
	's/if \(!is_protected && key_set\)/if (key_set)/'
mutant "gate: an AP's BSS with key management is not asked, only the entry's cipher" $M \
	's/return cipher_set \|\| ap_bss_keyed;/return cipher_set;/'
mutant "gate: only an AP's BSS with key management is asked, and a cipher alone expects no key" $M \
	's/return cipher_set \|\| ap_bss_keyed;/return ap_bss_keyed;/'
mutant "gate: a key is expected only where the entry's cipher and an AP's BSS both say so" $M \
	's/return cipher_set \|\| ap_bss_keyed;/return cipher_set && ap_bss_keyed;/'
mutant "A-MSDU: subframe header not required" $M \
	's/\tif \(it->remain < RTW_RX_ETH_HLEN\)\n\t\treturn RTW_RX_AMSDU_BAD;\n//'
mutant "A-MSDU: subframe longer than what is left" $M \
	's/\tif \(len > it->remain - RTW_RX_ETH_HLEN\)\n\t\treturn RTW_RX_AMSDU_BAD;\n//'
mutant "A-MSDU: subframe addressed to an LLC\/SNAP header accepted" $M \
	's/\tif \(rtw_rx_addr_equal\(it->pos, llc_snap\)\)\n\t\treturn RTW_RX_AMSDU_BAD;\n//'
mutant "A-MSDU: padding not skipped" $M \
	's/\t\tit->pos \+= step \+ pad;\n\t\tit->remain -= step \+ pad;/\t\tit->pos += step;\n\t\tit->remain -= step;/'
mutant "A-MSDU: last subframe must not be padded" $M \
	's/if \(it->remain - step <= pad\) \{/if (it->remain == step) {/'
mutant "A-MSDU: stray bytes behind the last subframe ignored" $M \
	's/if \(it->remain - step <= pad\) \{/if (it->remain - step < RTW_RX_ETH_HLEN) {/'
mutant "A-MSDU: subframe destination not checked" $M \
	's/\tif \(check_da && !rtw_rx_addr_is_group\(sf->da\) && !rtw_rx_addr_equal\(sf->da, check_da\)\)\n\t\treturn 0;\n//'
mutant "A-MSDU: group-addressed subframe refused" $M \
	's/if \(check_da && !rtw_rx_addr_is_group\(sf->da\) && !rtw_rx_addr_equal\(sf->da, check_da\)\)/if (check_da \&\& !rtw_rx_addr_equal(sf->da, check_da))/'
mutant "A-MSDU: subframe source not checked" $M \
	's/\tif \(check_sa && !rtw_rx_addr_equal\(sf->sa, check_sa\)\)\n\t\treturn 0;\n//'
mutant "forward: a frame for the AP itself goes back to the air" $M \
	's/\tif \(rtw_rx_addr_equal\(eth, own\)\)\n\t\treturn 0;\n\treturn 1;\n/\treturn 1;\n/'
mutant "forward: only a frame for the AP itself goes back to the air" $M \
	's/\tif \(rtw_rx_addr_equal\(eth, own\)\)\n\t\treturn 0;\n\treturn 1;\n/\tif (!rtw_rx_addr_equal(eth, own))\n\t\treturn 0;\n\treturn 1;\n/'
mutant "forward: a frame too short for an Ethernet header goes back to the air" $M \
	's/(rtw_rx_ap_may_forward\(const u8 \*eth, u32 len, const u8 \*own, int isolate\)\n\{\n)\tif \(len < RTW_RX_ETH_HLEN\)\n\t\treturn 0;\n/$1/'
mutant "forward: a frame one byte short of an Ethernet header goes back to the air" $M \
	's/(rtw_rx_ap_may_forward\(const u8 \*eth, u32 len, const u8 \*own, int isolate\)\n\{\n\tif \(len < RTW_RX_ETH_HLEN)\)/$1 - 1)/'
mutant "forward: 802.1X goes back to the air" $M \
	's/\tif \(eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\)\)\n\t\treturn 0;\n//'
mutant "forward: the EtherType of 802.1X compared in the wrong byte order" $M \
	's/\tif \(eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\)\)\n\t\treturn 0;\n/\tif (eth[13] == (RTW_RX_ETH_P_PAE >> 8) \&\& eth[12] == (RTW_RX_ETH_P_PAE \& 0xff))\n\t\treturn 0;\n/'
mutant "forward: only the first byte of the EtherType compared" $M \
	's/\tif \(eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\)\)\n\t\treturn 0;\n/\tif (eth[12] == (RTW_RX_ETH_P_PAE >> 8))\n\t\treturn 0;\n/'
mutant "forward: only the second byte of the EtherType compared" $M \
	's/\tif \(eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\)\)\n\t\treturn 0;\n/\tif (eth[13] == (RTW_RX_ETH_P_PAE \& 0xff))\n\t\treturn 0;\n/'
mutant "forward: 802.1X to one station goes back to the air, only a group is spared it" $M \
	's/\tif \((eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\))\)\n\t\treturn 0;\n/\tif (rtw_rx_addr_is_group(eth) \&\& $1)\n\t\treturn 0;\n/'
mutant "forward: 802.1X to a group address goes back to the air, only a station is spared it" $M \
	's/\tif \((eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\))\)\n\t\treturn 0;\n/\tif (!rtw_rx_addr_is_group(eth) \&\& $1)\n\t\treturn 0;\n/'
mutant "forward: only 802.1X goes back to the air" $M \
	's/\tif \((eth\[12\] == \(RTW_RX_ETH_P_PAE >> 8\) && eth\[13\] == \(RTW_RX_ETH_P_PAE & 0xff\))\)\n\t\treturn 0;\n/\tif (!($1))\n\t\treturn 0;\n/'
mutant "forward: isolation not looked at" $M \
	's/\tif \(isolate\)\n\t\treturn 0;\n//'
mutant "forward: isolation refuses only when it is not asked for" $M \
	's/\tif \(isolate\)\n\t\treturn 0;\n/\tif (!isolate)\n\t\treturn 0;\n/'
mutant "forward: isolation spares a frame for another station" $M \
	's/\tif \(isolate\)\n\t\treturn 0;\n/\tif (isolate \&\& rtw_rx_addr_is_group(eth))\n\t\treturn 0;\n/'
mutant "forward: isolation spares a group frame" $M \
	's/\tif \(isolate\)\n\t\treturn 0;\n/\tif (isolate \&\& !rtw_rx_addr_is_group(eth))\n\t\treturn 0;\n/'
mutant "forward: isolation taken from the value 1 alone" $M \
	's/\tif \(isolate\)\n\t\treturn 0;\n/\tif (isolate == 1)\n\t\treturn 0;\n/'
mutant "PAE destination: the type not looked at" $M \
	's/\tif \(eth\[12\] != \(RTW_RX_ETH_P_PAE >> 8\) \|\| eth\[13\] != \(RTW_RX_ETH_P_PAE & 0xff\)\)\n\t\treturn 0;\n\treturn !rtw_rx_addr_equal\(eth, own\);/\treturn !rtw_rx_addr_equal(eth, own);/'
mutant "PAE destination: only the first byte of the type compared" $M \
	's/ \|\| eth\[13\] != \(RTW_RX_ETH_P_PAE & 0xff\)\)\n\t\treturn 0;\n\treturn !rtw_rx_addr_equal/)\n\t\treturn 0;\n\treturn !rtw_rx_addr_equal/'
mutant "PAE destination: the type compared in the wrong byte order" $M \
	's/\tif \(eth\[12\] != \(RTW_RX_ETH_P_PAE >> 8\) \|\| eth\[13\] != \(RTW_RX_ETH_P_PAE & 0xff\)\)\n(\t\treturn 0;\n\treturn !rtw_rx_addr_equal)/\tif (eth[13] != (RTW_RX_ETH_P_PAE >> 8) || eth[12] != (RTW_RX_ETH_P_PAE \& 0xff))\n$1/'
mutant "PAE destination: the pre-authentication type changed too" $M \
	's/\tif \(eth\[12\] != \(RTW_RX_ETH_P_PAE >> 8\) \|\| eth\[13\] != \(RTW_RX_ETH_P_PAE & 0xff\)\)\n(\t\treturn 0;\n\treturn !rtw_rx_addr_equal)/\tif (eth[12] != 0x88 || (eth[13] != 0x8e \&\& eth[13] != 0xc7))\n$1/'
mutant "PAE destination: the interface's own address changed too" $M \
	's/\treturn !rtw_rx_addr_equal\(eth, own\);/\treturn 1;/'
mutant "PAE destination: changed only where it is the interface's own address" $M \
	's/\treturn !rtw_rx_addr_equal\(eth, own\);/\treturn rtw_rx_addr_equal(eth, own);/'
mutant "PAE destination: only a group destination changed" $M \
	's/\treturn !rtw_rx_addr_equal\(eth, own\);/\treturn rtw_rx_addr_is_group(eth);/'
mutant "PAE destination: the last byte of the address not compared" $M \
	's/\treturn !rtw_rx_addr_equal\(eth, own\);/\treturn !(eth[0] == own[0] \&\& eth[1] == own[1] \&\& eth[2] == own[2] \&\& eth[3] == own[3] \&\& eth[4] == own[4]);/'
mutant "PAE destination: a frame too short for an Ethernet header read" $M \
	's/(rtw_rx_pae_to_own\(const u8 \*eth, u32 len, const u8 \*own\)\n\{\n)\tif \(len < RTW_RX_ETH_HLEN\)\n\t\treturn 0;\n/$1/'
mutant "PAE destination: a frame one byte short of an Ethernet header changed" $M \
	's/(rtw_rx_pae_to_own\(const u8 \*eth, u32 len, const u8 \*own\)\n\{\n\tif \(len < RTW_RX_ETH_HLEN)\)/$1 - 1)/'

I=rtw_rx_ie.h
mutant "elements: header not required" $I \
	's/\tif \(it->remain < 2\)\n\t\treturn 0;\n//'
mutant "elements: length not checked against the buffer" $I \
	's/\tif \(len > it->remain - 2\)\n\t\treturn 0;\n//'
mutant "elements: found whatever the ID" $I \
	's/\t\tif \(ie->id != id\)\n\t\t\tcontinue;\n//'
mutant "elements: OUI compared in an element too short for it" $I \
	's/if \(oui && \(ie->len < oui_len \|\| memcmp\(ie->data, oui, oui_len\)\)\)/if (oui \&\& memcmp(ie->data, oui, oui_len))/'
mutant "elements: OUI not compared" $I \
	's/\t\tif \(oui && \(ie->len < oui_len \|\| memcmp\(ie->data, oui, oui_len\)\)\)\n\t\t\tcontinue;\n//'
mutant "beacon element put: room not checked" $I \
	's/\tif \(len - old \+ n > max\)\n\t\treturn 0;\n//'
mutant "beacon element put: an element that is there is not replaced" $I \
	's/\t\told = 2u \+ ie.len;\n//'
mutant "beacon element put: put behind every element" $I \
	's/while \(rtw_ie_next\(&it, &ie\) && ie.id < elem\[0\]\);/while (rtw_ie_next(\&it, \&ie));/'
mutant "beacon element put: put in front of every element" $I \
	's/while \(rtw_ie_next\(&it, &ie\) && ie.id < elem\[0\]\);/while (0);/'
mutant "beacon element put: the element need not be whole" $I \
	's/ \|\| !rtw_ie_whole\(elem, n\) \|\| 2u \+ elem\[1\] != n\)/)/'
mutant "beacon element put: more than one element taken" $I \
	's/ \|\| 2u \+ elem\[1\] != n\)/)/'
mutant "beacon element put: elements longer than the room taken" $I \
	's/if \(!ies \|\| len > max \|\| /if (!ies || /'
mutant "beacon element del: the bytes behind it do not move up" $I \
	's/\tmemmove\(ies \+ off, ies \+ off \+ n, len - off - n\);\n//'
mutant "beacon element del: the length stays" $I \
	's/\treturn len - n;\n}/\treturn len;\n}/'
mutant "beacon element del: the bytes behind the next element move up" $I \
	's/memmove\(ies \+ off, ies \+ off \+ n, len - off - n\);/memmove(ies + off, ies + off + n + 2, len - off - n - 2);/'
mutant "width follow: an element longer than an HT operation element is followed" $I \
	's/if \(len < 2 \|\| len > RTW_HT_OP_MAX_LEN \|\| link_bw >= RTW_LINK_BW_80\)/if (len < 2 || link_bw >= RTW_LINK_BW_80)/'
mutant "width follow: an element without the two bytes is read" $I \
	's/if \(len < 2 \|\| len > RTW_HT_OP_MAX_LEN \|\| link_bw >= RTW_LINK_BW_80\)/if (len > RTW_HT_OP_MAX_LEN || link_bw >= RTW_LINK_BW_80)/'
mutant "width follow: an element as long as an HT operation element is not one" $I \
	's/len > RTW_HT_OP_MAX_LEN \|\| link_bw/len >= RTW_HT_OP_MAX_LEN || link_bw/'
mutant "width follow: an 80 MHz link is narrowed" $I \
	's/if \(len < 2 \|\| len > RTW_HT_OP_MAX_LEN \|\| link_bw >= RTW_LINK_BW_80\)/if (len < 2 || len > RTW_HT_OP_MAX_LEN)/'
mutant "width follow: only a link wider than 80 MHz is left alone" $I \
	's/\|\| link_bw >= RTW_LINK_BW_80\)/|| link_bw > RTW_LINK_BW_80)/'
mutant "width follow: 40 MHz the adapter may not use is taken" $I \
	's/if \(\(body\[1\] & 0x04\) && can40\) \{/if (body[1] \& 0x04) {/'
mutant "width follow: a secondary channel without the width bit is 40 MHz" $I \
	's/if \(\(body\[1\] & 0x04\) && can40\) \{/if (can40) {/'
mutant "width follow: the two sides swapped" $I \
	's/(\t\tcase 1:\n\t\t\tbw = RTW_LINK_BW_40;\n\t\t\toffset = )RTW_LINK_OFFSET_LOWER;/$1RTW_LINK_OFFSET_UPPER;/'
mutant "width follow: a secondary channel below is not 40 MHz" $I \
	's/\t\tcase 3:\n\t\t\tbw = RTW_LINK_BW_40;\n\t\t\toffset = RTW_LINK_OFFSET_UPPER;\n\t\t\tbreak;\n//'
mutant "width follow: a link never narrows" $I \
	's/\tif \(bw < link_bw\)\n\t\treturn RTW_BW_FOLLOW_NARROW;\n//'
mutant "width follow: a narrowed link never widens again" $I \
	's/\tif \(bw > link_bw && assoc_bw == RTW_LINK_BW_40 && link_ch == assoc_ch\n\t    && body\[0\] == assoc_ch && offset == assoc_offset\)\n\t\treturn RTW_BW_FOLLOW_WIDEN;\n//'
mutant "width follow: a link widens above the width it was joined at" $I \
	's/if \(bw > link_bw && assoc_bw == RTW_LINK_BW_40 && link_ch == assoc_ch\n/if (bw > link_bw \&\& link_ch == assoc_ch\n/'
mutant "width follow: a link joined 80 MHz wide is widened by this element" $I \
	's/if \(bw > link_bw && assoc_bw == RTW_LINK_BW_40 && link_ch/if (bw > link_bw \&\& assoc_bw >= RTW_LINK_BW_40 \&\& link_ch/'
mutant "width follow: a link widens off the channel it was joined on" $I \
	's/ && assoc_bw == RTW_LINK_BW_40 && link_ch == assoc_ch\n/ \&\& assoc_bw == RTW_LINK_BW_40\n/'
mutant "width follow: an element that names another primary channel widens" $I \
	's/\t    && body\[0\] == assoc_ch && offset == assoc_offset\)/\t    \&\& offset == assoc_offset)/'
mutant "width follow: a link widens to the side its join did not settle" $I \
	's/\t    && body\[0\] == assoc_ch && offset == assoc_offset\)/\t    \&\& body[0] == assoc_ch)/'
mutant "width follow: a 40 MHz link is asked to widen" $I \
	's/if \(bw > link_bw && assoc_bw == RTW_LINK_BW_40/if (bw >= link_bw \&\& assoc_bw == RTW_LINK_BW_40/'
mutant "widen step: a step nobody asks for any more widens" $I \
	's/return asked && linked_sta && link_bw == RTW_LINK_BW_20/return linked_sta \&\& link_bw == RTW_LINK_BW_20/'
mutant "widen step: a link that is over is widened" $I \
	's/return asked && linked_sta && link_bw == RTW_LINK_BW_20/return asked \&\& link_bw == RTW_LINK_BW_20/'
mutant "widen step: a link that is wide already is widened" $I \
	's/return asked && linked_sta && link_bw == RTW_LINK_BW_20 && assoc_bw/return asked \&\& linked_sta \&\& assoc_bw/'
mutant "widen step: a link joined 20 MHz wide is widened" $I \
	's/ && link_bw == RTW_LINK_BW_20 && assoc_bw == RTW_LINK_BW_40\n/ \&\& link_bw == RTW_LINK_BW_20\n/'
mutant "widen step: a link joined 80 MHz wide is widened" $I \
	's/ && link_bw == RTW_LINK_BW_20 && assoc_bw == RTW_LINK_BW_40\n/ \&\& link_bw == RTW_LINK_BW_20 \&\& assoc_bw >= RTW_LINK_BW_40\n/'
mutant "widen step: a link off the channel it was joined on is widened" $I \
	's/\t       && link_ch == assoc_ch && pair_in_plan;/\t       \&\& pair_in_plan;/'
mutant "widen step: a link is widened to a pair the channel set lacks a channel of" $I \
	's/\t       && link_ch == assoc_ch && pair_in_plan;/\t       \&\& link_ch == assoc_ch;/'
mutant "widen step: no step ever widens" $I \
	's/return asked && linked_sta && link_bw == RTW_LINK_BW_20 && assoc_bw == RTW_LINK_BW_40\n\t       && link_ch == assoc_ch && pair_in_plan;/return 0;/'
mutant "widen tune: a radio that is away on another channel is tuned" $I \
	's/return radio_ch == ch && \(radio_bw < bw \|\| \(radio_bw == bw && radio_offset != offset\)\);/return radio_bw < bw || (radio_bw == bw \&\& radio_offset != offset);/'
mutant "widen tune: a narrower radio is not tuned" $I \
	's/return radio_ch == ch && \(radio_bw < bw \|\| \(radio_bw == bw && radio_offset != offset\)\);/return radio_ch == ch \&\& radio_bw == bw \&\& radio_offset != offset;/'
mutant "widen tune: a radio as wide on the other side is not tuned" $I \
	's/return radio_ch == ch && \(radio_bw < bw \|\| \(radio_bw == bw && radio_offset != offset\)\);/return radio_ch == ch \&\& radio_bw < bw;/'
mutant "widen tune: a wider radio is tuned down" $I \
	's/return radio_ch == ch && \(radio_bw < bw \|\| \(radio_bw == bw && radio_offset != offset\)\);/return radio_ch == ch \&\& (radio_bw != bw || radio_offset != offset);/'
mutant "widen carried: a link is carried though the interfaces share nothing" $I \
	's/return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;/return shared_ch == ch \&\& shared_bw >= bw \&\& shared_offset == offset;/'
mutant "widen carried: what is shared on another channel carries the link" $I \
	's/return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;/return shared \&\& shared_bw >= bw \&\& shared_offset == offset;/'
mutant "widen carried: what is shared narrower than the link carries it" $I \
	's/return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;/return shared \&\& shared_ch == ch \&\& shared_offset == offset;/'
mutant "widen carried: only what is shared exactly as wide carries the link" $I \
	's/return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;/return shared \&\& shared_ch == ch \&\& shared_bw == bw \&\& shared_offset == offset;/'
mutant "widen carried: what is shared on the other side carries the link" $I \
	's/return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;/return shared \&\& shared_ch == ch \&\& shared_bw >= bw;/'
mutant "widen carried: nothing ever carries a link" $I \
	's/return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;/return 0;/'
mutant "pppoe: a frame shorter than a header taken" rtw_pppoe_tag.h \
	's/\tif \(n < RTW_PPPOE_HDR_LEN\)\n\t\treturn -1;\n//'
mutant "pppoe: a payload longer than the frame taken" rtw_pppoe_tag.h \
	's/\tif \(len > n - RTW_PPPOE_HDR_LEN\)\n\t\treturn -1;\n//'
mutant "pppoe: a payload one byte longer than the frame taken" rtw_pppoe_tag.h \
	's/if \(len > n - RTW_PPPOE_HDR_LEN\)/if (len > n - RTW_PPPOE_HDR_LEN + 1)/'
mutant "pppoe: a tag header behind the end read" rtw_pppoe_tag.h \
	's/while \(len - off >= RTW_PPPOE_TAG_HDR_LEN\)/while (off < len)/'
mutant "pppoe: a tag whose data passes the end found" rtw_pppoe_tag.h \
	's/\t\tif \(tag_len > len - off - RTW_PPPOE_TAG_HDR_LEN\)\n\t\t\tbreak;\n//'
mutant "pppoe: a tag whose data passes the end by one byte found" rtw_pppoe_tag.h \
	's/if \(tag_len > len - off - RTW_PPPOE_TAG_HDR_LEN\)/if (tag_len > len - off - RTW_PPPOE_TAG_HDR_LEN + 1)/'
mutant "pppoe: the tag length not added" rtw_pppoe_tag.h \
	's/off \+= RTW_PPPOE_TAG_HDR_LEN \+ tag_len;/off += RTW_PPPOE_TAG_HDR_LEN;/'
mutant "br: an ARP packet shorter than its addresses taken" rtw_br_frame.h \
	's/return n >= RTW_ARP_ETH_IPV4_LEN &&\n/return 1 \&\&\n/'
mutant "br: an ARP packet one byte short of its addresses taken" rtw_br_frame.h \
	's/return n >= RTW_ARP_ETH_IPV4_LEN &&/return n >= RTW_ARP_ETH_IPV4_LEN - 1 \&\&/'
mutant "br: an ARP hardware address of another length taken" rtw_br_frame.h \
	's/arp\[4\] == 6 && arp\[5\] == 4;/arp[5] == 4;/'
mutant "br: an ARP protocol address of another length taken" rtw_br_frame.h \
	's/arp\[4\] == 6 && arp\[5\] == 4;/arp[4] == 6;/'
mutant "br: an ARP packet of another protocol taken" rtw_br_frame.h \
	's/\t       arp\[2\] == 0x08 && arp\[3\] == 0x00 &&\t\/\* protocol: IPv4 \*\/\n//'
mutant "br: an IPv4 header in fewer than 20 bytes taken" rtw_br_frame.h \
	's/\tif \(n < RTW_IPV4_HDR_MIN_LEN\)\n\t\treturn -1;\n//'
mutant "br: an IPv4 header shorter than 20 bytes taken" rtw_br_frame.h \
	's/if \(len < RTW_IPV4_HDR_MIN_LEN \|\| len > n\)/if (len > n)/'
mutant "br: an IPv4 header longer than the frame taken" rtw_br_frame.h \
	's/if \(len < RTW_IPV4_HDR_MIN_LEN \|\| len > n\)/if (len < RTW_IPV4_HDR_MIN_LEN)/'
mutant "br: an IPv4 header one byte longer than the frame taken" rtw_br_frame.h \
	's/if \(len < RTW_IPV4_HDR_MIN_LEN \|\| len > n\)/if (len < RTW_IPV4_HDR_MIN_LEN || len > n + 1)/'
mutant "br: a DHCP request shorter than its fixed fields taken" rtw_br_frame.h \
	's/\tif \(n - ihl < RTW_UDP_HDR_LEN \+ RTW_BOOTP_FIXED_LEN\)\n\t\treturn -1;\n//'
mutant "br: a DHCP request one byte short of its fixed fields taken" rtw_br_frame.h \
	's/if \(n - ihl < RTW_UDP_HDR_LEN \+ RTW_BOOTP_FIXED_LEN\)/if (n - ihl < RTW_UDP_HDR_LEN + RTW_BOOTP_FIXED_LEN - 1)/'
mutant "br: a later fragment taken for a DHCP request" rtw_br_frame.h \
	's/\tif \(\(iph\[6\] & 0x1f\) \|\| iph\[7\]\)\n\t\treturn -1;\n//'
mutant "br: a fragment offset below 256 taken for a DHCP request" rtw_br_frame.h \
	's/if \(\(iph\[6\] & 0x1f\) \|\| iph\[7\]\)/if (iph[6] \& 0x1f)/'
mutant "br: a datagram that is not UDP taken for a DHCP request" rtw_br_frame.h \
	's/if \(ihl < 0 \|\| iph\[9\] != 17\)/if (ihl < 0)/'
mutant "br: a DHCP request behind an IP header the frame does not hold taken" rtw_br_frame.h \
	's/if \(ihl < 0 \|\| iph\[9\] != 17\)/if (iph[9] != 17)/'
mutant "br: other ports taken for a DHCP request" rtw_br_frame.h \
	's/\tif \(udp\[0\] != 0 \|\| udp\[1\] != 68 \|\| udp\[2\] != 0 \|\| udp\[3\] != 67\)\n\t\treturn -1;\n//'
mutant "br: a neighbor discovery option of length 0 walked over" rtw_br_frame.h \
	's/if \(opt_len == 0 \|\| opt_len > len - off\)/if (!opt_len)\n\t\t\topt_len = RTW_ND_OPT_UNIT;\n\t\tif (opt_len > len - off)/'
mutant "br: a neighbor discovery option that passes the end walked over" rtw_br_frame.h \
	's/if \(opt_len == 0 \|\| opt_len > len - off\)/if (opt_len == 0)/'
mutant "br: a neighbor discovery option header behind the end read" rtw_br_frame.h \
	's/while \(len - off >= RTW_ND_OPT_UNIT\)/while (off < len)/'
mutant "br: a neighbor discovery option of another length found" rtw_br_frame.h \
	's/if \(opts\[off\] == type && opts\[off \+ 1\] == units\)/if (opts[off] == type)/'
mutant "br: a neighbor discovery message shorter than its fixed part walked" rtw_br_frame.h \
	's/\tif \(len < fixed\)\n\t\treturn -1;\n//'
mutant "br: the target address of a neighbor solicitation replaced" rtw_br_frame.h \
	's/(neighbor solicitation \*\/\n\t\tfixed = 24;\n\t\topt = )1;/${1}2;/'
mutant "br: the source address of a neighbor advertisement replaced" rtw_br_frame.h \
	's/(neighbor advertisement \*\/\n\t\tfixed = 24;\n\t\topt = )2;/${1}1;/'
mutant "br: the options of a redirect looked for in its addresses" rtw_br_frame.h \
	's/(redirect \*\/\n\t\tfixed = )40;/${1}24;/'
mutant "br: the address option header taken for the address" rtw_br_frame.h \
	's/\(int\)fixed \+ off \+ 2;/(int)fixed + off;/'
mutant "br: an IPv6 header in fewer than 40 bytes taken" rtw_br_frame.h \
	's/\tif \(n < RTW_IPV6_HDR_LEN\)\n\t\treturn -1;\n//'
mutant "br: an IPv6 payload longer than the frame taken" rtw_br_frame.h \
	's/\tif \(len > n - RTW_IPV6_HDR_LEN\)\n\t\treturn -1;\n//'
mutant "br: an IPv6 payload one byte longer than the frame taken" rtw_br_frame.h \
	's/if \(len > n - RTW_IPV6_HDR_LEN\)/if (len > n - RTW_IPV6_HDR_LEN + 1)/'
mutant "br: the IPv6 payload length read in the wrong byte order" rtw_br_frame.h \
	's/len = \(\(u32\)ip6\[4\] << 8\) \| ip6\[5\];/len = ((u32)ip6[5] << 8) | ip6[4];/'
mutant "attributes: header not required" $I \
	's/\tif \(it->remain < hdr\)\n\t\treturn 0;\n//'
mutant "attributes: length not checked against the buffer" $I \
	's/\tif \(len > it->remain - hdr\)\n\t\treturn 0;\n//'
mutant "attributes: WPS header taken for 3 bytes" $I \
	's/u32 hdr = kind == RTW_ATTR_WPS \? 4 : 3, len;/u32 hdr = 3, len;/'
mutant "attributes: P2P length read big endian" $I \
	's/len = p\[1\] \| \(\(u32\)p\[2\] << 8\);/len = ((u32)p[1] << 8) | p[2];/'
mutant "attributes: first byte read from an empty attribute" $I \
	's/return data && len >= 1 \? data\[0\] : absent;/return data ? data[0] : absent;/'
mutant "attributes: first byte read without an attribute" $I \
	's/return data && len >= 1 \? data\[0\] : absent;/return len >= 1 ? data[0] : absent;/'
mutant "NoA: attribute shorter than its fixed bytes parsed" $I \
	's/if \(!data \|\| len < RTW_P2P_NOA_FIXED\)/if (!data)/'
mutant "NoA: descriptors taken from a length that is no whole number of them" $I \
	's/\tif \(\(len - RTW_P2P_NOA_FIXED\) % RTW_P2P_NOA_DESC\)\n\t\tn = 0;\n//'
mutant "NoA: more descriptors than the caller holds" $I \
	's/noa->descs = n < max_descs \? n : max_descs;/noa->descs = n;/'
mutant "P2P power save: a beacon followed without the client role" $I \
	's/if \(client && group && p2p_ie && noa\)/if (group && p2p_ie && noa)/'
mutant "P2P power save: a beacon followed on a link that is no group one" $I \
	's/if \(client && group && p2p_ie && noa\)/if (client && p2p_ie && noa)/'
mutant "P2P power save: a beacon without a P2P element keeps the schedule" $I \
	's/return running \? RTW_P2P_PS_BCN_STOP : RTW_P2P_PS_BCN_NONE;/return running && p2p_ie ? RTW_P2P_PS_BCN_STOP : RTW_P2P_PS_BCN_NONE;/'
mutant "group info: descriptor written without room for it" $I \
	's/if \(n > room \|\| n - 1 > 255\)/if (n - 1 > 255)/'
mutant "group info: descriptor longer than its length byte written" $I \
	's/if \(n > room \|\| n - 1 > 255\)/if (n > room)/'
mutant "group info: descriptor that fits exactly refused" $I \
	's/if \(n > room \|\| n - 1 > 255\)/if (n >= room || n - 1 > 255)/'
mutant "group info: name header not counted" $I \
	's/\(c->name_len \? 4u \+ c->name_len : 0\)/c->name_len/'
mutant "group info: secondary types not counted" $I \
	's/RTW_P2P_CLIENT_DESC_FIXED \+ 8u \* c->num_sec \+/RTW_P2P_CLIENT_DESC_FIXED +/'
mutant "attributes: found whatever the ID" $I \
	's/\t\tif \(a->id == id\)\n\t\t\treturn 1;\n/\t\treturn 1;\n/'
mutant "copy out: destination size ignored" $I \
	's/\tif \(n > dst_size\)\n\t\treturn 0;\n//'
mutant "shared key: an answer not under WEP taken" $I \
	's/\tif \(!decrypted \|\| len < /\tif (len < /'
mutant "shared key: the ICV searched as elements" $I \
	's/\t\t\t len - RTW_AUTH_WEP_IV_LEN - RTW_AUTH_FIXED_LEN - RTW_AUTH_WEP_ICV_LEN,/\t\t\t len - RTW_AUTH_WEP_IV_LEN - RTW_AUTH_FIXED_LEN,/'
mutant "shared key: elements looked for at the IV" $I \
	's/rtw_ie_find\(body \+ RTW_AUTH_WEP_IV_LEN \+ RTW_AUTH_FIXED_LEN,/rtw_ie_find(body + RTW_AUTH_FIXED_LEN,/'
mutant "shared key: a body too short for its fixed fields read" $I \
	's/len < RTW_AUTH_WEP_IV_LEN \+ RTW_AUTH_FIXED_LEN \+ RTW_AUTH_WEP_ICV_LEN\)/len < RTW_AUTH_WEP_ICV_LEN)/'
mutant "shared key: challenge length not checked" $I \
	's/\treturn ie\.len == chg_len && memcmp/\treturn memcmp/'
mutant "shared key: challenge bytes not compared" $I \
	's/\treturn ie\.len == chg_len && memcmp\(ie\.data, chg, chg_len\) == 0;/\treturn ie.len == chg_len;/'
mutant "saved element: length byte read from a buffer without one" $I \
	's/return buf && len >= 2 && 2u \+ buf\[1\] <= len;/return buf \&\& 2u + buf[1] <= len;/'
mutant "saved element: longer than what was saved accepted" $I \
	's/return buf && len >= 2 && 2u \+ buf\[1\] <= len;/return buf \&\& len >= 2;/'
mutant "saved element: its header not counted" $I \
	's/return buf && len >= 2 && 2u \+ buf\[1\] <= len;/return buf \&\& len >= 2 \&\& buf[1] <= len;/'
mutant "prefix: compared in a body shorter than it" $I \
	's/return len >= n && !memcmp\(body, prefix, n\);/return !memcmp(body, prefix, n);/'
mutant "prefix: found whatever the bytes" $I \
	's/return len >= n && !memcmp\(body, prefix, n\);/return len >= n;/'
mutant "beacon: HT operation element of one byte handed to its handler" $I \
	's/\tcase 61:\n\t\treturn 2;\n/\tcase 61:\n\t\treturn 1;\n/'
mutant "beacon: empty HT operation element handed to its handler" $I \
	's/\tcase 61:\n\t\treturn 2;\n//'
mutant "beacon: empty operating mode notification handed to its handler" $I \
	's/\tcase 199:\n\t\treturn 1;\n//'
mutant "beacon data: shorter than its fixed fields accepted" $I \
	's/if \(len < 12 \|\| \(u32\)len > max_len\)/if ((u32)len > max_len)/'
mutant "beacon data: fixed fields taken for 11 bytes" $I \
	's/if \(len < 12 \|\| \(u32\)len > max_len\)/if (len < 11 || (u32)len > max_len)/'
mutant "beacon data: longer than its staging buffer accepted" $I \
	's/if \(len < 12 \|\| \(u32\)len > max_len\)/if (len < 12)/'
mutant "beacon data: SSID element of any length accepted" $I \
	's/\tif \(rtw_ie_find\(buf \+ 12, \(u32\)len - 12, 0, NULL, 0, &ie\) && ie\.len > max_ssid\)\n\t\treturn 0;\n//'
mutant "beacon data: SSID of 32 bytes refused" $I \
	's/NULL, 0, &ie\) && ie\.len > max_ssid\)/NULL, 0, \&ie) \&\& ie.len >= max_ssid)/'
mutant "device types: the count the peer sent is kept" $I \
	's/return listed < room \/ 8 \? listed : room \/ 8;/return listed;/'
mutant "device types: a type that fits only in part is counted" $I \
	's/return listed < room \/ 8 \? listed : room \/ 8;/return listed < (room + 7) \/ 8 ? listed : (room + 7) \/ 8;/'
mutant "association request: RSN extension element left out" $I \
	's/\tif \(ie->id == RTW_EID_RSNX\)\n\t\treturn 1;\n//'
mutant "association request: every extension element taken" $I \
	's/return ie->id == RTW_EID_EXTENSION && ie->len >= 1 && ie->data\[0\] == RTW_EID_EXT_OWE_DH_PARAM;/return ie->id == RTW_EID_EXTENSION;/'
mutant "association request: extension ID read from an empty element" $I \
	's/ie->id == RTW_EID_EXTENSION && ie->len >= 1 && ie->data\[0\]/ie->id == RTW_EID_EXTENSION \&\& ie->data[0]/'
mutant "association request: other elements taken too" $I \
	's/\t\tif \(!rtw_ie_is_assoc_req_user_ie\(&ie\)\)\n\t\t\tcontinue;\n//'
mutant "association request: what does not fit is cut, not refused" $I \
	's/ie\.start, 2 \+ \(u32\)ie\.len\)\)\n\t\t\treturn -1;/ie.start, 2 + (u32)ie.len))\n\t\t\tbreak;/'
mutant "SAE association: started on a failure status" $I \
	's/return sae_join && status == 0 && linking && auth_stage;/return sae_join \&\& linking \&\& auth_stage;/'
mutant "SAE association: status compared in 8 bits" $I \
	's/return sae_join && status == 0 && linking/return sae_join \&\& (u8)status == 0 \&\& linking/'
mutant "SAE association: started outside the authentication stage" $I \
	's/status == 0 && linking && auth_stage;/status == 0 \&\& linking;/'
mutant "SAE association: started with no join running" $I \
	's/status == 0 && linking && auth_stage;/status == 0 \&\& auth_stage;/'
mutant "SAE association: started for a join that does not authenticate with SAE" $I \
	's/return sae_join && status == 0/return status == 0/'
mutant "SAE status: one for any BSS answers the request" $I \
	's/return memcmp\(status_bssid, request_bssid, 6\) == 0;/return 1;/'
mutant "SAE status: half of the BSSID compared" $I \
	's/return memcmp\(status_bssid, request_bssid, 6\) == 0;/return memcmp(status_bssid, request_bssid, 3) == 0;/'
mutant "SAE status: the one for the BSS being joined dropped" $I \
	's/return memcmp\(status_bssid, request_bssid, 6\) == 0;/return memcmp(status_bssid, request_bssid, 6) != 0;/'
mutant "SAE status: taken without a look at its BSSID" ioctl_cfg80211.c \
	's/\t\tfor_request = rtw_sae_status_for_request\(params->bssid, get_my_bssid\(&pmlmeinfo->network\)\);\n/\t\tfor_request = 1;\n/'
mutant "SAE status: one for another BSS logged and taken" ioctl_cfg80211.c \
	's/(, FUNC_NDEV_ARG\(dev\), params->status, MAC_ARG\(params->bssid\)\);\n)\t\t\treturn;\n/$1/'
mutant "SAE status: the BSS it was reported for not kept" ioctl_cfg80211.c \
	's/\t\t\t_rtw_memcpy\(psecuritypriv->extauth_bssid, params->bssid, ETH_ALEN\);\n//'
mutant "SAE status lock: the look at the BSS ahead of the lock" ioctl_cfg80211.c \
	's/(\t\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);\n)(\t\tfor_request = [^\n]*\n)/$2$1/'
mutant "SAE status lock: the stores behind the lock" ioctl_cfg80211.c \
	's/(\t\tif \(for_request\) \{\n[^\n]*\n[^\n]*\n\t\t\}\n)(\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);\n)/$2$1/'
mutant "SAE status lock: look and stores with no lock" ioctl_cfg80211.c \
	's/\t\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);\n(\t\tfor_request = )/$1/; s/(\t\t\tpsecuritypriv->extauth_status = params->status;\n\t\t\}\n)\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);\n/$1/'
mutant "SAE status lock: a new request clears with no lock" rtw_mlme_ext.c \
	's/\t\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);\n(\t\tpadapter->securitypriv\.extauth_status = WLAN_STATUS_UNSPECIFIED_FAILURE;\n[^\n]*\n[^\n]*\n)\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);\n/$1/'
mutant "SAE status lock: a new request lets the lock go before the BSS is cleared" rtw_mlme_ext.c \
	's/(\t\t_rtw_memset\(padapter->securitypriv\.extauth_bssid, 0, ETH_ALEN\);\n\t\tpadapter->securitypriv\.extauth_asked = extauth;\n)(\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);\n)/$2$1/'
mutant "SAE failure: a success status ends the join" $I \
	's/return sae_join && status != 0 && linking && auth_stage;/return sae_join \&\& linking \&\& auth_stage;/'
mutant "SAE failure: status compared in 8 bits" $I \
	's/return sae_join && status != 0 && linking/return sae_join \&\& (u8)status != 0 \&\& linking/'
mutant "SAE failure: the join ended outside the authentication stage" $I \
	's/status != 0 && linking && auth_stage;/status != 0 \&\& linking;/'
mutant "SAE failure: ended with no join running" $I \
	's/status != 0 && linking && auth_stage;/status != 0 \&\& auth_stage;/'
mutant "SAE failure: ended for a join that does not authenticate with SAE" $I \
	's/return sae_join && status != 0/return status != 0/'
mutant "SAE failure: the status left to the join timer" ioctl_cfg80211.c \
	's/\t\trtw_cfg80211_sae_fail_when_done\(padapter, params->status\);\n//'
mutant "SAE failure: the end not queued to the command thread" ioctl_cfg80211.c \
	's/if \(rtw_run_in_thread_cmd\(padapter, rtw_cfg80211_sae_end_join, padapter\) != _SUCCESS\)\n[^\n]*\n/rtw_cfg80211_sae_end_join(padapter);\n/'
mutant "SAE failure: ended for whatever join runs on the command thread" ioctl_cfg80211.c \
	's/\n\t\t\|\| !rtw_sae_status_for_request\(psecuritypriv->extauth_bssid, get_my_bssid\(&pmlmeinfo->network\)\)\)\n\t\treturn;/)\n\t\treturn;/'
mutant "SAE failure: the stage left though the result could not be queued" ioctl_cfg80211.c \
	's/\tif \(report_join_res\(padapter, -1, status\) != _FAIL\)\n\t\tpmlmeinfo->state = WIFI_FW_NULL_STATE;/\tpmlmeinfo->state = WIFI_FW_NULL_STATE;\n\treport_join_res(padapter, -1, status);/'
mutant "SAE status: one taken before a new request still stands after it" rtw_mlme_ext.c \
	's/\t\t_rtw_memset\(padapter->securitypriv\.extauth_bssid, 0, ETH_ALEN\);\n//'
mutant "SAE status: acted on for whatever join runs on the command thread" ioctl_cfg80211.c \
	's/\n\t\t\|\| !rtw_sae_status_for_request\(padapter->securitypriv\.extauth_bssid, get_my_bssid\(&pmlmeinfo->network\)\)\) \{/) {/'
mutant "SAE asked: a success associates a join that asked for none" ioctl_cfg80211.c \
	's/rtw_sae_assoc_due\(psecuritypriv->extauth_asked,/rtw_sae_assoc_due(rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE),/'
mutant "SAE asked: the command thread associates a join that asked for none" ioctl_cfg80211.c \
	's/\t\t\|\| !padapter->securitypriv\.extauth_asked\n/\t\t|| !rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE)\n/'
mutant "SAE asked: a failure ends a join that asked for none" ioctl_cfg80211.c \
	's/rtw_sae_join_failed\(padapter->securitypriv\.extauth_asked,/rtw_sae_join_failed(rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE),/'
mutant "SAE asked: the command thread ends a join that asked for none" ioctl_cfg80211.c \
	's/rtw_sae_join_failed\(psecuritypriv->extauth_asked,/rtw_sae_join_failed(rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE),/'
mutant "SAE asked: the timer never retries the Open System frame of a join with a PMKSA" rtw_mlme_ext.c \
	's/\t\tif \(padapter->securitypriv\.extauth_asked\)\n\t\t\treturn;/\t\tif (rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE))\n\t\t\treturn;/'
mutant "SAE asked: the answer to a join's Open System frame goes to user space" rtw_mlme_ext.c \
	's/\t\tif \(padapter->securitypriv\.extauth_asked\) \{\n(\t\t\trtw_cfg80211_rx_mframe)/\t\tif (rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE)) {\n$1/'
mutant "SAE asked: decided by the auth type, a PMKSA for the BSS not looked at" rtw_mlme_ext.c \
	's/\t\textauth = sae && !rtw_join_pmksa_get\([^\n]*\);\n/\t\textauth = sae;\n/'
mutant "SAE asked: a join with a PMKSA keeps the algorithm of the connect" rtw_mlme_ext.c \
	's/\t\tif \(sae\)\n\t\t\tpadapter->securitypriv\.auth_alg = extauth \? WLAN_AUTH_SAE : WLAN_AUTH_OPEN;\n//'
mutant "SAE asked: written after the lock is let go" rtw_mlme_ext.c \
	's/(\t\tpadapter->securitypriv\.extauth_asked = extauth;\n)(\t\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);\n)/$2$1/'
mutant "SAE asked: written once the join is in its authentication stage" rtw_mlme_ext.c \
	's/\t\tpadapter->securitypriv\.extauth_asked = extauth;\n//; s/(void start_clnt_auth\([\s\S]*?\tpmlmeinfo->state \|= WIFI_FW_AUTH_STATE;\n)/$1#ifdef CONFIG_IOCTL_CFG80211\n\tpadapter->securitypriv.extauth_asked = extauth;\n#endif\n/'
mutant "SAE asked: every SAE join asks user space" rtw_mlme_ext.c \
	's/\tif \(extauth\) \{\n(\t\tRTW_PRINT\("SAE: start external auth)/\tif (sae) {\n$1/'
mutant "WPS config methods: an attribute of any length edited" $I \
	's/\tif \(!cm \|\| cm_len != 2 \|\| /\tif (!cm || /'
mutant "WPS config methods: an attribute of one byte edited" $I \
	's/cm_len != 2 \|\| ie_len < 2/cm_len < 1 || ie_len < 2/'
mutant "WPS config methods: an attribute of three bytes edited" $I \
	's/cm_len != 2 \|\| ie_len < 2/cm_len < 2 || ie_len < 2/'
mutant "WPS config methods: an element shorter than two bytes edited" $I \
	's/cm_len != 2 \|\| ie_len < 2 \|\| /cm_len != 2 || /'
mutant "WPS config methods: the room not looked at" $I \
	's/ \|\| ie_len > dst_size\)/)/'
mutant "WPS config methods: content behind the element edited" $I \
	's/\tif \(cm < ie \|\| \(u32\)\(cm - ie\) > ie_len - 2\)\n\t\treturn 0;\n//'
mutant "WPS config methods: content one byte past the element edited" $I \
	's/\(u32\)\(cm - ie\) > ie_len - 2\)/(u32)(cm - ie) > ie_len - 1)/'
mutant "WPS config methods: the element not copied" $I \
	's/\tmemcpy\(dst, ie, ie_len\);\n//'
mutant "WPS config methods: the first byte's bits cleared in the second" $I \
	's/\tdst\[off \+ 1\] &= ~\(u8\)clear;/\tdst[off + 1] \&= ~(u8)(clear >> 8);/'
mutant "WPS config methods: the second byte not cleared" $I \
	's/\tdst\[off \+ 1\] &= ~\(u8\)clear;\n//'
mutant "WPS config methods: the first byte not cleared" $I \
	's/\tdst\[off\] &= ~\(u8\)\(clear >> 8\);\n//'

S=rtw_security.c
mutant "memneq: the last byte not compared" rtw_memneq.h \
	's/for \(i = 0; i < len; i\+\+\)/for (i = 0; i + 1 < len; i++)/'
mutant "memneq: the first byte not compared" rtw_memneq.h \
	's/\t\td \|= a\[i\] \^ b\[i\];/\t\td |= i ? a[i] ^ b[i] : 0;/'
mutant "memneq: a difference in the top bit lost" rtw_memneq.h \
	's/return d != 0;/return (d \& 0x7f) != 0;/'
mutant "memneq: equal and unequal swapped" rtw_memneq.h \
	's/return d != 0;/return d == 0;/'
mutant "BIP: MIC compared at the wrong offset" $S \
	's/rtw_memneq\(mic, whdr_pos \+ flen - 8, 8\)/rtw_memneq(mic, whdr_pos + flen - 9, 8)/'
mutant "BIP: seven bytes of the MIC compared" $S \
	's/rtw_memneq\(mic, whdr_pos \+ flen - 8, 8\)/rtw_memneq(mic, whdr_pos + flen - 8, 7)/'
mutant "BIP: the IPN stored before the MIC is checked" $S \
	's/(\tif \(!rtw_memneq\(mic, whdr_pos \+ flen - 8, 8\)\) {\n)\t\t\*ipn = pkt_ipn;\n/\t*ipn = pkt_ipn;\n$1/'
mutant "BIP: the IPN of a frame taken not stored" $S \
	's/\t\t\*ipn = pkt_ipn;\n//'
mutant "BIP: a replayed IPN taken" $S \
	's/if \(pkt_ipn <= \*ipn\)/if (pkt_ipn < *ipn)/'
mutant "CCMP: MIC mismatch not reported" $S \
	's/RTW_INFO\("aes_decipher: MIC check failed\\n"\);\n\t\tres = _FAIL;/RTW_INFO("aes_decipher: MIC check failed\\n");/'
mutant "CCMP: payload without room for a MIC accepted" $S \
	's/\tif \(plen < 8\)\n\t\treturn _FAIL;\n//'
mutant "CCMP: MIC compared at the wrong offset" $S \
	's/rtw_memneq\(pframe \+ hdrlen \+ 8 \+ plen - 8, chain_buffer, 8\)/rtw_memneq(pframe + hdrlen + plen - 8, chain_buffer, 8)/'
mutant "CCMP: only the last byte of the MIC compared" $S \
	's/rtw_memneq\(pframe \+ hdrlen \+ 8 \+ plen - 8, chain_buffer, 8\)/rtw_memneq(pframe + hdrlen + 8 + plen - 1, chain_buffer + 7, 1)/'
mutant "CCMP: seven bytes of the MIC compared" $S \
	's/rtw_memneq\(pframe \+ hdrlen \+ 8 \+ plen - 8, chain_buffer, 8\)/rtw_memneq(pframe + hdrlen + 8 + plen - 8, chain_buffer, 7)/'
mutant "CCMP: MIC over one block less of the payload" $S \
	's/(\tpayload_remainder = \(plen - 8\) % 16;\n\tnum_blocks = \(plen - 8\) \/ 16;\n\n\t\/\* Find start of payload \*\/)/\tpayload_remainder = 0;\n\tnum_blocks = (plen - 8) \/ 16;\n\n\t\/* Find start of payload *\//'
# errors the two directions would share: only the known answers see these
mutant "CCMP: wrong flags in the first MIC block" $S \
	's/mic_iv\[0\] = 0x59;/mic_iv[0] = 0x41;/'
mutant "CCMP: first byte of address 1 not authenticated" $S \
	's/mic_header1\[4\] = mpdu\[4\];       \/\* A1 \*\//mic_header1[4] = 0;/'
mutant "CCMP: address 3 not authenticated" $S \
	's/mic_header2\[0\] = mpdu\[16\];    \/\* A3 \*\//mic_header2[0] = 0;/'
mutant "CCMP: packet number reversed in the nonce" $S \
	's/mic_iv\[i\] = pn_vector\[13 - i\];/mic_iv[i] = pn_vector[i - 8];/; s/ctr_preload\[i\] =    pn_vector\[13 - i\];/ctr_preload[i] =    pn_vector[i - 8];/'
mutant "CCMP: TID left out of the nonce" $S \
	's/mic_iv\[1\] = mpdu\[24\] & 0x0f;   \/\* mute bits 7-4   \*\//mic_iv[1] = 0;/; s/ctr_preload\[1\] = mpdu\[24\] & 0x0f;/ctr_preload[1] = 0;/'
mutant "CCMP: QoS control not authenticated" $S \
	's/mic_header2\[8\] = mpdu\[24\] & 0x0f; \/\* mute bits 15 - 4 \*\//mic_header2[8] = 0;/'
mutant "CCMP: Retry bit authenticated" $S \
	's/mic_header1\[3\] = mpdu\[1\] & \(qc_exists \? 0x47 : 0xc7\);/mic_header1[3] = mpdu[1] \& (qc_exists ? 0x4f : 0xcf);/'
mutant "AES: one S-box entry wrong" $S \
	's/0x63, 0x7c, 0x77, 0x7b,/0x63, 0x7c, 0x77, 0x7a,/'
mutant "CCMP: fragment number not authenticated" $S \
	's/mic_header2\[6\] = mpdu\[22\] & 0x0f;/mic_header2[6] = 0x00;/'
mutant "CCMP: sequence number authenticated" $S \
	's/mic_header2\[6\] = mpdu\[22\] & 0x0f;/mic_header2[6] = mpdu[22];/'
mutant "CCMP: +HTC bit of a QoS frame authenticated" $S \
	's/mic_header1\[3\] = mpdu\[1\] & \(qc_exists \? 0x47 : 0xc7\);/mic_header1[3] = mpdu[1] \& 0xc7;/'
mutant "CCMP: Order bit of a frame without QoS not authenticated" $S \
	's/mic_header1\[3\] = mpdu\[1\] & \(qc_exists \? 0x47 : 0xc7\);/mic_header1[3] = mpdu[1] \& 0x47;/'
mutant "CCMP: CF bits of the subtype authenticated" $S \
	's/mic_header1\[2\] = mpdu\[0\] & 0x8f;/mic_header1[2] = mpdu[0];/'
mutant "CCMP: HT Control counted into the authenticated length" $S \
	's/sint aad_len = 22 \+ \(a4_exists \? 6 : 0\) \+ \(qc_exists \? 2 : 0\);/sint aad_len = 22 + (a4_exists ? 6 : 0) + (qc_exists ? 2 : 0) + ((mpdu[1] \& 0x80) ? 4 : 0);/'
mutant "CCMP: address 4 not counted into the authenticated length" $S \
	's/sint aad_len = 22 \+ \(a4_exists \? 6 : 0\) \+ \(qc_exists \? 2 : 0\);/sint aad_len = 22 + (qc_exists ? 2 : 0);/'
mutant "CCMP: address 4 assumed from one DS bit" $S \
	's/\*a4_exists = is_data && \(pframe\[1\] & 0x03\) == 0x03;/*a4_exists = is_data \&\& (pframe[1] \& 0x03);/'
mutant "CCMP: QoS control assumed in every data frame" $S \
	's/\*qc_exists = is_data && \(pframe\[0\] & 0x80\);/*qc_exists = is_data;/'
mutant "CCMP: management frame given a QoS control" $S \
	's/\*qc_exists = is_data && \(pframe\[0\] & 0x80\);/*qc_exists = (pframe[0] \& 0x80) != 0;/'

G=rtw_ieee80211.c
mutant "P2P device address: a Device ID shorter than an address taken" $G \
	's/(P2P_ATTR_DEVICE_ID, NULL, 0, &len\);\n\tif \(addr) && len >= ETH_ALEN\)/$1)/'
mutant "P2P device address: a Device Info shorter than an address taken" $G \
	's/(P2P_ATTR_DEVICE_INFO, NULL, 0, &len\);\n\tif \(addr) && len >= ETH_ALEN\)/$1)/'
mutant "P2P device address: the Device ID attribute not looked for" $G \
	's/(addr = rtw_get_p2p_attr_content_n\(p2p_ie, p2p_ielen, )P2P_ATTR_DEVICE_ID, NULL/$1P2P_ATTR_DEVICE_INFO, NULL/'
mutant "P2P device address: the Device Info attribute not looked for" $G \
	's/(addr = rtw_get_p2p_attr_content_n\(p2p_ie, p2p_ielen, )P2P_ATTR_DEVICE_INFO, NULL/$1P2P_ATTR_DEVICE_ID, NULL/'
mutant "getters: element search with a negative limit" $G \
	's/if \(limit < 1 \|\| index < 0/if (index < 0/'
mutant "getters: element length handed out without its header" $G \
	's/\tif \(ielen\)\n\t\t\*ielen = 2u \+ e\.len;/\tif (ielen)\n\t\t*ielen = e.len;/'
mutant "getters: WPA version read from an element too short for it" $G \
	's/ie\.len < sizeof\(wpa_oui_type\) \+ 2/ie.len < sizeof(wpa_oui_type)/'
mutant "getters: WAPI suite read from an element too short for it" $G \
	's/ie\.id != _WAPI_IE_ \|\| ie\.len < 8/ie.id != _WAPI_IE_/'
mutant "getters: security elements searched in a frame shorter than its fixed fields" $G \
	's/in_len > fixed \? in_len - fixed : 0/in_len - fixed/'
mutant "getters: vendor attributes searched past their element" $G \
	's/\tif \(ielen > 2u \+ ie\[1\]\)\n\t\tielen = 2u \+ ie\[1\];\n//'
mutant "getters: vendor element shorter than its OUI taken" $G \
	's/ie\[0\] != WLAN_EID_VENDOR_SPECIFIC \|\| ie\[1\] < 4/ie[0] != WLAN_EID_VENDOR_SPECIFIC/'
mutant "getters: vendor element searched behind MAX_IE_SZ" $G \
	's/\tif \(in_len > MAX_IE_SZ\)\n\t\tin_len = MAX_IE_SZ;\n//'
mutant "getters: negative P2P search length not refused" $G \
	's/if \(!in_ie \|\| in_len < 0\) \{\n\t\trtw_warn_on\(1\);\n\t\tif \(p2p_ielen\)/if (!in_ie) {\n\t\trtw_warn_on(1);\n\t\tif (p2p_ielen)/'
mutant "getters: whole attribute handed out as its content" $G \
	's/n = content \? a\.len : a\.total;/n = a.len;/'
mutant "getters: merged P2P length kept in 8 bits" $G \
	's/(rtw_get_p2p_merged_ies_len\(u8 \*in_ie, u32 in_len\)\n\{\n(?:.*\n){3})\tu32 len = 0;/$1\tu8 len = 0;/'
mutant "getters: merged P2P length counts the OUIs" $G \
	's/len \+= ie\.len - 4;\n\t\}\n\n\treturn len \+ 4;\t/len += ie.len;\n\t}\n\n\treturn len + 4;\t/'
mutant "getters: merged P2P attributes copied with the OUIs" $G \
	's/\t\t\t\tmerge_ie \+= ie\.len - 4;/\t\t\t\tmerge_ie += ie.len;/'
mutant "WPA parser: header compared in an element shorter than it" $G \
	's/if \(wpa_ie_len < 8\)\n\t\treturn _FAIL;/if (wpa_ie_len <= 0)\n\t\treturn _FAIL;/'
mutant "WPA parser: length byte not compared with the length" $G \
	's/ \|\| \(\*\(wpa_ie \+ 1\) != \(u8\)\(wpa_ie_len - 2\)\)//'
mutant "WPA parser: group suite read from a rest shorter than it" $G \
	's/if \(left >= WPA_SELECTOR_LEN\) \{/if (left >= 1) {/'
mutant "WPA parser: pairwise list not checked against the rest" $G \
	's/count == 0 \|\| left < count \* WPA_SELECTOR_LEN/count == 0/'
mutant "WPA parser: AKM suite read from a rest shorter than it" $G \
	's/\t\tif \(left >= 6\) \{/\t\tif (left >= 2) {/'
mutant "RSN parser: element read at a length no element has" $G \
	's/if \(ie_len < 4 \|\| ie_len > 2 \+ 255\)/if (0)/'
mutant "RSN parser: a byte behind the AKM list refused" $G \
	's/(\/\* RSN cap \*\/\n\tif \(ie \+ ie_len < pos \+ 2\) \{\n)\t\tgoto exit;/$1\t\tif (ie + ie_len != pos)\n\t\t\tgoto err;\n\t\tgoto exit;/'
mutant "RSN parser: a byte behind the capabilities refused" $G \
	's/(\/\* PMKID \*\/\n\tif \(ie \+ ie_len < pos \+ 2\) \{\n)\t\tgoto exit;/$1\t\tif (ie + ie_len != pos)\n\t\t\tgoto err;\n\t\tgoto exit;/'
mutant "RSN parser: 1-3 bytes behind the PMKID list refused" $G \
	's/(\/\* Group Mgmt CS \*\/\n\tif \(ie \+ ie_len < pos \+ 4\) \{\n)\t\tgoto exit;/$1\t\tif (ie + ie_len != pos)\n\t\t\tgoto err;\n\t\tgoto exit;/'
mutant "RSN parser: length byte not compared with the length" $G \
	's/\*ie != WLAN_EID_RSN \|\| \*\(ie \+ 1\) != ie_len - 2/*ie != WLAN_EID_RSN/'
mutant "RSN parser: group suite taken from an element that ends before it" $G \
	's/(\/\* Group CS \*\/\n\t)if \(ie \+ ie_len < pos \+ 4\) \{/$1if (0) {/'
mutant "RSN parser: pairwise list not checked against the element" $G \
	's/if \(ie \+ ie_len < pos \+ 4 \* cnt\) \{/if (0) {/'
mutant "RSN parser: AKM list not checked against the element" $G \
	's/(info->pcs_list = \(u8 \*\)pos;[\s\S]*?)if \(ie \+ ie_len < pos \+ 4 \* cnt\) \{/$1if (0) {/'
mutant "RSN parser: capabilities taken from an element that ends before them" $G \
	's/(\/\* RSN cap \*\/\n\t)if \(ie \+ ie_len < pos \+ 2\) \{/$1if (0) {/'
mutant "RSN parser: PMKID list not checked against the element" $G \
	's/if \(ie \+ ie_len < pos \+ 16 \* cnt\) \{/if (0) {/'
mutant "RSN parser: group management suite taken from an element that ends before it" $G \
	's/(\/\* Group Mgmt CS \*\/\n\t)if \(ie \+ ie_len < pos \+ 4\) \{/$1if (0) {/'
mutant "RSN cipher named: an element without the field names one" $G \
	's/ == _SUCCESS && info\.gmcs != NULL;/ == _SUCCESS;/'
mutant "RSN cipher named: another element than the RSN element read" $G \
	's/rtw_get_ie\(ies, WLAN_EID_RSN, &rsn_len, \(sint\)ies_len\)/rtw_get_ie(ies, _VENDOR_SPECIFIC_IE_, \&rsn_len, (sint)ies_len)/'
mutant "PMKID rewrite: an element that does not parse rewritten" $G \
	's/\tif \(rtw_rsne_info_parse\(ie, ie_len, &info\) != _SUCCESS\)\n\t\treturn 0;\n/\trtw_rsne_info_parse(ie, ie_len, \&info);\n/'
# Without the guard the place of the count is two bytes behind a null
# pointer. One compiler's sanitizer reports that arithmetic and another's
# does not, and the length computed from it fails the buffer check by the
# element's address: the source check ("make wiring") holds the guard.
mutant "PMKID rewrite: a count written into an element that ends before its capabilities" $G \
	's/\tif \(!info\.cap\)\n\t\treturn ie_len;\n//'
mutant "RSN parser: a count of PMKIDs with no list behind it taken for an element without a list" $G \
	's/\tif \(ie \+ ie_len < pos \+ 16 \* cnt\) \{\n\t\tgoto err;\n\t\}/\tif (ie + ie_len < pos + 16 * cnt) {\n\t\tif (ie + ie_len != pos)\n\t\t\tgoto err;\n\t\tgoto exit;\n\t}/'
mutant "PMKID rewrite: the rest of the element taken from the first PMKID" $G \
	's/rest = info\.pmkid_list \? info\.pmkid_list \+ 16 \* info\.pmkid_cnt : pos;/rest = info.pmkid_list ? info.pmkid_list : pos;/'
mutant "PMKID rewrite: a byte behind the capabilities dropped for the count" $G \
	's/rest = info\.pmkid_list \? info\.pmkid_list \+ 16 \* info\.pmkid_cnt : pos;/rest = info.pmkid_list ? info.pmkid_list + 16 * info.pmkid_cnt : ie + ie_len;/'
mutant "PMKID rewrite: an element grown past its buffer" $G \
	's/if \(len > ie_max \|\| len > 2 \+ 255\)/if (len > 2 + 255)/'
mutant "PMKID rewrite: a buffer that the element fills refused" $G \
	's/if \(len > ie_max \|\| len > 2 \+ 255\)/if (len >= ie_max || len > 2 + 255)/'
mutant "PMKID rewrite: an element grown past its length byte" $G \
	's/if \(len > ie_max \|\| len > 2 \+ 255\)/if (len > ie_max)/'
mutant "PMKID rewrite: an element of 257 bytes refused" $G \
	's/if \(len > ie_max \|\| len > 2 \+ 255\)/if (len > ie_max || len >= 2 + 255)/'
mutant "PMKID rewrite: what follows the list left where it was" $G \
	's/\t_rtw_memmove\(pos \+ 2 \+ 16 \* cnt, rest, rest_len\);\n//'
mutant "PMKID rewrite: what follows the list moved by a copy that may not overlap" $G \
	's/_rtw_memmove\(pos \+ 2 \+ 16 \* cnt, rest, rest_len\);/_rtw_memcpy(pos + 2 + 16 * cnt, rest, rest_len);/'
mutant "PMKID rewrite: the length byte left as it was" $G \
	's/(RTW_PUT_LE16\(pos, cnt\);[\s\S]*?)\tie\[1\] = \(u8\)\(len - 2\);\n/$1/'
mutant "association request: the cached PMKID written into the elements of the join" rtw_mlme_ext.c \
	's/rtw_rsn_sync_pmkid\(padapter, rsne_buf, pIE->Length \+ 2, sizeof\(rsne_buf\), cached \? pmkid : NULL\)/rtw_rsn_sync_pmkid(padapter, (u8 *)pIE, pIE->Length + 2, sizeof(rsne_buf), cached ? pmkid : NULL)/'
mutant "association request: the cached PMKID written into a copy shorter than an element" rtw_mlme_ext.c \
	's/u8 rsne_buf\[2 \+ 255\];/u8 rsne_buf[255];/'
mutant "association request: the RSN element sent as the join has it, not as rewritten" rtw_mlme_ext.c \
	's/rtw_mgnt_set_ie\(padapter, pframe, end, EID_WPA2, rsne\[1\], rsne \+ 2, /rtw_mgnt_set_ie(padapter, pframe, end, EID_WPA2, pIE->Length, pIE->data, /'
mutant "association request: the RSN element put with no test of the frame's room" rtw_mlme_ext.c \
	's/rtw_mgnt_set_ie\(padapter, pframe, end, EID_WPA2, /rtw_set_ie(pframe, EID_WPA2, /'
mutant "association event: a string longer than the event written" mlme_linux.c \
	's/\t\tif \(sizeof\(head\) \+ 2 \* len \+ 1 > IW_CUSTOM_MAX\)\n\t\t\treturn;\n//'
mutant "association event: the string compared with its size after it is written" mlme_linux.c \
	's/(\t\tif \(sizeof\(head\) \+ 2 \* len \+ 1 > IW_CUSTOM_MAX\)\n\t\t\treturn;\n)([\s\S]*?\t\tbuff = rtw_zmalloc\(IW_CUSTOM_MAX\);\n)/$2$1/'
mutant "association event: the bytes of the element counted in eight bits" mlme_linux.c \
	's/\tuint\tlen, i;\n\tu8\t\*buff, \*p;/\tuint\tlen;\n\tu8\t*buff, *p, i;/'
mutant "width: taken from an HT operation element of one byte" $G \
	's/if \(ht_op_ie && ht_op_ielen >= 2\) \{/if (ht_op_ie \&\& ht_op_ielen) {/'
mutant "width: primary channel taken from an empty HT operation element" $G \
	's/if \(ht_op_ie && ht_op_ielen >= 2\) \{/if (ht_op_ie) {/'
mutant "action frame: category read from a frame that ends with its header" $G \
	's/\tif \(frame_len < sizeof\(struct rtw_ieee80211_hdr_3addr\) \+ 1\)\n\t\treturn _FALSE;\n//'
mutant "action frame: action code read from a body of one byte" $G \
	's/\t\tif \(frame_len < sizeof\(struct rtw_ieee80211_hdr_3addr\) \+ 2\)\n\t\t\treturn _FALSE;\n//'
mutant "action frame: a Wi-Fi Direct frame needs an action code" $G \
	's/\tcase RTW_WLAN_CATEGORY_P2P: \/\* vendor-specific \*\/\n\t\tbreak;\n//'
# rtw_bcn_sec_parse(): the security elements of an AP's beacon data
mutant "beacon security: an RSN element that does not parse counts as absent" $G \
	's/(&sec->akm, &sec->mfp_opt\)) != _SUCCESS\)\n\t\t\t\treturn _FAIL;\n\t\t\tsec->rsn = 1;/$1 == _SUCCESS)\n\t\t\t\tsec->rsn = 1;/'
mutant "beacon security: a WPA element that does not parse counts as absent" $G \
	's/(&group, &pairwise, NULL\)) != _SUCCESS\)\n\t\t\t\treturn _FAIL;\n\t\t\tsec->wpa = 1;\n(\t\t\tsec->wpa_group_cipher = group;\n\t\t\tsec->wpa_pairwise_cipher = pairwise;\n)/$1 == _SUCCESS) {\n\t\t\tsec->wpa = 1;\n$2\t\t\t}\n/'
mutant "beacon security: an empty vendor element ends the search for the WPA element" $G \
	's/(\t\t\tsec->wpa_pairwise_cipher = pairwise;\n\t\t\})\n/$1 else if (ie.id == _WPA_IE_ID_ && ie.len == 0) {\n\t\t\treturn _SUCCESS;\n\t\t}\n/'
mutant "beacon security: the start of a cut element at the end is not looked at" $G \
	's/\tif \(it\.remain && \(it\.pos\[0\] == _WPA2_IE_ID_ \|\| it\.pos\[0\] == _WPA_IE_ID_\)\)\n\t\treturn _FAIL;\n//'
mutant "beacon security: the start of a cut RSN element at the end is taken" $G \
	's/if \(it\.remain && \(it\.pos\[0\] == _WPA2_IE_ID_ \|\| (it\.pos\[0\] == _WPA_IE_ID_)\)\)/if (it.remain && $1)/'
mutant "beacon security: the start of a cut vendor element at the end is taken" $G \
	's/if \(it\.remain && \((it\.pos\[0\] == _WPA2_IE_ID_) \|\| it\.pos\[0\] == _WPA_IE_ID_\)\)/if (it.remain && $1)/'
mutant "beacon security: every vendor element is read as the WPA element" $G \
	's/ && !sec->wpa\n\t\t\t   && rtw_ie_body_starts\(ie\.data, ie\.len, RTW_WPA_OUI_TYPE, WPA_SELECTOR_LEN\)\) \{/ && !sec->wpa) {/'
mutant "beacon security: a second RSN element is parsed over the first" $G \
	's/if \(ie\.id == _WPA2_IE_ID_ && !sec->rsn\) \{/if (ie.id == _WPA2_IE_ID_) {/'
mutant "beacon security: an RSN element that was read is not reported" $G \
	's/\t\t\tsec->rsn = 1;\n//'
mutant "beacon security: a WPA element that was read is not reported" $G \
	's/\t\t\tsec->wpa = 1;\n//'
mutant "beacon security: the WPA group cipher is not handed on" $G \
	's/\t\t\tsec->wpa_group_cipher = group;\n//'
mutant "beacon security: the WPA pairwise ciphers are not handed on" $G \
	's/\t\t\tsec->wpa_pairwise_cipher = pairwise;\n//'
mutant "beacon security: the answer of an earlier call is left in place" $G \
	's/\t_rtw_memset\(sec, 0, sizeof\(\*sec\)\);\n\tsec->mfp_opt = MFP_NO;\n//'

mutant "control frame sender keeps the bandwidth signaling bit" rtw_rx_frame.h \
	's/\tpeer\[0\] &= 0xfe;\n//'
R=rtw_recv.c
mutant "control frame sender looked up by the raw address" $R \
	's/psta = rtw_get_stainfo\(pstapriv, peer\);/psta = rtw_get_stainfo(pstapriv, get_addr2_ptr(pframe));/'
mutant "control frame sender never worked out" $R \
	's/\trtw_rx_ctrl_frame_peer\(pframe, peer\);\n//'
mutant "defrag: a replaced pairwise key keeps the queued fragments" $R \
	's/\tif \(pairwise && key->installed\)\n\t\trtw_rx_defrag_flush\(adapter, container_of\(key, struct sta_info, rx_key\)\);\n//'
mutant "defrag: fragments dropped after the key state changed" $R \
	's/(\tif \(pairwise && key->installed\)\n\t\trtw_rx_defrag_flush\(adapter, container_of\(key, struct sta_info, rx_key\)\);\n)(\trtw_rx_key_set\([^\n]*\n)/$2$1/'
mutant "defrag: fragments dropped at a first key too" $R \
	's/\tif \(pairwise && key->installed\)\n\t\trtw_rx_defrag_flush/\tif (pairwise)\n\t\trtw_rx_defrag_flush/'
mutant "defrag: software decryption does not change keys at the hand-over" $R \
	's/\tif \(pairwise\)\n\t\trtw_rx_key_sw_take\(key, container_of\(key, struct sta_info, rx_key\)\);\n//'
mutant "defrag: software decryption changes keys before the fragments are dropped" $R \
	's/(\tif \(pairwise && key->installed\)\n\t\trtw_rx_defrag_flush\([^\n]*\n)(\trtw_rx_key_set\([^\n]*\n)(\tif \(pairwise\)\n\t\trtw_rx_key_sw_take\([^\n]*\n)/$3$1$2/'
mutant "defrag: software decryption changes keys after the walk is let in" $R \
	's/(\tif \(pairwise\)\n\t\trtw_rx_key_sw_take\([^\n]*\n)(\tif \(pairwise\)\n\t\trtw_rx_key_guard_arm\([^\n]*\n\trtw_rx_walker_release\(adapter\);\n)/$2$1/'
mutant "defrag: the key RX takes over is not the station's" $R \
	's/_rtw_memcpy\(key->sw_key, sta->dot118021x_UncstKey\.skey, sizeof\(key->sw_key\)\);\n//'
mutant "defrag: the MIC key RX takes over is not the station's" $R \
	's/_rtw_memcpy\(key->sw_mic, sta->dot11tkiprxmickey\.skey, sizeof\(key->sw_mic\)\);\n//'
mutant "defrag: the MIC check reads the key in the station entry" $R \
	's/mickey = &stainfo->rx_key\.sw_mic\[0\];/mickey = &stainfo->dot11tkiprxmickey.skey[0];/'

W=rtw_security.c
mutant "defrag: TKIP decrypts with the key in the station entry" $W \
	's/(prwskey = psecuritypriv->dot118021XGrpKey\[prxattrib->key_index\]\.skey;\n\t+prwskeylen = 16;\n\t+\} else \{\n\t+\/\* the pairwise key as RX took it over \(rtw_rx_key_install\(\)\) \*\/\n\t+)prwskey = &stainfo->rx_key\.sw_key\[0\];/$1prwskey = &stainfo->dot118021x_UncstKey.skey[0];/'
mutant "defrag: CCMP decrypts with the key in the station entry" $W \
	's/(\} else \{\n\t+\/\* the pairwise key as RX took it over \(rtw_rx_key_install\(\)\) \*\/\n\t+)prwskey = &stainfo->rx_key\.sw_key\[0\];(\n\t+\}\n\n\t+length = )/$1prwskey = &stainfo->dot118021x_UncstKey.skey[0];$2/'
mutant "WEP: ICV not compared" $W \
	's/\treturn !rtw_memneq\(icv, payload \+ length - 4, 4\);/\treturn 1 || !rtw_memneq(icv, payload + length - 4, 4);/'
mutant "WEP: first ICV byte not compared" $W \
	's/rtw_memneq\(icv, payload \+ length - 4, 4\)/rtw_memneq(icv + 1, payload + length - 3, 3)/'
mutant "WEP: last ICV byte not compared" $W \
	's/rtw_memneq\(icv, payload \+ length - 4, 4\)/rtw_memneq(icv, payload + length - 4, 3)/'
mutant "WEP: body without room for an ICV checked" $W \
	's/\tif \(length < 4\)\n\t\treturn 0;\n\tcrc = getcrc32/\tcrc = getcrc32/'
mutant "WEP: a key slot without a key decrypts" $W \
	's/\treturn keylength == 5 \|\| keylength == 13;/\treturn keylength <= 13;/'
mutant "WEP: a 13-byte key slot refused" $W \
	's/\treturn keylength == 5 \|\| keylength == 13;/\treturn keylength == 5;/'
K=rtw_security.c
mutant "same key: an empty key counts as the one in place" $K \
	's/int same = len && rtw_key_bytes_same\(k, key, len\);/int same = rtw_key_bytes_same(k, key, len);/'
mutant "same key: TKIP MIC keys not compared" $K \
	's/\n\tif \(cipher == _TKIP_\)\n\t\tsame &= [^;]*;\n//'
mutant "same key: MIC keys of a short TKIP key read" $K \
	's/same &= key_len >= 32\n\t\t\t&& /same \&= /'
mutant "same key: RX MIC key not compared" $K \
	's/ & rtw_key_bytes_same\(rxmic, key \+ 24, 8\)//'
mutant "same key: only 15 key bytes compared" $K \
	's/u32 len = key_len > 16 \? 16 : key_len;/u32 len = key_len > 15 ? 15 : key_len;/'
mutant "group: the guard marks a new key ID before its bytes are in place" $K \
	's/(\tif \(cipher == _NO_PRIVACY_\)\n\t\tsec->grp_key_in_place &= ~BIT\(idx\);\n)/$1\telse\n\t\tsec->grp_key_in_place |= BIT(idx);\n/'
mutant "group: a removed key still remembered" $K \
	's/sec->grp_key_in_place &= ~BIT\(idx\);/sec->grp_key_in_place \&= 0xff;/'
mutant "group: key IDs 4 and 5 taken as group key IDs" $K \
	's/\tif \(idx >= 4\)\n\t\treturn _FALSE;\n\n\tif \(rtw_key_reinstall\(/\tif (rtw_key_reinstall(/'
mutant "group: compared against key ID 0" $K \
	's/sec->dot118021XGrpKey\[idx\]\.skey, sec->dot118021XGrptxmickey/sec->dot118021XGrpKey[0].skey, sec->dot118021XGrptxmickey/'
mutant "pairwise: a forgotten key counts as in place" $K \
	's/return rtw_key_reinstall\(psta->bpairwise_key_installed == _TRUE,/return rtw_key_reinstall(1,/'
mutant "BIP: key IDs below 4 answered" $K \
	's/\tif \(idx < 4 \|\| idx > BIP_MAX_KEYID\)\n/\tif (idx > BIP_MAX_KEYID)\n/'
mutant "BIP: key IDs above 5 answered" $K \
	's/\tif \(idx < 4 \|\| idx > BIP_MAX_KEYID\)\n/\tif (idx < 4)\n/'
mutant "BIP: a new key not remembered" $K \
	's/\n\tsec->grp_key_in_place \|= BIT\(idx\);\n\treturn _FALSE;\n/\n\treturn _FALSE;\n/'
mutant "BIP: whether a key is in place ignored" $K \
	's/rtw_key_reinstall\(\(sec->grp_key_in_place & BIT\(idx\)\) != 0, _BIP_, _BIP_/rtw_key_reinstall(1, _BIP_, _BIP_/'
mutant "BIP: compared against the data group key store" $K \
	's/sec->dot11wBIPKey\[idx\]\.skey, NULL, NULL/sec->dot118021XGrpKey[idx].skey, NULL, NULL/'
H=rtw_security.h
mutant "WEP copy: the stored length is read, past the bytes handed over" $H \
	's/_rtw_memcpy\(slot, key, key_len < len \? key_len : len\);/_rtw_memcpy(slot, key, len);/'
mutant "WEP copy: the slot is not zeroed behind the key" $H \
	's/\t_rtw_memset\(slot, 0, len\);\n//'
mutant "WEP copy: a key longer than its stored length is written past it" $H \
	's/_rtw_memcpy\(slot, key, key_len < len \? key_len : len\);/_rtw_memcpy(slot, key, key_len > 16 ? 16 : key_len);/'
mutant "WEP copy: the whole slot is zeroed, past the stored length" $H \
	's/\t_rtw_memset\(slot, 0, len\);/\t_rtw_memset(slot, 0, 16);/'
mutant "alg: WEP104 not told by its length" $H \
	's/return key_len == 13 \? _WEP104_ : _WEP40_;/return _WEP40_;/'
mutant "alg: TKIP taken for CCMP" $H \
	's/if \(strcmp\(alg, "TKIP"\) == 0\)\n\t\treturn _TKIP_;/if (strcmp(alg, "TKIP") == 0)\n\t\treturn _AES_;/'
mutant "alg: a name it does not know taken as CCMP" $H \
	's/(return key_len == 13 \? _WEP104_ : _WEP40_;\n)\treturn _NO_PRIVACY_;/$1\treturn _AES_;/'

K=rtw_tx_key.h
mutant "tx key: a command of an association that is over hands its key to the MAC" $K \
	's/\tif \(has_session && !same_session\)\n\t\treturn 0;\n//'
mutant "tx key: a command that names no association never hands its key to the MAC" $K \
	's/if \(has_session && !same_session\)/if (!same_session)/'
mutant "tx key: a command in its own association skips the count" $K \
	's/(\tif \(has_session && !same_session\)\n\t\treturn 0;\n)/$1\tif (has_session)\n\t\treturn 1;\n/'
mutant "tx key: the hold does not hold" $K \
	's/return gen \| RTW_TX_KEY_HOLD;/return gen;/'
mutant "tx key: a held station is not seen as held" $K \
	's/return gen & RTW_TX_KEY_HOLD;/return 0;/'
mutant "tx key: the release keeps the hold" $K \
	's/return gen & \(u8\)~RTW_TX_KEY_HOLD;/return gen;/'
mutant "tx key: a bump does not move the count" $K \
	's/return \(u8\)\(gen \+ 2\);/return gen;/'
mutant "tx key: a bump moves the hold" $K \
	's/return \(u8\)\(gen \+ 2\);/return (u8)(gen + 1);/'
mutant "tx key: the switch does not release" $K \
	's/return rtw_tx_key_release\(rtw_tx_key_bump\(gen\)\);/return rtw_tx_key_bump(gen);/'
mutant "tx key: the switch does not move the count" $K \
	's/return rtw_tx_key_release\(rtw_tx_key_bump\(gen\)\);/return rtw_tx_key_release(gen);/'
mutant "tx key: a frame is stale during the hold of its own count" $K \
	's/if \(!\(\(sta_gen \^ frame_gen\) & \(u8\)~RTW_TX_KEY_HOLD\)\)/if (!(sta_gen ^ frame_gen))/'
mutant "tx key: no frame is stale" $K \
	's/return encrypt && !sw_encrypt;/return 0;/'
mutant "tx key: a software-encrypted frame is stale" $K \
	's/return encrypt && !sw_encrypt;/return encrypt;/'
mutant "tx key: an unencrypted frame is stale" $K \
	's/return encrypt && !sw_encrypt;/return !sw_encrypt;/'
mutant "tx key: a command is current during a hold" $K \
	's/return !rtw_tx_key_held\(sta_gen\) && sta_gen == cmd_gen;/return rtw_tx_key_release(sta_gen) == rtw_tx_key_release(cmd_gen);/'
mutant "tx key: every command is current" $K \
	's/return !rtw_tx_key_held\(sta_gen\) && sta_gen == cmd_gen;/return 1;/'
mutant "tx key: no command is current" $K \
	's/return !rtw_tx_key_held\(sta_gen\) && sta_gen == cmd_gen;/return 0;/'
mutant "tx key: a key that leaves the CAM keeps the count" $K \
	's/return was_in_hw \? rtw_tx_key_bump\(gen\) : gen;/return gen;/'
mutant "tx key: a clear of a key that was not in the CAM moves the count" $K \
	's/return was_in_hw \? rtw_tx_key_bump\(gen\) : gen;/return rtw_tx_key_bump(gen);/'
mutant "tx key: a key the MAC never had is drained" $K \
	's/return key_in_hw && \(kind == RTW_KEY_REPLACE/return (kind == RTW_KEY_REPLACE/'
mutant "tx key: no drain before a removal" $K \
	's/\(kind == RTW_KEY_REPLACE \|\| kind == RTW_KEY_REMOVE\)/(kind == RTW_KEY_REPLACE)/'
mutant "tx key: no drain before a replacement" $K \
	's/\(kind == RTW_KEY_REPLACE \|\| kind == RTW_KEY_REMOVE\)/(kind == RTW_KEY_REMOVE)/'
mutant "tx key: a removal waits for the station queues" $K \
	's/return kind == RTW_KEY_REPLACE \? RTW_TX_DRAIN_QUEUES : RTW_TX_DRAIN_AIR;/return RTW_TX_DRAIN_QUEUES;/'
mutant "tx key: a replacement does not wait for the station queues" $K \
	's/return kind == RTW_KEY_REPLACE \? RTW_TX_DRAIN_QUEUES : RTW_TX_DRAIN_AIR;/return RTW_TX_DRAIN_AIR;/'
mutant "tx key: the drain waits on a device that is gone" $K \
	's/\tif \(stopping\)\n\t\treturn RTW_TX_DRAIN_STOP;\n//'
mutant "tx key: the drain leaves queued frames behind" $K \
	's/phase == RTW_TX_DRAIN_QUEUES && !sta_queued/phase == RTW_TX_DRAIN_QUEUES/'
mutant "tx key: the drain does not wait for transfers" $K \
	's/&& !bufs_out && !chip_queued/\&\& !chip_queued/'
mutant "tx key: the drain does not wait for the chip" $K \
	's/&& !bufs_out && !chip_queued/\&\& !bufs_out/'
mutant "tx key: the drain has no bound" $K \
	's/\tif \(elapsed_ms >= RTW_TX_KEY_DRAIN_MS\)\n\t\treturn RTW_TX_DRAIN_TIMEOUT;\n//'
mutant "tx key: the drain runs past its bound" $K \
	's/elapsed_ms >= RTW_TX_KEY_DRAIN_MS/elapsed_ms > RTW_TX_KEY_DRAIN_MS/'
mutant "tx key: an outcome of the drain moves" $K \
	's/\tif \(rtw_tx_key_drain_over\(phase\)\)\n\t\treturn phase;\n//'
mutant "tx key: the wait never moves the count" $K \
	's/return from == RTW_TX_DRAIN_QUEUES && to != RTW_TX_DRAIN_QUEUES;/return 0;/'
mutant "tx key: the count moves only when the wait goes on to AIR" $K \
	's/return from == RTW_TX_DRAIN_QUEUES && to != RTW_TX_DRAIN_QUEUES;/return from == RTW_TX_DRAIN_QUEUES \&\& to == RTW_TX_DRAIN_AIR;/'
mutant "tx key: the count moves while the wait stays in QUEUES" $K \
	's/return from == RTW_TX_DRAIN_QUEUES && to != RTW_TX_DRAIN_QUEUES;/return from == RTW_TX_DRAIN_QUEUES;/'
mutant "tx key: a look before the move ends the wait" $K \
	's/return phase == RTW_TX_DRAIN_DONE \? RTW_TX_DRAIN_AIR : phase;/return phase;/'
mutant "tx key: a removal holds without moving the count" $K \
	's/start\) \? rtw_tx_key_bump\(gen\) : gen;/start) ? gen : gen;/'
mutant "tx key: a replacement moves the count with its hold" $K \
	's/start\) \? rtw_tx_key_bump\(gen\) : gen;/start) ? rtw_tx_key_bump(gen) : rtw_tx_key_bump(gen);/'
mutant "tx key: a new key's numbers start over" $K \
	's/return old_pn > seq \? old_pn : seq;/return seq;/'
mutant "tx key: a new key draws the station's last number again" $K \
	's/return old_pn > seq \? old_pn : seq;/return old_pn > seq ? old_pn - 1 : seq;/'
mutant "tx key: a new key starts below the caller's number" $K \
	's/return old_pn > seq \? old_pn : seq;/return old_pn;/'
mutant "tx key: a clear without a CAM entry waits" $K \
	's/return cam_entry && \(!sta_found \|\| was_in_hw\);/return !sta_found || was_in_hw;/'
mutant "tx key: a clear for a station that is gone does not wait" $K \
	's/return cam_entry && \(!sta_found \|\| was_in_hw\);/return cam_entry && was_in_hw;/'
mutant "tx key: a clear of a key in the MAC does not wait" $K \
	's/return cam_entry && \(!sta_found \|\| was_in_hw\);/return cam_entry && !sta_found;/'
mutant "tx key: every clear with an entry waits" $K \
	's/return cam_entry && \(!sta_found \|\| was_in_hw\);/return cam_entry;/'
mutant "tx key: a keyless station gets data in the clear" $K \
	's/return !has_key && uses_8021x;/return 0;/'
mutant "tx key: a station of an open BSS is refused data" $K \
	's/return !has_key && uses_8021x;/return !has_key;/'
mutant "tx key: a station with a key is refused data" $K \
	's/return !has_key && uses_8021x;/return uses_8021x;/'
mutant "tx key: a TDLS frame draws a second packet number without the lock" rtw_xmit.c \
	's/(\tif \(pattrib->iv_len\) \{\n)(\t\t_rtw_memcpy\(pframe, pattrib->iv, pattrib->iv_len\);\n\t\tpframe \+= pattrib->iv_len;\n\n\t\}\n\n\tllc_sz = rtw_put_snap)/$1\t\tAES_IV(pattrib->iv, psta->dot11txpn, 0);\n$2/'
mutant "tx key: a TDLS frame built for a station nothing was bound for" rtw_xmit.c \
	's/\tpsta = pattrib->psta;\n\tif \(psta == NULL\) \{\n\t\tres = _FAIL;\n\t\tgoto exit;\n\t\}/\tpsta = pattrib->psta ? pattrib->psta : rtw_get_stainfo(\&padapter->stapriv, pattrib->ra);/'
mutant "tx key: a TDLS frame goes on after its key could not be bound" rtw_xmit.c \
	's/\tif \(res == _FAIL\)\n\t\tpattrib->psta = NULL;\n//'

# the model, where it stands for driver behavior or checks itself
T=test_txkey.c
mutant "tx key model: a rejoin restarts the station's numbers" $T \
	's/(\tif \(m_clear\(s, r, c\)\)\n\t\tc->wipe_left\+\+;\n)/$1\ts->pn = 0;\n/'
mutant "tx key model: frames a wipe left behind skip the pair check" $T \
	's/\tif \(key\) \{/\tif (key && f.residual != M_CLEARED) {/'
mutant "tx key model: frames a hand-over left behind skip the pair check" $T \
	's/\tif \(key\) \{/\tif (key && f.residual != M_BOUND) {/'

# the set-key handlers: the steps of a key install and their order
C=ioctl_cfg80211.c
L=ioctl_linux.c
site_mutant "sites: an AP pairwise install without the same-key guard" $C \
	's/\t+if \(rtw_pairwise_key_reinstall\(psta, [^\n]*\n[^\n]*\)\)\n\t+goto exit;\n//'
site_mutant "sites: a station pairwise install whose guard does not leave" $L \
	's/(\t+if \(rtw_pairwise_key_reinstall\(psta, [^\n]*\n[^\n]*\)\)\n\t+)goto exit;\n/$1;\n/'
site_mutant "sites: a pairwise guard asked and not heeded" $C \
	's/if \(rtw_pairwise_key_reinstall\(psta, /if (0 \&\& rtw_pairwise_key_reinstall(psta, /'
site_mutant "sites: the transmit number of a new key starts over" $L \
	's/dot11txpn\.val = rtw_tx_key_first_pn\(RTW_GET_LE64\(param->u\.crypt\.seq\), psta->dot11txpn\.val\);/dot11txpn.val = RTW_GET_LE64(param->u.crypt.seq);/'
site_mutant "sites: the transmit number continues from the call's number alone" $C \
	's/rtw_tx_key_first_pn\(RTW_GET_LE64\(param->u\.crypt\.seq\), psta->dot11txpn\.val\);/rtw_tx_key_first_pn(RTW_GET_LE64(param->u.crypt.seq), 0);/'
site_mutant "sites: the transmit number written twice" $C \
	's/(\t+psta->dot11txpn\.val = rtw_tx_key_first_pn\([^\n]*\n)/$1$1/'
site_mutant "sites: the transmit number written after the hand-over ended" $C \
	's/(\t+psta->dot11txpn\.val = rtw_tx_key_first_pn\([^\n]*\n)(.*?)(\t+rtw_tx_key_handover_end\(padapter, psta\);\n)/$2$3$1/s'
site_mutant "sites: the transmit number written before the hand-over began" $L \
	's/(\t+\/\* a key the MAC holds[^\n]*\n\t+psta = rtw_tx_key_handover_begin\()/\t\t\t\t\tpsta->dot11txpn.val = rtw_tx_key_first_pn(RTW_GET_LE64(param->u.crypt.seq), psta->dot11txpn.val);\n$1/'
site_mutant "sites: the receive number takes the transmit floor" $C \
	's/psta->dot11rxpn\.val = RTW_GET_LE64\(param->u\.crypt\.seq\);/psta->dot11rxpn.val = psta->dot11txpn.val;/'
site_mutant "sites: the receive number not written" $L \
	's/\t+psta->dot11rxpn\.val = RTW_GET_LE64\(param->u\.crypt\.seq\);\n//'
site_mutant "sites: the receive number written before the guard" $L \
	's/(\t+\/\* the key the station already has[^\n]*\n\t+if \(rtw_pairwise_key_reinstall\()/\t\t\t\t\tpsta->dot11rxpn.val = RTW_GET_LE64(param->u.crypt.seq);\n$1/'
site_mutant "sites: the receive replay state not installed" $C \
	's/\t+if \(rtw_rx_key_install_sta\([^\n]*\n(\t+)\t(sta_cmd = rtw_[a-z_]*_session\([^\n]*\n)/$1$2/'
site_mutant "sites: the receive number written after the hand-over ended" $L \
	's/(\t+psta->dot11rxpn\.val = RTW_GET_LE64\(param->u\.crypt\.seq\);\n)(.*?)(\t+rtw_tx_key_handover_end\(padapter, psta\);\n)/$2$3$1/s'
site_mutant "sites: a station marked as having its key after the hand-over ended" $C \
	's/(\t+psta->bpairwise_key_installed = _TRUE;\n)(.*?)(\t+rtw_tx_key_handover_end\(padapter, psta\);\n)/$2$3$1/s'
site_mutant "sites: the receive replay state installed without the session of the lookup" $C \
	's/if \(rtw_rx_key_install_sta\(padapter, psta, sta_session, /if (rtw_rx_key_install_sta(padapter, psta, 0, /'
site_mutant "sites: the set-key command made whatever the replay state found" $L \
	's/\t+if \(rtw_rx_key_install_sta\(([^\n]*)\)\)\n(\t+)\t(sta_cmd = rtw_[a-z_]*_session\()/$2rtw_rx_key_install_sta($1);\n$2$3/'
site_mutant "sites: the station set-key command made without the session" $C \
	's/rtw_setstakey_cmd_session\(padapter, psta, sta_session, sta_open\);/rtw_setstakey_cmd(padapter, psta, UNICAST_KEY, _TRUE);/'
site_mutant "sites: the AP set-key command made for no session" $L \
	's/rtw_ap_set_pairwise_key_session\(padapter, psta, sta_session\);/rtw_ap_set_pairwise_key_session(padapter, psta, 0);/'
site_mutant "sites: a second set-key command beside the one that hangs on the replay state" $C \
	's/(\t+)(rtw_tx_key_handover_end\(padapter, psta\);\n)/$1$2$1rtw_setstakey_cmd_session(padapter, psta, sta_session, sta_open);\n/'
# the AP's guard opens the block that installs, under security_key_mutex (four tabs deep); the station's is six deep
site_mutant "sites: an AP management group key without the same-key guard" $C \
	's/\n(\t\t\t\t)if \(!rtw_bip_key_reinstall\([^\n]*\n[^\n]*\)\) (\{\n)/\n$1$2/'
site_mutant "sites: an AP management group key guard asked and not heeded" $L \
	's/\n(\t\t\t\t)if \(!rtw_bip_key_reinstall\(/\n$1if (1 || !rtw_bip_key_reinstall(/'
site_mutant "sites: a station management group key guard asked and not heeded" $C \
	's/\n(\t\t\t\t\t\t)if \(!rtw_bip_key_reinstall\(/\n$1if (1 || !rtw_bip_key_reinstall(/'
site_mutant "sites: a station management group key number written outside its guard" $L \
	's/(\t+)\t(psecuritypriv->dot11wBIPrxpn\.val = [^\n]*\n)(\t+psecuritypriv->binstallBIPkey = _TRUE;\n\t+\}\n)/$3$1$2/'
site_mutant "sites: a group key without the same-key guard" $C \
	's/\t+if \(rtw_group_key_reinstall\([^\n]*\n[^\n]*\n[^\n]*\)\)\n\t+goto exit;\n//'
site_mutant "sites: a group key whose guard does not leave" $L \
	's/(\t+if \(rtw_group_key_reinstall\([^\n]*\n[^\n]*\n[^\n]*\)\)\n\t+)goto exit;\n/$1;\n/'
site_mutant "sites: a station's port opens before the pairwise install (the old order)" $C \
	's/(\t\t\t\tsta_open = strcmp\(param->u\.crypt\.alg, "none"\) != 0;\n)/$1\t\t\t\tif (sta_open)\n\t\t\t\t\tpsta->ieee8021x_blocked = _FALSE;\n/; s/\t+\/\*\n\t+ \* The 802\.1X port opens with the key in place[^\0]*?\*\/\n\t+if \(sta_open\)\n\t+psta->ieee8021x_blocked = _FALSE;\n//'
site_mutant "sites: a station's port opens before its key is copied in" $L \
	's/(\t+_rtw_memcpy\(psta->dot118021x_UncstKey\.skey, [^\n]*\n)((?:[^\n]*\n){5})(\t+\/\* the port opens with the key in place[^\n]*\n\t+if \(sta_open\)\n\t+psta->ieee8021x_blocked = _FALSE;\n)/$3$1$2/'
site_mutant "sites: a cfg80211 station's port opens in the hand-over ahead of its key" $C \
	's/(\t+if \(sta_cipher\)\n\t+psta->dot118021XPrivacy = [^\n]*\n)(\t+_rtw_memcpy\(psta->dot118021x_UncstKey\.skey, .*?)(\t+if \(sta_open\)\n\t+psta->ieee8021x_blocked = _FALSE;\n)/$3$1$2/s'
site_mutant "sites: a station pairwise install that leaves the port closed" $L \
	's/\t+\/\* the port opens with the key in place[^\n]*\n\t+if \(sta_open\)\n\t+psta->ieee8021x_blocked = _FALSE;\n//'
site_mutant "sites: a station's port written twice in one install" $C \
	's/(\t+if \(sta_open\)\n\t+psta->ieee8021x_blocked = _FALSE;\n)/$1$1/'
site_mutant "sites: a station's none opens the port (cfg80211: the store loses its condition)" $C \
	's/\t+if \(sta_open\)\n(\t+)\t(psta->ieee8021x_blocked = _FALSE;\n)/$1$2/'
site_mutant "sites: a station's none opens the port (WEXT: the store loses its condition)" $L \
	's/\t+if \(sta_open\)\n(\t+)\t(psta->ieee8021x_blocked = _FALSE;\n)/$1$2/'
site_mutant "sites: a station's none opens the port (cfg80211: no condition, the value spelled 0)" $C \
	's/\t+if \(sta_open\)\n(\t+)\t(psta->ieee8021x_blocked = )_FALSE;\n/$1${2}0;\n/'
site_mutant "sites: a station's none opens the port (WEXT: no condition, the value spelled false)" $L \
	's/\t+if \(sta_open\)\n(\t+)\t(psta->ieee8021x_blocked = )_FALSE;\n/$1${2}false;\n/'
site_mutant "sites: a station's port takes a value of its own, whatever the call brings" $C \
	's/\t+if \(sta_open\)\n(\t+)\t(psta->ieee8021x_blocked = )_FALSE;\n/$1$2!sta_cipher;\n/'
site_mutant "sites: a group key's cipher stored without the session of the lookup" $C \
	's/(rtw_sta_cipher_set\(pstapriv, psta, )sta_session\n/$1READ_ONCE(psta->session)\n/'
site_mutant "sites: a WEXT group key's cipher stored without the session of the lookup" $L \
	's/(rtw_sta_cipher_set\(pstapriv, psta, )sta_session\n/$1READ_ONCE(psta->session)\n/'
site_mutant "sites: a group key opens the station's port" $C \
	's/(\t+padapter->securitypriv\.binstallGrpkey = _TRUE;\n)/$1\t\t\t\t\t\tpsta->ieee8021x_blocked = _FALSE;\n/'
site_mutant "sites: the AP port written twice in one install" $L \
	's/(\t+psta->ieee8021x_blocked = rtw_tx_key_ap_blocked\([^\n]*\n[^\n]*\n)/$1$1/'

# the join shuts the port and zeroes the key TX reads under the key lock, before the entry is linked (nokey_sites.awk)
mutant "join: the port is shut and the key TX reads zeroed outside the key lock" rtw_sta_mgt.c \
	's/\tspin_lock\(&psta->sta_xmitpriv\.tx_key_lock\);\n(\tpsta->ieee8021x_blocked = _TRUE;\n(?:\t[^\n]*\n)*?)\tspin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);\n/$1/'
mutant "join: a join stores the cipher outside the key lock" rtw_mlme.c \
	's/\n\t\t\tspin_lock_irqsave\(&psta->sta_xmitpriv\.tx_key_lock, flags\);\n/\n/; s/\n\t\t\tspin_unlock_irqrestore\(&psta->sta_xmitpriv\.tx_key_lock, flags\);\n/\n/'
mutant "join: a fast transition stores the cipher outside the key lock" rtw_mlme.c \
	's/\n\t\tspin_lock_irqsave\(&psta->sta_xmitpriv\.tx_key_lock, flags\);\n/\n/; s/\n\t\tspin_unlock_irqrestore\(&psta->sta_xmitpriv\.tx_key_lock, flags\);\n/\n/'
mutant "join: the key lock is let go before the key TX reads is zeroed" rtw_sta_mgt.c \
	's/(\tpsta->ieee8021x_blocked = _TRUE;\n)((?:\t[^\n]*\n)*?)(\tspin_unlock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)/$1$3$2/'
mutant "join: the port is shut before the key lock is taken" rtw_sta_mgt.c \
	's/(\tspin_lock\(&psta->sta_xmitpriv\.tx_key_lock\);\n)(\tpsta->ieee8021x_blocked = _TRUE;\n)/$2$1/'
mutant "join: the entry is marked as linked before the port of the new association is shut" rtw_mlme.c \
	's/(\t\tpsta->cmn\.aid  = pnetwork->join_res;\n)(.*?)(\t\tupdate_sta_info\(padapter, psta\);\n\n)/$1$3$2/s'
# the RX walk is given up with the ordering of an unlock (make wiring)
mutant "walk: a holder gives the walk up without ordering what it wrote" usb_ops_linux.c \
	's/\tclear_bit_unlock\((RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags\);\n\tclear_bit\(RTW_RX_URB_HOLD)/\tclear_bit($1/'
mutant "walk: the end of a walk (the poll's, the tasklet's) gives the walk up without ordering what it wrote" usb_ops_linux.c \
	's/(static void usb_rx_walk_end\(struct recv_priv \*precvpriv\)\n\{\n\tclear_bit)_unlock\(/$1(/'
# a station's received count, taken where a frame leaves for the stack (make wiring)
mutant "station count: a frame handed straight to the stack is not counted for its station" recv_linux.c \
	's/(\t\t\trtw_rx_stack_add\(precvpriv, 1, len\);\n)\t\t\tsta_rx_delivered\(rframe->u\.hdr\.psta\);\n/$1/'
mutant "station count: a frame an AP sends on to another station is not counted for its sender" recv_linux.c \
	's/(\t\t\t\t\t\trtw_rx_stack_add\(precvpriv, 1, len\);\n)\t\t\t\t\t\tsta_rx_delivered\(rframe->u\.hdr\.psta\);\n/$1/'
mutant "station count: a frame queued for the poll is not counted for its station" recv_linux.c \
	's/\t\t\tsta_rx_delivered\(rframe->u\.hdr\.psta\);\n(\t\t\t\/\*\n\t\t\t \* Indicated by the poll)/$1/'
mutant "station count: a frame for the poll is counted only on its locked queue" recv_linux.c \
	's/\t\t\tsta_rx_delivered\(rframe->u\.hdr\.psta\);\n(\t\t\t\/\*\n\t\t\t \* Indicated by the poll.*?)(\t\t\tskb_queue_tail\(&precvpriv->rx_napi_skb_queue, pkt\);\n)/$1$2\t\t\tsta_rx_delivered(rframe->u.hdr.psta);\n/s'
mutant "station count: the station dump reports the MPDUs that arrived" ioctl_cfg80211.c \
	's/sinfo->rx_packets = sta_rx_delivered_pkts\(psta\);/sinfo->rx_packets = sta_rx_data_pkts(psta);/'
mutant "station count: a reset leaves the count to the memset an increment can undo" hal_com.c \
	's/\tatomic64_set\(&sta->sta_stats\.rx_delivered_pkts, 0\);\n//'
mutant "station count: a reset clears the count ahead of the memset" hal_com.c \
	's/(\t_rtw_memset\(&sta->sta_stats, 0, sizeof\(sta->sta_stats\)\);\n\tsta->sta_stats\.connected_at = get_jiffies_64\(\);\n)((?:\t[\/ ]\*.*\n)+)(\tatomic64_set\(&sta->sta_stats\.rx_delivered_pkts, 0\);\n)/$3$1$2/'
# a holder's release and the tasklet's walk against the hold bit (make wiring)
mutant "walk: the release reads the queue with nothing that orders it behind the hold bit's clear" usb_ops_linux.c \
	's/\tsmp_mb__after_atomic\(\);\n((?:\t[\/ ]\*[^\n]*\n)*\twake_up\(&precvpriv->rx_walk_wq\);\n\tif \(!RTW_CANNOT_RX\(padapter\) && !skb_queue_empty)/$1/'
mutant "walk: the release's barrier is ahead of the hold bit's clear" usb_ops_linux.c \
	's/(\tclear_bit\(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags\);\n)((?:\t[\/ ]\*.*\n)+)\tsmp_mb__after_atomic\(\);\n/\tsmp_mb__after_atomic();\n$1$2/'
mutant "walk: a completion kicks with nothing that orders its queued buffer before the kick" usb_ops_linux.c \
	's/\t\t\tsmp_mb\(\);\n(\t\t\tusb_rx_kick\(padapter\);)/$1/'
mutant "walk: a completion's barrier orders only stores" usb_ops_linux.c \
	's/\t\t\tsmp_mb\(\);\n(\t\t\tusb_rx_kick\(padapter\);)/\t\t\tsmp_wmb();\n$1/'
mutant "walk: a completion's barrier comes after its kick" usb_ops_linux.c \
	's/\t\t\tsmp_mb\(\);\n(\t\t\tusb_rx_kick\(padapter\);\n)/$1\t\t\tsmp_mb();\n/'
mutant "walk: the tasklet empties the queue without a look at the hold bit" usb_ops_linux.c \
	's/\twhile \(!test_bit\(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags\)\n\t       && NULL != /\twhile (NULL != /'
mutant "walk: the tasklet looks at the hold bit after the buffer it takes" usb_ops_linux.c \
	's/\twhile \(!test_bit\(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags\)\n\t       && (NULL != \(pskb = skb_dequeue\(&precvpriv->rx_skb_queue\)\))\) \{/\twhile ($1\n\t       && !test_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags)) {/'
# a TDLS peer's key, for software decryption (make wiring)
mutant "no key: a TDLS peer's key not put where RX takes it over" rtw_tdls.c \
	's/\t_rtw_memcpy\(ptdls_sta->dot118021x_UncstKey\.skey, ptdls_sta->tpk\.tk, sizeof\(ptdls_sta->tpk\.tk\)\);\n//'
mutant "no key: a TDLS peer's key put there after RX took the zeroes over" rtw_tdls.c \
	's/(\tspin_lock_bh\(&ptdls_sta->sta_xmitpriv\.tx_key_lock\);\n\t_rtw_memcpy\(ptdls_sta->dot118021x_UncstKey[^\n]*\n\tspin_unlock_bh\([^\n]*\n)(\trtw_rx_key_install\(padapter, &ptdls_sta->rx_key, _AES_, 0, _TRUE\);\n)/$2$1/'
mutant "no key: a TDLS peer's key put there outside tx_key_lock" rtw_tdls.c \
	's/\tspin_lock_bh\(&ptdls_sta->sta_xmitpriv\.tx_key_lock\);\n(\t_rtw_memcpy\(ptdls_sta->dot118021x_UncstKey[^\n]*\n)\tspin_unlock_bh\(&ptdls_sta->sta_xmitpriv\.tx_key_lock\);\n/$1/'
# an ad-hoc network gets no key but static WEP keys: what asks for more is refused (ibss_sites.awk)
mutant "ibss: a join that asks for privacy without WEP keys goes on, open" ioctl_cfg80211.c \
	's/\t\/\* an encrypted network this driver would join open[^\n]*\n\tif \(params->privacy && !rtw_ibss_privacy_keyed\(params\)\) \{\n\t\tret = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n//'
mutant "ibss: every join that asks for privacy is taken for one with WEP keys" ioctl_cfg80211.c \
	's/(\treturn params->wep_keys != NULL;\n#else\n)\treturn false;\n/$1\treturn true;\n/'
mutant "ibss: the refusal of a join that asks for privacy not heeded" ioctl_cfg80211.c \
	's/(\tif \(params->privacy && !rtw_ibss_privacy_keyed\(params\)\) \{\n\t\tret = -EOPNOTSUPP;\n)\t\tgoto exit;\n/$1/'
mutant "ibss: an ad-hoc network with WPA selected joined by its SSID" rtw_ioctl_set.c \
	's/\tif \(rtw_adhoc_wpa\(padapter\)\) \{\n\t\tstatus = _FAIL;\n\t\tgoto exit;\n\t\}\n\n(\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n\n\tRTW_INFO\("Set SSID)/$1/'
mutant "ibss: an ad-hoc network with WPA selected joined by its BSSID" rtw_ioctl_set.c \
	's/\tif \(rtw_adhoc_wpa\(padapter\)\) \{\n\t\tstatus = _FAIL;\n\t\tgoto exit;\n\t\}\n\n(\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n\n\n\tRTW_INFO\("Set BSSID)/$1/'
mutant "ibss: WPA in an ad-hoc network told by the open authentication only" rtw_ioctl_set.c \
	's/(\t       && padapter->securitypriv\.dot11AuthAlgrthm )== dot11AuthAlgrthm_8021X;/$1== dot11AuthAlgrthm_Open;/'
mutant "ibss: a key that is not WEP taken for an ad-hoc network and left unused" ioctl_cfg80211.c \
	's/\tif \(check_fwstate\(pmlmepriv, WIFI_ADHOC_STATE \| WIFI_ADHOC_MASTER_STATE\) == _TRUE\) \{\n\t\tret = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n//'
mutant "ibss: a WEXT key that is not WEP taken for an ad-hoc network and left unused" ioctl_linux.c \
	's/\tif \(check_fwstate\(pmlmepriv, WIFI_ADHOC_STATE \| WIFI_ADHOC_MASTER_STATE\) == _TRUE\) \{\n\t\tret = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n//'
mutant "ibss: a join that brings an RSN or a WPA element goes on, open" ioctl_cfg80211.c \
	's/\tif \(rtw_ies_have_wpa\(params->ie, params->ie_len\)\) \{\n\t\tret = -EOPNOTSUPP;\n\t\tgoto exit;\n\t\}\n\n//'
mutant "ibss: the refusal of a join that brings an RSN or a WPA element not heeded" ioctl_cfg80211.c \
	's/(\tif \(rtw_ies_have_wpa\(params->ie, params->ie_len\)\) \{\n\t\tret = -EOPNOTSUPP;\n)\t\tgoto exit;\n/$1/'
mutant "ibss: an RSN element is not WPA selected" rtw_rx_ie.h \
	's/\treturn rtw_ie_find\(buf, len, RTW_EID_RSN, NULL, 0, &ie\)\n\t       \|\| (rtw_ie_find\(buf, len, RTW_EID_VENDOR, wpa_oui_type, sizeof\(wpa_oui_type\), &ie\);)/\treturn $1/'
mutant "ibss: the WPA element is not WPA selected" rtw_rx_ie.h \
	's/(\treturn rtw_ie_find\(buf, len, RTW_EID_RSN, NULL, 0, &ie\))\n\t       \|\| rtw_ie_find\(buf, len, RTW_EID_VENDOR, wpa_oui_type, sizeof\(wpa_oui_type\), &ie\);/$1;/'
mutant "ibss: every element of the WPA element's vendor taken for it" rtw_rx_ie.h \
	's/(RTW_EID_VENDOR, wpa_oui_type, )sizeof\(wpa_oui_type\)/${1}3/'
mutant "put_room: a block one byte over the room is put" rtw_rx_ie.h \
	's/if \(!n \|\| n > rtw_frame_room\(\*pframe, end\)\)/if (!n || n > rtw_frame_room(*pframe, end) + 1)/'
mutant "put_room: a block that fills the room exactly is refused" rtw_rx_ie.h \
	's/if \(!n \|\| n > rtw_frame_room\(\*pframe, end\)\)/if (!n || n >= rtw_frame_room(*pframe, end))/'
mutant "put_room: the pointer does not move behind what is put" rtw_rx_ie.h \
	's/\tmemcpy\(\*pframe, src, n\);\n\t\*pframe \+= n;\n/\tmemcpy(*pframe, src, n);\n/'
mutant "put_room: the room of a pointer past the end is not 0" rtw_rx_ie.h \
	's/return pframe < end \? \(u32\)\(end - pframe\) : 0;/return (u32)(end - pframe);/'
mutant "ibss: a join with static WEP keys goes out before they are in place" ioctl_cfg80211.c \
	's/\t\/\* a WEP network is joined with its keys[^\n]*\n\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);\n\tif \(ret\) \{\n\t\trtw_sec_assoc_abandoned\(padapter\);\n\t\tgoto cancel_ps_deny;\n\t\}\n\n//'
mutant "ibss: the static WEP keys put in place before the open settings of the join" ioctl_cfg80211.c \
	's/(\t\/\* the settings of the next association are written from here[^\n]*\n)((?:[^\n]*\n)*?)(\t\/\* a WEP network is joined with its keys[^\n]*\n\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);\n\tif \(ret\) \{\n\t\trtw_sec_assoc_abandoned\(padapter\);\n\t\tgoto cancel_ps_deny;\n\t\}\n\n)/$3$1$2/'
mutant "ibss: a join whose static WEP keys are refused goes on" ioctl_cfg80211.c \
	's/(\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);\n\tif \(ret\) \{\n\t\trtw_sec_assoc_abandoned\(padapter\);\n)\t\tgoto cancel_ps_deny;\n/$1/'
mutant "ibss: a setting written before the static WEP keys are checked" ioctl_cfg80211.c \
	's/(\tif \(!params->wep_keys\)\n\t\treturn 0;\n)/$1\tpsecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;\n/'
mutant "ibss: a static WEP key that is neither WEP-40 nor WEP-104 taken" ioctl_cfg80211.c \
	's/\t\tif \(k->key && k->key_len && k->key_len != 5 && k->key_len != 13\)\n\t\t\treturn -EINVAL;\n//'
mutant "ibss: a TX key index out of range taken" ioctl_cfg80211.c \
	's/\tif \(params->wep_tx_key < 0 \|\| params->wep_tx_key >= WEP_KEYS\)\n\t\treturn -EINVAL;\n//'
mutant "ibss: a TX key that is not there taken" ioctl_cfg80211.c \
	's/\tk = &params->wep_keys\[params->wep_tx_key\];\n\tif \(!k->key \|\| !k->key_len\)\n\t\treturn -EINVAL;\n//'
mutant "ibss: a static WEP key of no bytes put in place" ioctl_cfg80211.c \
	's/(\t\tk = &params->wep_keys\[i\];\n)\t\tif \(!k->key \|\| !k->key_len\)\n\t\t\tcontinue;\n/$1/'
mutant "ibss: every static WEP key put in slot 0" ioctl_cfg80211.c \
	's/_rtw_memcpy\(psecuritypriv->dot11DefKey\[i\]\.skey, k->key, k->key_len\);/_rtw_memcpy(psecuritypriv->dot11DefKey[0].skey, k->key, k->key_len);/'
mutant "ibss: the TX key of the static WEP keys not made the default one" ioctl_cfg80211.c \
	's/(\ti = params->wep_tx_key;\n)\tpsecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;\n/$1/'
mutant "ibss: the default WEP key is not the TX key" ioctl_cfg80211.c \
	's/\tpsecuritypriv->dot11PrivacyKeyIndex = i;\n(\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen\[i\])/\tpsecuritypriv->dot11PrivacyKeyIndex = 0;\n$1/'
mutant "ibss: the cipher of a static WEP key left to what it was" ioctl_cfg80211.c \
	's/\t\tpsecuritypriv->dot11PrivacyAlgrthm = k->key_len == 13 \? _WEP104_ : _WEP40_;\n//'
mutant "ibss: the group cipher of a static WEP key left to what it was" ioctl_cfg80211.c \
	's/(\t\t\/\* rtw_set_key\(\) takes the key.s cipher from here \*\/\n[^\n]*\n)\t\tpsecuritypriv->dot118021XGrpPrivacy = [^\n]*\n/$1/'
mutant "ibss: a WEP-104 static key put in place with the WEP-40 cipher" ioctl_cfg80211.c \
	's/(\t\tpsecuritypriv->dot11PrivacyAlgrthm = k->key_len == 13 \? )_WEP104_ : _WEP40_;/$1_WEP40_ : _WEP40_;/'
mutant "ibss: a WEP-40 static key put in place with the WEP-104 cipher" ioctl_cfg80211.c \
	's/(\t\tpsecuritypriv->dot11PrivacyAlgrthm = k->key_len == 13 \? _WEP104_ : )_WEP40_;/$1_WEP104_;/'
mutant "ibss: the cipher of the TX key not made the default one" ioctl_cfg80211.c \
	's/\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen\[i\] == 13 \? [^\n]*\n//'
mutant "ibss: the group cipher of the TX key not made the default one" ioctl_cfg80211.c \
	's/(\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen\[i\] == 13 [^\n]*\n)\tpsecuritypriv->dot118021XGrpPrivacy = [^\n]*\n/$1/'
mutant "ibss: a WEP-104 TX key made the default one with the WEP-40 cipher" ioctl_cfg80211.c \
	's/(\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen\[i\] == 13 \? )_WEP104_ : _WEP40_;/$1_WEP40_ : _WEP40_;/'
mutant "ibss: a WEP-40 TX key made the default one with the WEP-104 cipher" ioctl_cfg80211.c \
	's/(\tpsecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen\[i\] == 13 \? _WEP104_ : )_WEP40_;/$1_WEP104_;/'
# a group key, its RX MIC key and its key ID's mark change with the RX walk held, the mark after the bytes (grpmic_sites.awk)
mutant "grpmic: a station's set-key copies the group RX MIC key itself again" ioctl_cfg80211.c \
	's/(\t+)grp_rxmic = &\(param->u\.crypt\.key\[24\]\);/$1_rtw_memcpy(padapter->securitypriv.dot118021XGrprxmickey[param->u.crypt.idx].skey, &(param->u.crypt.key[24]), 8);\n$1grp_rxmic = &(param->u.crypt.key[24]);/'
mutant "grpmic: a station's set-key zeroes the group RX MIC key outside the RX walk" ioctl_cfg80211.c \
	's/(\n(\t+), grp_rxmic, _TRUE\);\n)/$1$2_rtw_memset(padapter->securitypriv.dot118021XGrprxmickey[param->u.crypt.idx].skey, 0, 8);\n/'
mutant "grpmic: a station's set-key copies the group RX MIC key over three lines outside the RX walk" ioctl_cfg80211.c \
	's/(\n(\t+), grp_rxmic, _TRUE\);\n)/$1$2_rtw_memcpy(\n$2\t&padapter->securitypriv.dot118021XGrprxmickey[param->u.crypt.idx],\n$2\t&(param->u.crypt.key[24]), 8);\n/'
mutant "grpmic: a WEXT AP's set-key copies the group RX MIC key itself" ioctl_linux.c \
	's/rtw_rx_group_key_install\(padapter, param->u\.crypt\.idx, _TKIP_, 0\n\t+, param->u\.crypt\.key, param->u\.crypt\.key_len, &\(param->u\.crypt\.key\[24\]\), _FALSE\);/_rtw_memcpy(psecuritypriv->dot118021XGrprxmickey[param->u.crypt.idx].skey, &(param->u.crypt.key[24]), 8);/'
mutant "grpmic: the group RX MIC key copied after the RX walk is let go" rtw_recv.c \
	's/(void rtw_rx_group_key_install\([^\n]*\n(?:[^\n]*\n)*?)(\tif \(mic\)\n\t\t_rtw_memcpy\(sec->dot118021XGrprxmickey\[idx\]\.skey, mic, 8\);\n)((?:[^\n]*\n)*?)(\trtw_rx_walker_release\(adapter\);\n)/$1$3$4$2/'
mutant "grpmic: a group key's RX state set before the RX walk is held" rtw_recv.c \
	's/(\tmutex_lock\(&rtw_rx_key_mutex\);\n)(\trtw_rx_walker_hold\(adapter\);\n\t_rtw_memcpy\(sec->dot118021XGrpKey(?:[^\n]*\n)*?)(\tif \(rx_state\)\n[^\n]*\n)/$1$3$2/'
mutant "grpmic: a station's set-key hands over no RX MIC key" ioctl_cfg80211.c \
	's/, grp_rxmic, _TRUE\);/, NULL, _TRUE);/'
mutant "grpmic: a WEXT station's set-key leaves the key ID's RX state out" ioctl_linux.c \
	's/, grp_rxmic, _TRUE\);/, grp_rxmic, _FALSE);/'
mutant "grpmic: an AP's set-key puts no RX MIC key in place" ioctl_cfg80211.c \
	's/(param->u\.crypt\.key, param->u\.crypt\.key_len, )&\(param->u\.crypt\.key\[24\]\)(, _FALSE\);)/$1NULL$2/'
mutant "grpmic: an AP takes the TX half of the MIC keys for RX" ioctl_cfg80211.c \
	's/(param->u\.crypt\.key_len, &\(param->u\.crypt\.key\[)24(\]\), _FALSE\);)/${1}16$2/'
mutant "grpmic: the installer marks the key ID before its key is in place" rtw_recv.c \
	's/(\trtw_rx_walker_hold\(adapter\);\n)(\t_rtw_memcpy\(sec->dot118021XGrpKey\[idx\]\.skey, key, [^\n]*\n\tif \(mic\)\n[^\n]*\n)(\tsec->grp_key_in_place \|= BIT\(idx\);\n)/$1$3$2/'
mutant "grpmic: the installer marks the key ID after the RX walk is let go" rtw_recv.c \
	's/(\tsec->grp_key_in_place \|= BIT\(idx\);\n)((?:\t[^\n]*\n)*?\trtw_rx_walker_release\(adapter\);\n)/$2$1/'
mutant "grpmic: the installer marks no key ID" rtw_recv.c \
	's/\tsec->grp_key_in_place \|= BIT\(idx\);\n//'
mutant "grpmic: the installer takes a key ID above 3" rtw_recv.c \
	's/(void rtw_rx_group_key_install\([^\n]*\n(?:[^\n]*\n)*?)\tif \(idx >= 4\)\n\t\treturn;\n/$1/'
mutant "grpmic: a station's set-key copies the group key itself again" ioctl_cfg80211.c \
	's/(\n(\t+))(padapter->securitypriv\.binstallGrpkey = _TRUE;\n)/$1_rtw_memcpy(padapter->securitypriv.dot118021XGrpKey[param->u.crypt.idx].skey, param->u.crypt.key, 16);$1$3/'
mutant "grpmic: a WEXT station's set-key hands over no key" ioctl_linux.c \
	's/RTW_GET_LE64\(param->u\.crypt\.seq\), param->u\.crypt\.key, param->u\.crypt\.key_len\n/RTW_GET_LE64(param->u.crypt.seq), NULL, 0\n/'
mutant "grpmic: a WEXT AP's CCMP set-key copies the group key itself" ioctl_linux.c \
	's/rtw_rx_group_key_install\(padapter, param->u\.crypt\.idx, _AES_, 0\n\t+, param->u\.crypt\.key, param->u\.crypt\.key_len, NULL, _FALSE\);/_rtw_memcpy(psecuritypriv->dot118021XGrpKey[param->u.crypt.idx].skey, param->u.crypt.key, 16);/'
mutant "grpmic: an AP's WEP set-key marks the key ID itself" ioctl_cfg80211.c \
	's/(\n(\t+))(psecuritypriv->dot118021XGrpPrivacy = _WEP40_;\n\t+if \(param->u\.crypt\.key_len == 13\)\n\t+psecuritypriv->dot118021XGrpPrivacy = _WEP104_;\n\n\t+\} else if \(strcmp\(param->u\.crypt\.alg, "TKIP"\) == 0\) \{\n\t+RTW_INFO\(FUNC_ADPT_FMT" set TKIP TX GTK)/$1psecuritypriv->grp_key_in_place |= BIT(param->u.crypt.idx);$1$3/'
# the install of a station's pairwise key for a call that brings none (nokey_sites.awk)
site_mutant "no key: a station's none hands RX the BSS cipher over the bytes in place" $C \
	's/(rtw_rx_key_install_sta\(padapter, psta, sta_session, )sta_open, /$1_TRUE, /'
site_mutant "no key: a WEXT station's none hands RX the BSS cipher over the bytes in place" $L \
	's/(rtw_rx_key_install_sta\(padapter, psta, sta_session, )sta_open, /$1_TRUE, /'
site_mutant "no key: a station's call takes none for a key" $C \
	's/sta_open = strcmp\(param->u\.crypt\.alg, "none"\) != 0;/sta_open = _TRUE;/'
mutant "no key: the install that takes a session sets the replay state for a call that brings no key" rtw_recv.c \
	's/\t\tif \(!keyed\)\n\t\t\tcipher = _NO_PRIVACY_;\n//'
mutant "no key: the install that takes a session overrules its caller on whether a key came" rtw_recv.c \
	's/(bool rtw_rx_key_install_sta\([^\n]*\n\{\n(?:[^\n]*\n)*?\tu8 cipher;\n)/$1\n\tkeyed = 1;\n/'
mutant "no key: the install that takes a session decides on no key after the replay state is set" rtw_recv.c \
	's/(\t\tif \(!keyed\)\n\t\t\tcipher = _NO_PRIVACY_;\n)(\t\trtw_rx_key_set\(key, cipher == _AES_[^\n]*\n)/$2$1/'
# a station's pairwise key taken away ("none"): nothing of it stays in use
site_mutant "none: a station's key taken away stays in its entry (cfg80211)" $C \
	's/\t+if \(!sta_open\)\n\t+rtw_pairwise_key_remove\(psta\);\n//'
site_mutant "none: a station's key taken away stays in its entry (WEXT)" $L \
	's/\t+if \(!sta_open\)\n\t+rtw_pairwise_key_remove\(psta\);\n//'
site_mutant "none: a station's entry forgets every key it is handed (cfg80211: the removal loses its condition)" $C \
	's/\t+if \(!sta_open\)\n(\t+)\t(rtw_pairwise_key_remove\(psta\);\n)/$1$2/'
site_mutant "none: a station's entry forgets every key it is handed (WEXT: the removal loses its condition)" $L \
	's/\t+if \(!sta_open\)\n(\t+)\t(rtw_pairwise_key_remove\(psta\);\n)/$1$2/'
site_mutant "none: the key is taken away before the station is marked as having one, and the mark stays" $L \
	's/(\t+psta->bpairwise_key_installed = _TRUE;\n)(\t+\/\*[^\n]*\n\t+if \(!sta_open\)\n\t+rtw_pairwise_key_remove\(psta\);\n)/$2$1/'
site_mutant "none: the key is taken away after the hand-over ended" $C \
	's/(\t+if \(!sta_open\)\n\t+rtw_pairwise_key_remove\(psta\);\n)(\t+rtw_tx_key_handover_end\(padapter, psta\);\n)/$2$1/'
site_mutant "none: a station's removal is a command that writes the key in place back (cfg80211)" $C \
	's/rtw_setstakey_cmd_session\(padapter, psta, sta_session, sta_open\);/rtw_setstakey_cmd_session(padapter, psta, sta_session, _TRUE);/'
site_mutant "none: a station's removal is a command that writes the key in place back (WEXT)" $L \
	's/rtw_setstakey_cmd_session\(padapter, psta, sta_session, sta_open\);/rtw_setstakey_cmd_session(padapter, psta, sta_session, _TRUE);/'
mutant "none: the command of a removal names the BSS's algorithm and carries the entry's key" rtw_cmd.c \
	's/\t\tif \(!keyed\) \{\n\t\t\tpsetstakey_para->algorithm = _NO_PRIVACY_;\n\t\t\tpsetstakey_para->pairwise_only = 1;\n\t\t\} else \{\n\t((?:[^\n]*\n){4})\t([^\n]*\n)\t\t\}\n/$1$2/'
mutant "none: the command of a removal carries the entry's key" rtw_cmd.c \
	's/(\t\t\} else \{\n(?:[^\n]*\n){4})(\t\t\t_rtw_memcpy\(&psetstakey_para->key, &sta->dot118021x_UncstKey, 16\);\n)(\t\t\}\n)/$1$3\t$2/'
mutant "none: the command of a removal clears every entry under the AP's address" rtw_cmd.c \
	's/\t\t\tpsetstakey_para->pairwise_only = 1;\n//'
mutant "none: the command decides for itself whether a key came" rtw_cmd.c \
	's/(u8 rtw_setstakey_cmd_session\([^\n]*\n\{\n(?:[^\n]*\n)*?\tu8 res;\n)/$1\n\tkeyed = 1;\n/'
mutant "none: the handler clears the AP's group key with the pairwise entry" rtw_mlme_ext.c \
	's/rtw_camid_search_cipher\(padapter, pparm->addr, -1, 0, _FALSE\) :/rtw_camid_search(padapter, pparm->addr, -1, -1) :/'
mutant "none: the handler leaves the group entries of a station that left" rtw_mlme_ext.c \
	's/rtw_camid_search\(padapter, pparm->addr, -1, -1\)\) >= 0\) \{/rtw_camid_search(padapter, pparm->addr, -1, 0)) >= 0) {/'
mutant "none: the handler clears nothing for a removal" rtw_mlme_ext.c \
	's/\t\tstakey_remove\(padapter, pparm\);\n//'
mutant "none: a station's port stays open when its key is taken away" rtw_security.c \
	's/(void rtw_pairwise_key_remove\(struct sta_info \*psta\)\n\{\n)\tpsta->ieee8021x_blocked = _TRUE;\n/$1/'
mutant "none: a key taken away leaves the station marked as having one" rtw_security.c \
	's/(\tpsta->ieee8021x_blocked = _TRUE;\n)\tpsta->bpairwise_key_installed = _FALSE;\n/$1/'
mutant "none: a key taken away leaves its bytes" rtw_security.c \
	's/\t_rtw_memset\(&psta->dot118021x_UncstKey, 0, sizeof\(psta->dot118021x_UncstKey\)\);\n//'
mutant "none: a key taken away leaves its TX MIC key" rtw_security.c \
	's/\t_rtw_memset\(&psta->dot11tkiptxmickey, 0, sizeof\(psta->dot11tkiptxmickey\)\);\n//'
mutant "none: a key taken away leaves its RX MIC key" rtw_security.c \
	's/\t_rtw_memset\(&psta->dot11tkiprxmickey, 0, sizeof\(psta->dot11tkiprxmickey\)\);\n//'
mutant "none: only 15 bytes of a key taken away are zeroed" rtw_security.c \
	's/_rtw_memset\(&psta->dot118021x_UncstKey, 0, sizeof\(psta->dot118021x_UncstKey\)\);/_rtw_memset(\&psta->dot118021x_UncstKey, 0, 15);/'
# a key deleted through cfg80211 (cfg80211_rtw_del_key()): none that stays in use is answered as removed
mutant "delete key: a station's pairwise key deleted by user space stays in use" $C \
	's/\tif \(pairwise && mac_addr && !is_broadcast_ether_addr\(mac_addr\)\) \{/\tif (0 \&\& pairwise \&\& mac_addr \&\& !is_broadcast_ether_addr(mac_addr)) {/'
mutant "delete key: a key of another address takes the AP's pairwise key away" $C \
	's/\t\tif \(sta_mode && _rtw_memcmp\(mac_addr, get_bssid\(pmlmepriv\), ETH_ALEN\) != _TRUE\)\n\t\t\treturn 0;\n//'
mutant "delete key: the key of a station that is not there goes to the AP's set-key" $C \
	's/\t\tif \(ap_mode && !rtw_get_stainfo\([^\n]*\n\t\t\treturn 0;\n//'
mutant "delete key: a group key's deletion takes the pairwise key away" $C \
	's/\tif \(pairwise && mac_addr && !is_broadcast/\tif (mac_addr \&\& !is_broadcast/'
mutant "delete key: the removal is asked as a group key's" $C \
	's/\t\tparam->u\.crypt\.set_tx = 1;\n(\t\tparam->u\.crypt\.idx = key_index;\n\t\tif \(sta_mode\))/$1/'
mutant "delete key: an AP's station key deleted by user space stays in use" $C \
	's/\t\t\tret = rtw_cfg80211_ap_del_pairwise\(ndev, param\);/\t\t\tret = 0;/'
mutant "delete key: the AP side's removal is not the AP's set-key of none" $C \
	's/\treturn rtw_cfg80211_ap_set_encryption\(ndev, param\);\n#else/\treturn 0;\n#else/'
mutant "delete key: user space is told 0 whatever the removal answers" $C \
	's/(\t\trtw_mfree\(param, sizeof\(\*param\)\);\n)\t\treturn ret;/$1\t\treturn 0;/'
mutant "delete key: a group key that is deleted stays in place" $C \
	's/\tret = rtw_shared_key_delete\(padapter, key_index, ap_mode,\n\t\t\t\t    ap_mode \|\| check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE\);/\tret = 0;/'
mutant "delete key: a station's key is deleted as an AP's" $C \
	's/\tret = rtw_shared_key_delete\(padapter, key_index, ap_mode,/\tret = rtw_shared_key_delete(padapter, key_index, _TRUE,/'
mutant "delete key: a key the interface encrypts with is taken away" $C \
	's/\t\t\t\t    ap_mode \|\| check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE\);/\t\t\t\t    _FALSE);/'
mutant "delete key: a group key that is deleted stays in the table" rtw_mlme.c \
	's/\trtw_rx_shared_key_remove\(adapter, idx\);\n(\treturn 0;\n\}\n)/$1/'
mutant "delete key: a key the interface encrypts with is zeroed under its frames" rtw_mlme.c \
	's/\tif \(live && rtw_shared_key_tx_in_use\(sec, idx, ap\)\)\n\t\treturn -EOPNOTSUPP;\n//'
mutant "delete key: a key the interface encrypts with is answered as removed" rtw_mlme.c \
	's/(\tif \(live && rtw_shared_key_tx_in_use\(sec, idx, ap\)\)\n)\t\treturn -EOPNOTSUPP;/$1\t\treturn 0;/'
mutant "delete key: a deleted group key stays in the CAM" rtw_mlme.c \
	's/\tif \(idx < WEP_KEYS && rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\)\n\t\treturn -EAGAIN;\n//'
mutant "delete key: a CAM removal that was not made is answered 0" rtw_mlme.c \
	's/(\tif \(idx < WEP_KEYS && rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\)\n)\t\treturn -EAGAIN;/$1\t\treturn 0;/'
mutant "delete key: the table goes before the CAM command is made" rtw_mlme.c \
	's/(\tif \(idx < WEP_KEYS && rtw_shared_key_cam_remove_cmd\(adapter, idx, grp_alg, wep\) != _SUCCESS\)\n\t\treturn -EAGAIN;\n)(\trtw_rx_shared_key_remove\(adapter, idx\);\n)/$2$1/'
mutant "delete key: the table is emptied without the RX walk held" rtw_recv.c \
	's/(\tmutex_lock\(&rtw_rx_key_mutex\);\n)\trtw_rx_walker_hold\(adapter\);\n(\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n\trtw_shared_key_remove)/$1$2/'
mutant "delete key: the replay state of a deleted group key is reset (a key given again is a first key)" rtw_recv.c \
	's/(\trtw_rx_walker_hold\(adapter\);\n)(\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n\trtw_shared_key_remove)/$1\tif (idx < 4)\n\t\trtw_rx_key_set(&sec->grp_rx_key[idx], 0, 0, 0);\n$2/'
mutant "delete key: the replay state of a deleted group key starts over" rtw_recv.c \
	's/(\trtw_rx_walker_hold\(adapter\);\n)(\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n\trtw_shared_key_remove)/$1\tif (idx < 4)\n\t\trtw_rx_pn_reset(&sec->grp_rx_key[idx].pn, 0, 0);\n$2/'
mutant "delete key: the removal command writes the key back" rtw_mlme.c \
	's/\tpsetkeyparm->remove = 1;\n//'
mutant "delete key: the key handler writes a key for a removal" rtw_mlme_ext.c \
	's/\tif \(pparm->remove\) \{\n\t\tsetkey_remove\(padapter, pparm\);\n\t\treturn H2C_SUCCESS;\n\t\}\n//'
mutant "remove: the WEP keys of an association that ended keep their lengths" mlme_linux.c \
	's/\t_rtw_memset\(sec->dot11DefKeylen, 0, sizeof\(sec->dot11DefKeylen\)\);\n//'
# a frame that waited in a queue and the interface's key software encrypts it with (xmitframe_swencrypt())
mutant "tx shared key: a WEP frame is encrypted with a slot that holds no key" rtw_security.h \
	's/\t\treturn len == 5 \|\| len == 13;/\t\treturn true;/'
mutant "tx shared key: a WEP frame is encrypted with a slot outside the table" rtw_security.h \
	's/\t\tif \(keyid >= WEP_KEYS\)\n\t\t\treturn false;\n/\t\tif (keyid >= 6)\n\t\t\treturn false;\n/'
mutant "tx shared key: a group frame is encrypted whatever the group key" rtw_security.h \
	's/\t\treturn !group \|\| rtw_group_key_slot_ready\(sec, keyid\);/\t\treturn true;/'
mutant "tx shared key: a unicast frame is refused without a group key" rtw_security.h \
	's/\t\treturn !group \|\| rtw_group_key_slot_ready\(sec, keyid\);/\t\treturn rtw_group_key_slot_ready(sec, keyid);/'
mutant "tx shared key: a group frame goes by the installed flag alone" rtw_security.h \
	's/\t\treturn !group \|\| rtw_group_key_slot_ready\(sec, keyid\);/\t\treturn !group || sec->binstallGrpkey != _FALSE;/'
mutant "tx shared key: a frame without a cipher is refused" rtw_security.h \
	's/(\t\treturn !group \|\| rtw_group_key_slot_ready\(sec, keyid\);\n\tdefault:\n)\t\treturn true;/$1\t\treturn false;/'
mutant "tx shared key: a frame is encrypted without a look at its key" rtw_xmit.c \
	's/\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, pattrib->encrypt, group, keyid\)\)\n\t\t\treturn _FAIL;\n(\n\t\t\/\*\n\t\t \* A group-addressed TKIP or CCMP frame is encrypted with the)/$1/'
mutant "tx shared key: a key that went while the frame was encrypted is not noticed" rtw_xmit.c \
	's/\t\tsmp_rmb\(\);\n\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, pattrib->encrypt, group, keyid\)\)\n\t\t\treturn _FAIL;\n//'
mutant "tx shared key: the second look has no barrier" rtw_xmit.c \
	's/\t\tsmp_rmb\(\);\n(\t\tif \(!rtw_tx_shared_key_there)/$1/'
mutant "tx shared key: a frame without its key is answered as encrypted" rtw_xmit.c \
	's/(\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, pattrib->encrypt, group, keyid\)\)\n)\t\t\treturn _FAIL;(\n\n\t\t\/\*\n\t\t \* A group-addressed TKIP)/$1\t\t\treturn _SUCCESS;$2/'
# a WEP frame's default key slot, bound with the frame (pkt_attrib.wep_keyid)
mutant "wep bind: a WEP frame is looked at in the transmit index's slot, not its own" rtw_security.h \
	's/\t\tlen = sec->dot11DefKeylen\[keyid\];/\t\tlen = sec->dot11DefKeylen[sec->dot11PrivacyKeyIndex];/'
mutant "wep bind: xmitframe_swencrypt() looks at the transmit index's slot" rtw_xmit.c \
	's/\? pattrib->wep_keyid : pattrib->key_idx;/? psecuritypriv->dot11PrivacyKeyIndex : pattrib->key_idx;/'
mutant "wep bind: xmitframe_swencrypt() looks at a WEP frame's key ID, not its slot" rtw_xmit.c \
	's/u32 keyid = is_wep_enc\(pattrib->encrypt\) \? pattrib->wep_keyid : pattrib->key_idx;/u32 keyid = pattrib->key_idx;/'
mutant "wep bind: an 802.1X WEP frame is bound to the key ID its IV names" rtw_xmit.c \
	's/\t\t\tpattrib->wep_keyid = \(u8\)psecuritypriv->dot11PrivacyKeyIndex;/\t\t\tpattrib->wep_keyid = pattrib->key_idx;/'
mutant "wep bind: a static WEP frame reads the transmit index a second time" rtw_xmit.c \
	's/\t\t\tpattrib->wep_keyid = pattrib->key_idx;/\t\t\tpattrib->wep_keyid = (u8)psecuritypriv->dot11PrivacyKeyIndex;/'
mutant "wep bind: a WEP data frame is not bound to a slot" rtw_xmit.c \
	's/\t\tif \(RTW_STA_AUTH_ALGO\(psecuritypriv, psta\) == dot11AuthAlgrthm_8021X\)\n\t\t\tpattrib->wep_keyid = [^\n]*\n\t\telse\n\t\t\tpattrib->wep_keyid = [^\n]*\n//'
mutant "wep bind: rtw_wep_encrypt() takes the transmit index's length" rtw_security.c \
	's/keylength = psecuritypriv->dot11DefKeylen\[pattrib->wep_keyid\];/keylength = psecuritypriv->dot11DefKeylen[psecuritypriv->dot11PrivacyKeyIndex];/'
mutant "wep bind: rtw_wep_encrypt() takes the transmit index's bytes" rtw_security.c \
	's/&psecuritypriv->dot11DefKey\[pattrib->wep_keyid\]\.skey\[0\]/&psecuritypriv->dot11DefKey[psecuritypriv->dot11PrivacyKeyIndex].skey[0]/'
mutant "wep bind: rtw_wep_encrypt() reads the key again for every fragment" rtw_security.c \
	's/\t\t(_rtw_memcpy\(&wepkey\[3\], [^\n]*\n)(\n\t\tfor \(curfragnum = 0; [^\n]*\n\t\t\tiv = pframe \+ pattrib->hdrlen;\n\t\t\t_rtw_memcpy\(&wepkey\[0\], iv, 3\);\n)/$2\t\t\t$1/'
mutant "wep bind: issue_auth() names the last set-key command's key ID in the IV" rtw_mlme_ext.c \
	's/\(\(u32\)pattrib->wep_keyid << 30\)/(pmlmeinfo->key_index << 30)/'
mutant "wep bind: issue_auth() checks the transmit index again, not the bound slot" rtw_mlme_ext.c \
	's/dot11DefKeylen\[pattrib->wep_keyid\]\)\) \{/dot11DefKeylen[padapter->securitypriv.dot11PrivacyKeyIndex])) {/'
mutant "wep bind: issue_auth() does not bind the slot" rtw_mlme_ext.c \
	's/\t\t\tpattrib->wep_keyid = \(u8\)padapter->securitypriv\.dot11PrivacyKeyIndex;\n//'
mutant "tx shared key: a data frame that was not encrypted is sent" rtw_xmit.c \
	's/\tif \(xmitframe_swencrypt\(padapter, pxmitframe\) == _FAIL\) \{\n\t\tres = _FAIL;\n\t\tgoto exit;\n\t\}\n\n(\tif \(bmcst == _FALSE\))/\txmitframe_swencrypt(padapter, pxmitframe);\n\n$1/'
mutant "tx shared key: a management frame that was not encrypted is sent" rtw_xmit.c \
	's/\tif \(xmitframe_swencrypt\(padapter, pxmitframe\) == _FAIL\)\n\t\tgoto xmitframe_coalesce_fail;\n/\txmitframe_swencrypt(padapter, pxmitframe);\n/'
mutant "tx shared key: an AP that stops zeroes the group key before it says there is none" rtw_ap.c \
	's/\tpadapter->securitypriv\.binstallGrpkey = _FALSE;\n(\t_rtw_memset\(padapter->securitypriv\.dot11DefKeylen)/$1/'
mutant "tx shared key: an AP that stops zeroes the WEP keys before their lengths" rtw_ap.c \
	's/\t_rtw_memset\(padapter->securitypriv\.dot11DefKeylen, 0, sizeof\(padapter->securitypriv\.dot11DefKeylen\)\);\n(\tsmp_wmb\(\);)/$1/'
mutant "tx shared key: an AP that stops zeroes its keys with no barrier behind the flags" rtw_ap.c \
	's/(\t_rtw_memset\(padapter->securitypriv\.dot11DefKeylen, 0, sizeof\(padapter->securitypriv\.dot11DefKeylen\)\);\n)\tsmp_wmb\(\);\n/$1/'
mutant "tx shared key: a reset zeroes the group key before it says there is none" mlme_linux.c \
	's/\tsec->binstallGrpkey = _FALSE;\n(\t_rtw_memset\(sec->dot11DefKeylen)/$1/'
mutant "tx shared key: a reset zeroes its keys with no barrier behind the flags" mlme_linux.c \
	's/(\t_rtw_memset\(sec->dot11DefKeylen, 0, sizeof\(sec->dot11DefKeylen\)\);\n)\tsmp_wmb\(\);\n/$1/'
mutant "remove: the WEP keys of an association that ended stay in the table" mlme_linux.c \
	's/\t\t_rtw_memset\(sec->dot11DefKey, 0, sizeof\(sec->dot11DefKey\)\);\n//'
mutant "remove: a group key's bytes stay" $S \
	's/\t\t\t_rtw_memset\(&sec->dot118021XGrpKey\[idx\], 0, sizeof\(sec->dot118021XGrpKey\[idx\]\)\);\n//'
mutant "remove: a group key's TX MIC key stays" $S \
	's/\t\t\t_rtw_memset\(&sec->dot118021XGrptxmickey\[idx\], 0, sizeof\(sec->dot118021XGrptxmickey\[idx\]\)\);\n//'
mutant "remove: a group key's RX MIC key stays" $S \
	's/\t\t\t_rtw_memset\(&sec->dot118021XGrprxmickey\[idx\], 0, sizeof\(sec->dot118021XGrprxmickey\[idx\]\)\);\n//'
mutant "remove: a group key's mark stays" $S \
	's/(\t\t\t\tsec->binstallGrpkey = _FALSE;\n)\t\t\tsec->grp_key_in_place &= \(u8\)~BIT\(idx\);\n/$1/'
mutant "remove: a group key is installed after the current one went" $S \
	's/\t\t\tif \(sec->dot118021XGrpKeyid == idx\)\n\t\t\t\tsec->binstallGrpkey = _FALSE;\n//'
mutant "remove: another key ID's removal takes the current group key" $S \
	's/\t\t\tif \(sec->dot118021XGrpKeyid == idx\)\n(\t\t\t\tsec->binstallGrpkey = _FALSE;)/$1/'
mutant "remove: the bytes go before the flag a reader asks" $S \
	's/(\t\t\tif \(sec->dot118021XGrpKeyid == idx\)\n\t\t\t\tsec->binstallGrpkey = _FALSE;\n)(\t\t\tsec->grp_key_in_place &= \(u8\)~BIT\(idx\);\n)\t\t\tsmp_wmb\(\);\n(\t\t\t_rtw_memset\(&sec->dot118021XGrpKey\[idx\], 0, sizeof\(sec->dot118021XGrpKey\[idx\]\)\);\n)/$3$1$2/'
mutant "remove: a WEP key keeps its length" $S \
	's/\t\t\tsec->dot11DefKeylen\[idx\] = 0;\n//'
mutant "remove: a WEP key's bytes stay" $S \
	's/\t\t\t_rtw_memset\(&sec->dot11DefKey\[idx\], 0, sizeof\(sec->dot11DefKey\[idx\]\)\);\n//'
mutant "remove: a WEP key stays in the mask of keys to restore" $S \
	's/\t\t\tsec->key_mask &= \(u8\)~BIT\(idx\);\n//'
mutant "remove: a WEP slot is emptied only under a WEP cipher" $S \
	's/\t\tif \(sec->dot11DefKeylen\[idx\] != 0\) \{\n(\t\t\tsec->dot11DefKeylen\[idx\] = 0;)/\t\tif (is_wep_enc(sec->dot11PrivacyAlgrthm) && sec->dot11DefKeylen[idx] != 0) {\n$1/'
mutant "remove: a BIP key's bytes stay" $S \
	's/\t\t_rtw_memset\(&sec->dot11wBIPKey\[idx\], 0, sizeof\(sec->dot11wBIPKey\[idx\]\)\);\n//'
mutant "remove: a BIP key's mark stays" $S \
	's/(\t\t\tsec->binstallBIPkey = _FALSE;\n)\t\tsec->grp_key_in_place &= \(u8\)~BIT\(idx\);\n/$1/'
mutant "remove: a BIP key is installed after the current one went" $S \
	's/\t\tif \(sec->dot11wBIPKeyid == idx\)\n\t\t\tsec->binstallBIPkey = _FALSE;\n//'
mutant "remove: the other BIP key ID's removal takes the current one" $S \
	's/\t\tif \(sec->dot11wBIPKeyid == idx\)\n(\t\t\tsec->binstallBIPkey = _FALSE;)/$1/'
mutant "tx key: the WEP transmit key is not in use" rtw_security.h \
	's/\t\treturn idx == sec->dot11PrivacyKeyIndex;/\t\treturn false;/'
mutant "tx key: every WEP key is in use" rtw_security.h \
	's/\t\treturn idx == sec->dot11PrivacyKeyIndex;/\t\treturn true;/'
mutant "tx key: a WEP slot is a transmit key whatever the cipher" rtw_security.h \
	's/\tif \(is_wep_enc\(sec->dot11PrivacyAlgrthm\) && sec->dot11DefKeylen\[idx\] != 0\)\n(\t\treturn idx == sec->dot11PrivacyKeyIndex;)/\tif (sec->dot11DefKeylen[idx] != 0)\n$1/'
mutant "tx key: an AP's current group key is not in use" rtw_security.h \
	's/\treturn ap && rtw_group_key_slot_ready\(sec, idx\) && idx == sec->dot118021XGrpKeyid;/\treturn false;/'
mutant "tx key: a station's current group key is in use" rtw_security.h \
	's/\treturn ap && rtw_group_key_slot_ready\(sec, idx\) && idx == sec->dot118021XGrpKeyid;/\treturn rtw_group_key_slot_ready(sec, idx) \&\& idx == sec->dot118021XGrpKeyid;/'
mutant "tx key: every group key of an AP is in use" rtw_security.h \
	's/\treturn ap && rtw_group_key_slot_ready\(sec, idx\) && idx == sec->dot118021XGrpKeyid;/\treturn ap \&\& rtw_group_key_slot_ready(sec, idx);/'
mutant "tx key: an AP transmits with a key ID that holds no key" rtw_security.h \
	's/\treturn ap && rtw_group_key_slot_ready\(sec, idx\) && idx == sec->dot118021XGrpKeyid;/\treturn ap \&\& idx == sec->dot118021XGrpKeyid;/'
mutant "delete key: a station's key is answered removed while it is not associated" $C \
	's/\tret = rtw_shared_key_delete\(padapter, key_index, ap_mode,\n\t\t\t\t    ap_mode \|\| check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE\);/\tret = 0;\n\tif (ap_mode || (sta_mode \&\& check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE))\n\t\tret = rtw_shared_key_delete(padapter, key_index, ap_mode, _TRUE);/'
mutant "delete key: the WEP default key flag goes with a refused request" $C \
	's/\tif \(ret == 0 && key_index == psecuritypriv->dot11PrivacyKeyIndex\)\n/\tif (key_index == psecuritypriv->dot11PrivacyKeyIndex)\n/'
mutant "delete key: the WEP default key flag goes with any request for its key ID" $C \
	's/\n(#if [^\n]*\n\t\/\*\n\t \* No key that stays in use is answered as removed\.)/\n\tif (key_index == psecuritypriv->dot11PrivacyKeyIndex)\n\t\tpsecuritypriv->bWepDefaultKeyIdxSet = 0;\n$1/'
mutant "delete key: the WEP default key flag stays after its key went" $C \
	's/\tif \(ret == 0 && key_index == psecuritypriv->dot11PrivacyKeyIndex\)\n\t\tpsecuritypriv->bWepDefaultKeyIdxSet = 0;\n//'
mutant "delete key: a station's transmit key is taken away while it joins" $C \
	's/ap_mode \|\| check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE\);/ap_mode || check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE);/'
mutant "delete key: a station's transmit key is refused while it is not associated" $C \
	's/ap_mode \|\| check_fwstate\(pmlmepriv, _FW_LINKED \| _FW_UNDER_LINKING\) == _TRUE\);/_TRUE);/'
mutant "slot: a group key in place is not found" rtw_security.h \
	's/\tif \(sec->grp_key_in_place & BIT\(idx\)\)\n\t\treturn true;\n//'
mutant "slot: a WEP slot counts only under a WEP cipher" rtw_security.h \
	's/return idx < WEP_KEYS && sec->dot11DefKeylen\[idx\] != 0;/return idx < WEP_KEYS \&\& is_wep_enc(sec->dot11PrivacyAlgrthm) \&\& sec->dot11DefKeylen[idx] != 0;/'
mutant "slot: an empty WEP slot holds a key" rtw_security.h \
	's/ && sec->dot11DefKeylen\[idx\] != 0;/;/'
mutant "slot: key IDs 4 and 5 are WEP slots" rtw_security.h \
	's/return idx < WEP_KEYS && sec->dot11DefKeylen\[idx\] != 0;/return sec->dot11DefKeylen[idx] != 0;/'
mutant "slot: a key ID above 5 holds a key" rtw_security.h \
	's/\tif \(idx > BIP_MAX_KEYID\)\n\t\treturn false;\n(\tif \(sec->grp_key_in_place)/$1/'
# a group-addressed frame and the key ID it names (rtw_group_key_slot_ready()): software takes none with an empty one
mutant "group slot: a frame that names an empty key ID is decrypted with its zeroes" rtw_security.h \
	's/\treturn idx < WEP_KEYS && \(sec->grp_key_in_place & BIT\(idx\)\) != 0;/\treturn idx < WEP_KEYS;/'
mutant "group slot: a key ID is ready before a group key is installed" rtw_security.h \
	's/\tif \(sec->binstallGrpkey == _FALSE\)\n\t\treturn false;\n(\treturn idx < WEP_KEYS && \(sec->grp_key_in_place)/$1/'
mutant "group slot: a management group key's mark decrypts data frames" rtw_security.h \
	's/\treturn idx < WEP_KEYS && \(sec->grp_key_in_place & BIT\(idx\)\) != 0;/\treturn (sec->grp_key_in_place \& BIT(idx \& 7)) != 0;/'
mutant "group slot: TKIP decrypts a group frame by the installed flag alone" rtw_security.c \
	's/\t\t\t\tif \(!rtw_group_key_slot_ready\(psecuritypriv, prxattrib->key_index\)\) \{/\t\t\t\tif (psecuritypriv->binstallGrpkey == _FALSE) {/'
mutant "group slot: TKIP asks for the current key ID, not the frame's" rtw_security.c \
	's/\t\t\t\tif \(!rtw_group_key_slot_ready\(psecuritypriv, prxattrib->key_index\)\) \{/\t\t\t\tif (!rtw_group_key_slot_ready(psecuritypriv, psecuritypriv->dot118021XGrpKeyid)) {/'
mutant "group slot: CCMP decrypts a group frame by the installed flag alone" rtw_security.c \
	's/&& !rtw_group_key_slot_ready\(psecuritypriv, prxattrib->key_index\)\)/\&\& psecuritypriv->binstallGrpkey == _FALSE)/'
mutant "group slot: the Michael MIC of a group frame is checked by the installed flag alone" rtw_recv.c \
	's/\t\t\tif \(!rtw_group_key_slot_ready\(psecuritypriv, prxattrib->key_index\)\) \{/\t\t\tif (psecuritypriv->binstallGrpkey == _FALSE) {/'
# a robust management frame and the pairwise key it is protected with (rtw_mgmt_xmitframe_coalesce())
mutant "mgmt key: a frame is encrypted under a key that was taken away after the mark was read" rtw_xmit.c \
	's/\t\tif \(pn_uc && pn_sta->bpairwise_key_installed != _TRUE\) \{\n\t\t\tspin_unlock_bh\(&pn_sta->sta_xmitpriv\.tx_key_lock\);\n\t\t\tgoto xmitframe_coalesce_fail;\n\t\t\}\n//'
mutant "mgmt key: the second look at the mark is made after the key is copied" rtw_xmit.c \
	's/(\t\tif \(pn_uc && pn_sta->bpairwise_key_installed != _TRUE\) \{\n(?:[^\n]*\n){3})(\t\tif \(pn_uc && pattrib->key_type != IEEE80211W_WRONG_KEY\)\n[^\n]*\n)/$2$1/'
mutant "mgmt key: a frame whose key is gone is sent all the same" rtw_xmit.c \
	's/(\t\tif \(pn_uc && pn_sta->bpairwise_key_installed != _TRUE\) \{\n[^\n]*\n)\t\t\tgoto xmitframe_coalesce_fail;\n/$1\t\t\t;\n/'
# the management group key an AP signs with: refused as a deletion, and written only under security_key_mutex
mutant "bip tx: an AP's current management group key is not refused" rtw_security.h \
	's/#ifdef CONFIG_IEEE80211W\n\tif \(idx >= WEP_KEYS && idx <= BIP_MAX_KEYID\)\n(?:[^\n]*\n){2}#endif\n//'
mutant "bip tx: a station's management group key is refused" rtw_security.h \
	's/(\t\treturn )ap && (sec->binstallBIPkey == _TRUE)/$1$2/'
mutant "bip tx: a management group key that is not installed is refused" rtw_security.h \
	's/(\t\treturn ap && )sec->binstallBIPkey == _TRUE && /$1/'
mutant "bip tx: an empty management group key ID is refused" rtw_security.h \
	's/ && \(sec->grp_key_in_place & BIT\(idx\)\) != 0\n(\t\t       && idx == sec->dot11wBIPKeyid;)/\n$1/'
mutant "bip tx: the other management group key ID is refused" rtw_security.h \
	's/\n\t\t       && idx == sec->dot11wBIPKeyid;/;/'
mutant "bip lock: an AP's management group key is written without the lock" ioctl_cfg80211.c \
	's/\n\t\t\t\t_enter_critical_bh\(&padapter->security_key_mutex, &bip_irql\);\n/\n/'
mutant "bip lock: a station's management group key is written without the lock" ioctl_cfg80211.c \
	's/\n\t\t\t\t\t\t_enter_critical_bh\(&padapter->security_key_mutex, &bip_irql\);\n/\n/'
mutant "bip lock: the lock is left before the key is written" ioctl_cfg80211.c \
	's/(\n\t\t\t\t_enter_critical_bh\(&padapter->security_key_mutex, &bip_irql\);\n)/$1\t\t\t\t_exit_critical_bh(&padapter->security_key_mutex, &bip_irql);\n/'
mutant "bip lock: an AP's management group key is written without the lock (wireless extensions)" ioctl_linux.c \
	's/\n\t\t\t\t_enter_critical_bh\(&padapter->security_key_mutex, &bip_irql\);\n/\n/'
mutant "bip lock: a station's management group key is written without the lock (wireless extensions)" ioctl_linux.c \
	's/\n\t\t\t\t\t\t_enter_critical_bh\(&padapter->security_key_mutex, &bip_irql\);\n/\n/'
mutant "bip lock: stop_ap_mode() zeroes the security state without the lock" rtw_ap.c \
	's/\t_enter_critical_bh\(&padapter->security_key_mutex, &irqL\);\n(\tpadapter->securitypriv\.binstallGrpkey = _FALSE;)/$1/'
mutant "bip lock: stop_ap_mode() leaves the lock before it zeroes" rtw_ap.c \
	's/(\t\trtw_zero_keep\(&padapter->securitypriv, [^\n]*\n\t\}\n)((?:\t[^\n]*\n)*?)\t_exit_critical_bh\(&padapter->security_key_mutex, &irqL\);\n/\t_exit_critical_bh(&padapter->security_key_mutex, &irqL);\n$1$2/'
mutant "bip lock: a deleted key leaves the table without the lock" rtw_recv.c \
	's/\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n(\trtw_shared_key_remove\(sec, idx\);\n)\t_exit_critical_bh\(&adapter->security_key_mutex, &irqL\);\n/$1/'
# a group-addressed frame is encrypted, and its Michael MIC made, with the key of the key ID its IV names, copied once
mutant "group key id: the look at the key goes by the current key ID" rtw_security.h \
	's/\t\treturn !group \|\| rtw_group_key_slot_ready\(sec, keyid\);/\t\treturn !group || rtw_group_key_slot_ready(sec, sec->dot118021XGrpKeyid);/'
mutant "group key id: a group frame is encrypted with the current key ID's key" rtw_xmit.c \
	's/psecuritypriv->dot118021XGrpKey\[pattrib->key_idx\]\.skey, 16\);/psecuritypriv->dot118021XGrpKey[psecuritypriv->dot118021XGrpKeyid].skey, 16);/'
mutant "group key id: a group frame is not given its own key" rtw_xmit.c \
	's/\t\tif \(group && \(pattrib->encrypt == _TKIP_ \|\| pattrib->encrypt == _AES_\)\)\n\t\t\t_rtw_memcpy\([^\n]*\n//'
mutant "group key id: rtw_tkip_encrypt() reads the current group key" rtw_security.c \
	's/(\t\t\t \* xmitframe_swencrypt\(\) before this call\.\n\t\t\t \*\/\n)\t\t\tprwskey = pattrib->dot118021x_UncstKey\.skey;/$1\t\t\tprwskey = IS_MCAST(pattrib->ra) ? psecuritypriv->dot118021XGrpKey[psecuritypriv->dot118021XGrpKeyid].skey : pattrib->dot118021x_UncstKey.skey;/'
mutant "group key id: rtw_aes_encrypt() reads the current group key" rtw_security.c \
	's/(\t\t\t\/\* the frame\x27s own key, as in rtw_tkip_encrypt\(\) \*\/\n)\t\t\tprwskey = pattrib->dot118021x_UncstKey\.skey;/$1\t\t\tprwskey = IS_MCAST(pattrib->ra) ? psecuritypriv->dot118021XGrpKey[psecuritypriv->dot118021XGrpKeyid].skey : pattrib->dot118021x_UncstKey.skey;/'
mutant "group key id: a management frame keeps a key ID its IV does not name" rtw_xmit.c \
	's/\t\tpattrib->key_idx = kid;\n//'
mutant "group mic: the MIC key is taken from the current key ID" rtw_xmit.c \
	's/psecuritypriv->dot118021XGrptxmickey\[pattrib->key_idx\]\.skey, 16\);/psecuritypriv->dot118021XGrptxmickey[psecuritypriv->dot118021XGrpKeyid].skey, 16);/'
mutant "group mic: the MIC key is copied without a look at its key ID" rtw_xmit.c \
	's/(\t\t\tif \(bmcst\) \{\n)\t\t\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, _TKIP_, true, pattrib->key_idx\)\)\n\t\t\t\t\treturn _FAIL;\n/$1/'
mutant "group mic: a MIC key that went while it was copied is not noticed" rtw_xmit.c \
	's/\t\t\t\tsmp_rmb\(\);\n\t\t\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, _TKIP_, true, pattrib->key_idx\)\)\n\t\t\t\t\treturn _FAIL;\n//'
mutant "group mic: the second look has no barrier" rtw_xmit.c \
	's/\t\t\t\tsmp_rmb\(\);\n(\t\t\t\tif \(!rtw_tx_shared_key_there\(psecuritypriv, _TKIP_)/$1/'
mutant "group mic: a group frame's MIC is made with the frame's empty copy" rtw_xmit.c \
	's/\t\t\t\t_rtw_memcpy\(pattrib->dot11tkiptxmickey\.skey, [^\n]*\n//'
mutant "remove: a group key's bytes go with no barrier behind its mark" $S \
	's/(\t\t\tsec->grp_key_in_place &= \(u8\)~BIT\(idx\);\n)\t\t\tsmp_wmb\(\);\n/$1/'
mutant "remove: a WEP key's bytes go with no barrier behind its length" $S \
	's/(\t\t\tsec->key_mask &= \(u8\)~BIT\(idx\);\n)\t\t\tsmp_wmb\(\);\n/$1/'
mutant "join: a WPS join marks the entry as linked before its port is shut" rtw_mlme.c \
	's/(\t\tif \(padapter->securitypriv\.wps_ie_len != 0\) \{\n\t\t\tpsta->ieee8021x_blocked = _TRUE;\n\t\t\tpadapter->securitypriv\.wps_ie_len = 0;\n.*?\n\t\t\}\n\n)(\t\t\/\* before the entry is marked as linked, like the cipher above \*\/\n\t\trtw_joinbss_bind_sec\(padapter, psta\);\n\n)(\t\tupdate_sta_info\(padapter, psta\);\n\n)/$2$3$1/s'
# a join that is neither WPS nor 802.1X opens the port a reassociation may have kept shut (nokey_sites.awk)
mutant "join: an open join leaves the port an 802.1X association shut" rtw_mlme.c \
	's/\t\t\tpsta->ieee8021x_blocked = _FALSE;\n//'
mutant "join: an open join opens the port outside the key lock" rtw_mlme.c \
	's/\t\t\tspin_lock_irqsave\([^\n]*\n(\t\t\tpsta->ieee8021x_blocked = _FALSE;\n)\t\t\tspin_unlock_irqrestore\([^\n]*\n/$1/'
mutant "join: an 802.1X join opens its port ahead of its handshake" rtw_mlme.c \
	's/\} else if \(padapter->securitypriv\.dot11AuthAlgrthm != dot11AuthAlgrthm_8021X\) \{/} else {/'
mutant "join: an open join opens its port after the entry is marked as linked" rtw_mlme.c \
	's/\t\t\tpsta->ieee8021x_blocked = _FALSE;\n(.*?\t\tupdate_sta_info\(padapter, psta\);\n)/$1\t\tpsta->ieee8021x_blocked = _FALSE;\n/s'
mutant "join: a fast transition opens the port" rtw_mlme.c \
	's/(bool rtw_ft_update_stainfo\(.*?\n\t\tspin_lock_irqsave\(&psta->sta_xmitpriv\.tx_key_lock, flags\);\n)/$1\t\tpsta->ieee8021x_blocked = _FALSE;\n/s'
# the answer of the station's set-key command
site_mutant "none: the answer of a station's removal command is dropped (cfg80211)" $C \
	's/sta_cmd = (rtw_setstakey_cmd_session\(padapter, psta, sta_session, sta_open\);)/$1/'
site_mutant "none: a station's removal whose command was not made is answered as done (WEXT)" $L \
	's/\t+if \(!sta_open && !rtw_sta_key_removed\(pstapriv, psta, sta_session, sta_cmd == _SUCCESS\)\)\n\t+ret = -EAGAIN;\n//'
site_mutant "none: a station's key install whose command was not made is answered as failed" $C \
	's/if \(!sta_open && !rtw_sta_key_removed\(/if (!rtw_sta_key_removed(/'
site_mutant "none: a station's removal for an association that ended is answered -EAGAIN (cfg80211)" $C \
	's/if \(!sta_open && !rtw_sta_key_removed\(pstapriv, psta, sta_session, sta_cmd == _SUCCESS\)\)/if (!sta_open && sta_cmd != _SUCCESS)/'
site_mutant "none: a station's removal for an association that ended is answered -EAGAIN (WEXT)" $L \
	's/if \(!sta_open && !rtw_sta_key_removed\(pstapriv, psta, sta_session, sta_cmd == _SUCCESS\)\)/if (!sta_open && sta_cmd != _SUCCESS)/'
site_mutant "none: the answer of an AP's removal command is dropped (cfg80211)" $C \
	's/sta_cmd = (rtw_ap_set_pairwise_key_session\(padapter, psta, sta_session\);)/$1/'
site_mutant "none: an AP's removal whose command was not made is answered as done (WEXT)" $L \
	's/\t+if \(!keyed && !rtw_sta_key_removed\(pstapriv, psta, sta_session, sta_cmd == _SUCCESS\)\)\n\t+ret = -EAGAIN;\n//'
site_mutant "none: an AP's key install whose command was not made is answered as failed (cfg80211)" $C \
	's/if \(!keyed && !rtw_sta_key_removed\(/if (!rtw_sta_key_removed(/'
site_mutant "sites: the MIC keys of a WEXT station group key read for any key over 16 bytes" $L \
	's/if \(strcmp\(param->u\.crypt\.alg, "TKIP"\) == 0\) \{\n(\t+_rtw_memcpy\(padapter->securitypriv\.dot118021XGrptxmickey)/if (param->u.crypt.key_len > 16) {\n$1/'
site_mutant "sites: the MIC keys of a cfg80211 station group key read for every cipher" $C \
	's/\t+if \(strcmp\(param->u\.crypt\.alg, "TKIP"\) == 0\) \{\n(\t+_rtw_memcpy\(padapter->securitypriv\.dot118021XGrptxmickey[^\n]*\n[^\n]*\n)\t+\}\n/$1/'
site_mutant "sites: the MIC keys of a WEXT pairwise key read for every cipher" $L \
	's/if \(strcmp\(param->u\.crypt\.alg, "TKIP"\) == 0\) \{ \/\* set mic key \*\//if (1) { \/* set mic key *\//'
site_mutant "sites: a station's 802.1X port opened before the hand-over of its key (cfg80211)" $C \
	's/(\t\t\t\tsta_open = strcmp\(param->u\.crypt\.alg, "none"\) != 0;\n)/$1\t\t\t\tif (sta_open)\n\t\t\t\t\tpsta->ieee8021x_blocked = _FALSE;\n/'
site_mutant "sites: a station's 802.1X port opened before the hand-over of its key (WEXT)" $L \
	's/(\t\t\t\tsta_open = strcmp\(param->u\.crypt\.alg, "none"\) != 0;\n)/$1\t\t\t\tif (sta_open)\n\t\t\t\t\tpsta->ieee8021x_blocked = _FALSE;\n/'
site_mutant "sites: a station's 802.1X port not opened with its pairwise key" $C \
	's/\t\t\t\t\tif \(sta_open\)\n\t\t\t\t\t\tpsta->ieee8021x_blocked = _FALSE;\n//'
site_mutant "sites: an AP's station port set after the hand-over ended" $C \
	's/(\t\t\tpsta->ieee8021x_blocked = rtw_tx_key_ap_blocked\(.*?\? _TRUE : _FALSE;\n)(.*?)(\t\t\trtw_tx_key_handover_end\(padapter, psta\);\n)/$2$3$1/s'

mutant "floor: an entry given back leaves the floor where it was" rtw_tx_key.h \
	's/return pn > floor \? pn : floor;/return floor;/'
mutant "floor: an entry that drew less lowers the floor" rtw_tx_key.h \
	's/return pn > floor \? pn : floor;/return pn;/'
mutant "first number: a new key starts at the call's number, below frames on their way" rtw_tx_key.h \
	's/return old_pn > seq \? old_pn : seq;/return seq;/'
mutant "first number: a number handed over with the key is ignored" rtw_tx_key.h \
	's/return old_pn > seq \? old_pn : seq;/return old_pn;/'

A=rtw_rx_agg.h
mutant "agg: threshold not capped by the buffer" $A \
	's/return 0x0a00 \| \(pages < 5 \? pages : 5\);/return 0x0a05;/'
mutant "agg: aggregation left on with room for no page" $A \
	's/\tif \(pages == 0\)\n\t\treturn RTW_RX_AGG_REG_OFF;\n/\tif (pages == 0)\n\t\tpages = 5;\n/'
mutant "agg: full speed adapts" $A \
	's/return !usb3 && bulk_size == RTW_RX_AGG_HS_BULK_SIZE &&/return !usb3 \&\&/'
mutant "agg: USB 3 adapts" $A \
	's/return !usb3 && bulk_size == RTW_RX_AGG_HS_BULK_SIZE &&/return bulk_size >= RTW_RX_AGG_HS_BULK_SIZE \&\&/'
mutant "agg: a setting without a size threshold adapts" $A \
	's/bulk_size == RTW_RX_AGG_HS_BULK_SIZE && \(fixed & 0x00ff\) != 0;/bulk_size == RTW_RX_AGG_HS_BULK_SIZE;/'
mutant "agg: 48K tier one page early" $A \
	's/if \(pages >= 12\)\n\t\treturn 0x400c;/if (pages >= 11)\n\t\treturn 0x400c;/'
mutant "agg: failed write leaves the burst detector off" $A \
	's/c->dirty = 1;\n\tif \(c->state == RTW_RX_AGG_IDLE && !c->rearmed\) \{\n\t\tc->rearmed = 1;\n\t\trtw_rx_agg_arm\(c\);\n\t\}/c->dirty = 1;/'
mutant "agg: burst work retries a failing write without bound" $A \
	's/if \(c->state == RTW_RX_AGG_IDLE && !c->rearmed\) \{/if (c->state == RTW_RX_AGG_IDLE) {/'
mutant "agg: one retry of a failed write for good, not per watchdog call" $A \
	's/\treturn RTW_RX_AGG_WD_EARLY;\n\tc->rearmed = 0;\n/\treturn RTW_RX_AGG_WD_EARLY;\n/'
mutant "agg: early watchdog call hands out another retry" $A \
	's/(\tif \(span < period \/ 2\)\n\t\treturn RTW_RX_AGG_WD_EARLY;\n)\tc->rearmed = 0;\n/\tc->rearmed = 0;\n$1/'
mutant "agg: failed write not written again" $A \
	's/return \(state != c->state \|\| c->dirty\) \? state : RTW_RX_AGG_WD_NONE;/return (state != c->state) ? state : RTW_RX_AGG_WD_NONE;/'
mutant "agg: counts decided on after a failed write" $A \
	's/\telse if \(c->dirty\)\n\t\tstate = c->state;\n//'
mutant "agg: fixed setting not put back when switched off" $A \
	's/\tif \(!adapt\)\n\t\tstate = RTW_RX_AGG_ACTIVE;\n\telse if/\tif/'
mutant "agg: old count taken for a new burst" $A \
	's/if \(arm != b->arm \|\| \(long\)/if ((long)/'
mutant "agg: burst window never ends" $A \
	's/if \(arm != b->arm \|\| \(long\)\(now - b->start - window\) > 0\)/if (arm != b->arm)/'
mutant "agg: end of the burst window compared without regard to the wrap of the counter" $A \
	's/\(long\)\(now - b->start - window\) > 0/now > b->start + window/'
mutant "agg: burst detector on while aggregating" $A \
	's/static inline void rtw_rx_agg_leave\(struct rtw_rx_agg_ctl \*c\)\n\{\n\tWRITE_ONCE\(c->arm, 0\);/static inline void rtw_rx_agg_leave(struct rtw_rx_agg_ctl *c)\n{\n\t(void)c;/'
mutant "agg: arm value 0 at its wrap" $A \
	's/\tif \(\+\+c->arm_last == 0\)\n\t\tc->arm_last = 1;/\t++c->arm_last;/'
mutant "agg: idle after one quiet period" $A \
	's/if \(\+\+c->quiet >= RTW_RX_AGG_QUIET_PERIODS\)/if (++c->quiet >= 1)/'
mutant "agg: quiet count not reset by traffic" $A \
	's/\t\} else \{\n\t\tc->quiet = 0;\n\t\}\n\treturn RTW_RX_AGG_ACTIVE;/\t}\n\treturn RTW_RX_AGG_ACTIVE;/'
mutant "agg: aggregated bursts taken for quiet" $A \
	's/elapsed, period\) &&\n\t    bytes <= \(u64\)xfers \* RTW_RX_AGG_LONE_BYTES\) \{/elapsed, period)) {/'
mutant "agg: early watchdog call taken for a period" $A \
	's/\tif \(span < period \/ 2\)\n\t\treturn RTW_RX_AGG_WD_EARLY;\n//'
mutant "agg: watchdog call half a period after the last left out" $A \
	's/if \(span < period \/ 2\)/if (span <= period \/ 2)/'
mutant "agg: idle ended by the counts of a late watchdog call" $A \
	's/return rtw_rx_agg_rate_below\(xfers, RTW_RX_AGG_BUSY_XFERS, elapsed, period\) \?/return xfers < RTW_RX_AGG_BUSY_XFERS ?/'
mutant "agg: quiet judged on the counts of a short or long period" $A \
	's/if \(rtw_rx_agg_rate_below\(xfers, RTW_RX_AGG_QUIET_XFERS, elapsed, period\) &&/if (xfers < RTW_RX_AGG_QUIET_XFERS \&\&/'
mutant "agg: time since the last watchdog call cut to 32 bits" $A \
	's/\tif \(span != elapsed\)\n\t\tspan = ~\(u32\)0;\n//'
mutant "agg: rate compared in 32 bits" $A \
	's/return \(u64\)xfers \* period < \(u64\)limit \* elapsed;/return (u32)(xfers * period) < (u32)(limit * elapsed);/'
mutant "agg: lone-frame bound computed in 32 bits" $A \
	's/bytes <= \(u64\)xfers \* RTW_RX_AGG_LONE_BYTES/bytes <= (u32)(xfers * RTW_RX_AGG_LONE_BYTES)/'
mutant "agg: no transfer counted as full without a threshold" $A \
	's/\(u32\)\(reg & 0x00ff\) \* RTW_RX_AGG_PAGE : ~\(u32\)0;/(u32)(reg \& 0x00ff) * RTW_RX_AGG_PAGE : 0;/'
mutant "rest of a cut packet not told from a descriptor" $P \
	's/return res == RTL8814A_RX_BAD_CHAIN \|\| res == RTL8814A_RX_BAD_DRVINFO \|\|/return res == RTL8814A_RX_BAD_DRVINFO ||/'

mutant "msdu: a destination compared with LLC/SNAP in its first three bytes" rtw_rx_msdu.h \
	's/\tif \(rtw_rx_addr_equal\(it->pos, llc_snap\)\)/\tif (!memcmp(it->pos, llc_snap, 3))/'
mutant "site: WEP decrypts with a key slot that holds no key" rtw_security.c \
	's/\t\tif \(!rtw_wep_keylen_ok\(keylength\)\)\n\t\t\treturn _FAIL;\n//'
mutant "site: WEP checks the default key slot, not the one the frame names" rtw_security.c \
	's/rtw_wep_keylen_ok\(keylength\)/rtw_wep_keylen_ok(psecuritypriv->dot11DefKeylen[psecuritypriv->dot11PrivacyKeyIndex])/'
mutant "site: an answer to a shared key challenge taken as decrypted" rtw_mlme_ext.c \
	's/rtw_auth_challenge_answered\(offset != 0, /rtw_auth_challenge_answered(1, /'
mutant "site: a frame netif_rx() took not counted" recv_linux.c \
	's/(\t\tif \(ret == NET_RX_SUCCESS\) \{\n)\t\t\trtw_rx_stack_add\(precvpriv, 1, len\);\n/$1/'
mutant "site: a frame an AP forwards not counted" recv_linux.c \
	's/\t\t\t\t\t\trtw_rx_stack_add\(precvpriv, 1, len\);\n(\t\t\t\t\t\tsta_rx_delivered\(rframe->u\.hdr\.psta\);\n\t\t\t\t\t\tDBG_COUNTER\(padapter->rx_logs\.os_indicate_ap_forward\);)/$1/'
mutant "site: a NAPI batch not counted" recv_linux.c \
	's/\tif \(pkts\)\n\t\trtw_rx_stack_add\(precvpriv, pkts, bytes\);\n//'
mutant "site: a monitor frame counted whether netif_rx() took it or not" recv_linux.c \
	's/\t\} else if \(rtw_netif_rx\(padapter->pnetdev, skb\) == NET_RX_SUCCESS\) \{\n\t\trtw_rx_stack_add\(precvpriv, 1, len\);\n/\t} else if (rtw_rx_stack_add(precvpriv, 1, len), rtw_netif_rx(padapter->pnetdev, skb) == NET_RX_SUCCESS) {\n/'

# The model of the two station-side handlers in test_keys.c (site_install_sta()) copies at most 16 bytes of the
# key, stores the BSS's cipher and takes the MIC keys from bytes 16..23 and 24..31: the sources must say the same.
for f in $C $L; do
	site_mutant "model: a station's pairwise key copied in with a different bound ($f)" $f \
		's/(if \(sta_cipher\)\n[^\n]*\n[^\n]*key_len > )16( \? )16/${1}15${2}15/'
	site_mutant "model: a station's cipher is the call's, not the BSS's ($f)" $f \
		's/(if \(sta_cipher\)\n\t+psta->dot118021XPrivacy = )padapter->securitypriv\.dot11PrivacyAlgrthm;/$1rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len);/'
	site_mutant "model: a station's transmit MIC key is taken from the other half of the key ($f)" $f \
		's/(if \(sta_cipher\)\n(?:[^\n]*\n){3}[^\n]*dot11tkiptxmickey\.skey, &\(param->u\.crypt\.key\[)16/${1}24/'
	site_mutant "model: a station's receive MIC key is four bytes ($f)" $f \
		's/(if \(sta_cipher\)\n(?:[^\n]*\n){4}[^\n]*dot11tkiprxmickey\.skey, &\(param->u\.crypt\.key\[24\]\), )8/${1}4/'
done


mutant "edca: a record with a contention window of 0 taken" rtw_rx_ie.h \
	's/if \(ecw_min == 0 \|\| ecw_min > ecw_max\)/if (ecw_min > ecw_max)/'
mutant "edca: a record whose window is above its maximum taken" rtw_rx_ie.h \
	's/if \(ecw_min == 0 \|\| ecw_min > ecw_max\)/if (ecw_min == 0)/'
mutant "edca: a window equal to its maximum refused" rtw_rx_ie.h \
	's/ecw_min > ecw_max\)/ecw_min >= ecw_max)/'
mutant "edca: a set that leaves a category without a record taken" rtw_rx_ie.h \
	's/\treturn seen == 0x0f;\n/\treturn 1;\n/'
mutant "edca: the category read from the AIFSN bits" rtw_rx_ie.h \
	's/seen \|= 1u << \(\(rec\[4 \* i\] >> 5\) & 0x03\);/seen |= 1u << (rec[4 * i] \& 0x03);/'
mutant "edca: only the first record looked at" rtw_rx_ie.h \
	's/for \(i = 0; i < 4; i\+\+\) \{\n\t\tu8 ecw_min/for (i = 0; i < 1; i++) {\n\t\tu8 ecw_min/'
mutant "edca: an AIFSN below 2 used as sent" rtw_rx_ie.h \
	's/\treturn aifsn < 2 \? 2 : aifsn;\n/\treturn aifsn;\n/'
mutant "edca: an AIFSN of 1 used as sent" rtw_rx_ie.h \
	's/\treturn aifsn < 2 \? 2 : aifsn;\n/\treturn aifsn < 1 ? 2 : aifsn;\n/'
mutant "edca: the ACM bit read as AIFSN" rtw_rx_ie.h \
	's/u8 aifsn = aci_aifsn & 0x0f;/u8 aifsn = aci_aifsn \& 0x1f;/'
mutant "edca: the AIFS summed in 8 bits" rtw_rx_ie.h \
	's/u32 us = \(u32\)aifsn \* slot \+ sifs;/u8 us = aifsn * slot + sifs;/'
mutant "edca: an AIFS past 255 us written as summed" rtw_rx_ie.h \
	's/\treturn us > 255 \? 255 : us;\n/\treturn us;\n/'
mutant "edca: an AIFS of 255 us taken as one past the register" rtw_rx_ie.h \
	's/return us > 255 \? 255 : us;/return us >= 255 ? 254 : us;/'

mutant "monwalk: a walk for a monitor interface leaves its frames unmarked" rtl8814a_rxparse.h \
	's/pkt->for_monitor = agg->keep_fcs;/pkt->for_monitor = 0;/'
mutant "monwalk: a walk that only passes errors marks its frames" rtl8814a_rxparse.h \
	's/pkt->for_monitor = agg->keep_fcs;/pkt->for_monitor = agg->pass_errors;/'
mutant "monwalk: the FCS a walk kept is not said" rtl8814a_rxparse.h \
	's/\t\telse\n\t\t\tpkt->fcs_kept = agg->fcs_len;\n//'
mutant "monwalk: an FCS said kept by a walk that took it off" rtl8814a_rxparse.h \
	's/\tpkt->fcs_kept = 0;\n/\tpkt->fcs_kept = agg->fcs_len;\n/'
mutant "monwalk: a frame at a monitor interface is treated" rtw_rx_mon_walk.h \
	's/if \(rx_monitor \|\| !for_monitor\)/if (!for_monitor)/'
mutant "monwalk: a frame no walk marked is treated" rtw_rx_mon_walk.h \
	's/if \(rx_monitor \|\| !for_monitor\)/if (rx_monitor)/'
mutant "monwalk: an FCS error goes on" rtw_rx_mon_walk.h \
	's/\tif \(crc_err\)\n\t\treturn RTW_RX_MON_WALK_CRC_ERR;\n//'
mutant "monwalk: an ICV error goes on" rtw_rx_mon_walk.h \
	's/\tif \(icv_err\)\n\t\treturn RTW_RX_MON_WALK_ICV_ERR;\n//'
mutant "monwalk: a frame with both errors counted as an ICV error" rtw_rx_mon_walk.h \
	's/(\tif \(crc_err\)\n\t\treturn RTW_RX_MON_WALK_CRC_ERR;\n)(\tif \(icv_err\)\n\t\treturn RTW_RX_MON_WALK_ICV_ERR;\n)/$2$1/'
mutant "monwalk: the kept FCS stays on" rtw_rx_mon_walk.h \
	's/return fcs_kept \? RTW_RX_MON_WALK_TRIM : RTW_RX_MON_WALK_ASIS;/return RTW_RX_MON_WALK_ASIS;/'

rm -f ccmp_extract.h getters_extract.h wep_extract.h keys_extract.h bip_extract.h michael_extract.h mic_hdr_extract.h
rm -rf "$tmp"
mv_summary
