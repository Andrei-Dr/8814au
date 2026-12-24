#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header or of the driver source the tests are cut from, and require
# the source check (make raw-sites) or the test run to fail. A mutant that
# survives means that rule is not tested; one that only fails to build proves
# nothing and counts as not killed; a pattern that no longer matches its file
# is an error too, so this list cannot silently rot.
#
# Each entry: name | file, relative to the driver tree | perl substitution
# applied to the whole file.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
root=${ROOT:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
iters=${MUTANT_ITERS:-2000}
# a kill counts only with a failure line: the test's (main.c:35 prints
# "main.c:<line>: <check>"), the source check's (Makefile:58, :65, :71 and :94
# print "raw-sites: ..."), or a sanitizer report, which names the fault (the
# test is built with -fsanitize, Makefile:30 and :34)
MV_FAIL='^main\.c:[0-9]+: |^raw-sites: |^untouched: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the files the Makefile reads, in a scratch tree of the driver's layout
FILES="include/rtw_inject_raw.h include/rtw_mgnt_agg.h include/ieee80211.h include/wifi.h include/rtw_xmit.h include/hal_com.h
include/rtw_rf.h include/cmn_info/rtw_sta_info.h core/rtw_xmit.c core/rtw_mlme_ext.c hal/hal_intf.c
hal/rtl8814a/usb/rtl8814au_xmit.c include/rtl8814a_xmit.h include/wlan_bssdef.h hal/rtl8814a/rtl8814a_xmit.c"
# in some trees only: the queue chosen per injected frame
OPTIONAL="include/rtw_inject_queue.h"

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/include/cmn_info" "$tmp/core" "$tmp/hal/rtl8814a/usb" "$tmp/gen" || exit 2
	for f in $FILES; do
		cp "$root/$f" "$tmp/$f" || exit 2
	done
	for f in $OPTIONAL; do
		[ ! -f "$root/$f" ] || cp "$root/$f" "$tmp/$f" || exit 2
	done
}

mk() {
	make -s INC="$tmp/include" CORE="$tmp/core" HAL="$tmp/hal" GEN="$tmp/gen" OUT="$tmp/t" OUT_NOBF="$tmp/tn" "$@"
}

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$root/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	mk raw-sites >"$tmp/sites.log" 2>&1
	rc=$?
	if [ "$rc" != 0 ]; then
		mv_judge "$name" "$rc" "$tmp/sites.log"
		return
	fi
	if ! mk WARN=-w UNTOUCHED="$tmp/u" "$tmp/t" "$tmp/tn" "$tmp/u" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	# the default build, then the one without CONFIG_BEAMFORMING when the first one passes
	sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null
	rc=$?
	if [ "$rc" = 0 ]; then
		sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/tn" "$iters" "$tmp/run.log" 2>/dev/null
		rc=$?
	fi
	# then a frame that asks for no newer field, against the lines 31b3976ea printed
	if [ "$rc" = 0 ]; then
		mk WARN=-w UNTOUCHED="$tmp/u" untouched >"$tmp/run.log" 2>&1
		rc=$?
	fi
	mv_judge "$name" "$rc" "$tmp/run.log"
}

# the baseline first: a scratch copy that fails without a mutation would "kill" every mutant
scratch
if ! mk raw-sites >"$tmp/sites.log" 2>&1 || ! mk WARN=-w UNTOUCHED="$tmp/u" "$tmp/t" "$tmp/tn" "$tmp/u" >"$tmp/build.log" 2>&1 ||
   ! "$tmp/t" "$iters" >"$tmp/run.log" 2>&1 || ! "$tmp/tn" "$iters" >>"$tmp/run.log" 2>&1 ||
   ! mk WARN=-w UNTOUCHED="$tmp/u" untouched >>"$tmp/run.log" 2>&1; then
	echo "BASELINE the scratch copy fails without a mutation (see $tmp/sites.log, $tmp/build.log, $tmp/run.log)"
	exit 2
fi

H=include/rtw_inject_raw.h
X=core/rtw_xmit.c
M=core/rtw_mlme_ext.c
U=hal/rtl8814a/usb/rtl8814au_xmit.c
I=hal/hal_intf.c

# the length rule
mutant "short frames sent without the parameter" $H \
	's/unsigned int min = \(raw & RTW_INJECT_RAW_SHORT\) \?/unsigned int min = 1 ?/'
mutant "parameter ignored" $H \
	's/unsigned int min = \(raw & RTW_INJECT_RAW_SHORT\) \?/unsigned int min = 0 ?/'
mutant "any bit of the parameter lowers the floor" $H \
	's/unsigned int min = \(raw & RTW_INJECT_RAW_SHORT\) \?/unsigned int min = raw ?/'
mutant "short frames on another bit" $H \
	's/#define RTW_INJECT_RAW_SHORT\t\t0x1/#define RTW_INJECT_RAW_SHORT\t\t0x2/'
mutant "a frame of no bytes sent with the parameter" $H \
	's/#define RTW_INJECT_RAW_MIN_FRAME_LEN\t1/#define RTW_INJECT_RAW_MIN_FRAME_LEN\t0/'
mutant "one-byte frames refused with the parameter" $H \
	's/#define RTW_INJECT_RAW_MIN_FRAME_LEN\t1/#define RTW_INJECT_RAW_MIN_FRAME_LEN\t2/'
mutant "nine-byte frames sent without the parameter" $H \
	's/#define RTW_INJECT_MIN_FRAME_LEN\t10/#define RTW_INJECT_MIN_FRAME_LEN\t9/'
mutant "ten-byte frames refused" $H \
	's/#define RTW_INJECT_MIN_FRAME_LEN\t10/#define RTW_INJECT_MIN_FRAME_LEN\t11/'
mutant "upper bound dropped" $H \
	's/return len >= min && len <= max;/return len >= min;/'
mutant "upper bound dropped with the parameter" $H \
	's/return len >= min && len <= max;/return len >= min \&\& (len <= max || (raw \& RTW_INJECT_RAW_SHORT));/'
mutant "longest frame refused" $H \
	's/return len >= min && len <= max;/return len >= min \&\& len < max;/'
mutant "one byte more than the room" $H \
	's/return len >= min && len <= max;/return len >= min \&\& len <= max + 1;/'
mutant "lower bound dropped" $H \
	's/return len >= min && len <= max;/return len <= max;/'

# the entry: where the rule is applied and what is read
mutant "length rule not applied by the entry" $X \
	's/if \(unlikely\(!rtw_inject_len_ok\(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw\)\)\)/if (unlikely(len > XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET))/'
mutant "length rule applied without the parameter" $X \
	's/rtw_inject_len_ok\(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw\)/rtw_inject_len_ok(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, 1)/'
mutant "length rule ahead of the FCS" $X \
	's/(\tif \(req.has_fcs\) \{\n\t\tif \(unlikely\(len < RTW_INJECT_FCS_LEN\)\)\n\t\t\tgoto fail;\n\t\tlen -= RTW_INJECT_FCS_LEN;\n\t\}\n)(.*?)(\tif \(unlikely\(!rtw_inject_len_ok\(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw\)\)\)\n\t\tgoto fail;\n)/$3$1$2/s'
mutant "length changed behind the rule" $X \
	's/(\tif \(unlikely\(!rtw_inject_len_ok\(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw\)\)\)\n\t\tgoto fail;\n)/$1\tlen = rtw_max(len, 10);\n/'
mutant "parameter not read once per frame" $X \
	's/unsigned int raw = READ_ONCE\(rtw_inject_raw\);/unsigned int raw = 0;/; s/rtw_inject_len_ok\(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw\)/rtw_inject_len_ok(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, READ_ONCE(rtw_inject_raw))/'
mutant "parameter read a second time" $X \
	's/(\tif \(unlikely\(!rtw_inject_len_ok\(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw\)\)\)\n\t\tgoto fail;\n)/$1\tif (READ_ONCE(rtw_inject_raw) > 1)\n\t\tgoto fail;\n/'
[ ! -f "$root/include/rtw_inject_queue.h" ] ||
mutant "header read from the skb beyond the frame" $X \
	's/\thdr_len = rtw_min\(len, \(unsigned int\)RTW_INJECT_UP_HDR_LEN\);/\thdr_len = RTW_INJECT_UP_HDR_LEN;/'
mutant "buffer of its own not cleared" $X \
	's/\t_rtw_memset\(pmgntframe->buf_addr, 0, WLANHDR_OFFSET \+ TXDESC_OFFSET\);\n(\tpframe = \(u8 \*\)\(pmgntframe->buf_addr\) \+ TXDESC_OFFSET;\n\tskb_copy_bits)/$1/'
mutant "header room in a shared transfer not cleared" $X \
	's/\t\t\tif \(len < WLAN_HDR_A3_LEN\)\n\t\t\t\t_rtw_memset\(pframe, 0, WLAN_HDR_A3_LEN\);\n//'
mutant "header room in a shared transfer cleared from ten bytes up only" $X \
	's/\t\t\tif \(len < WLAN_HDR_A3_LEN\)\n\t\t\t\t_rtw_memset/\t\t\tif (len >= 10 \&\& len < WLAN_HDR_A3_LEN)\n\t\t\t\t_rtw_memset/'

mutant "frame copied with the sender's FCS" $X \
	's/\tskb_copy_bits\(skb, rtap_len, pframe, len\);\n(\n\trtw_inject_fill_attrib)/\tskb_copy_bits(skb, rtap_len, pframe, len + RTW_INJECT_FCS_LEN);\n$1/'
mutant "buffer of its own cleared after the copy" $X \
	's/(\t_rtw_memset\(pmgntframe->buf_addr, 0, WLANHDR_OFFSET \+ TXDESC_OFFSET\);\n)(\tpframe = \(u8 \*\)\(pmgntframe->buf_addr\) \+ TXDESC_OFFSET;\n\tskb_copy_bits\(skb, rtap_len, pframe, len\);\n)/$2$1/'
mutant "header room in a shared transfer cleared after the copy" $X \
	's/(\t\t\tif \(len < WLAN_HDR_A3_LEN\)\n\t\t\t\t_rtw_memset\(pframe, 0, WLAN_HDR_A3_LEN\);\n)(\t\t\tskb_copy_bits\(skb, rtap_len, pframe, len\);\n)/$2$1/'
mutant "frame placed while the interface is down" $X \
	's/if \(unlikely\(!padapter->bup \|\| !rtw_is_hw_init_completed\(padapter\)\)\)/if (unlikely(!rtw_is_hw_init_completed(padapter)))/'
mutant "frame placed on a channel the channel plan in force lacks" $X \
	's/if \(unlikely\(!READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)\)\)/if (0)/'
mutant "frame placed on a channel the channel plan lacks with the parameter" $X \
	's/if \(unlikely\(!READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)\)\)/if (unlikely(!READ_ONCE(adapter_to_rfctl(padapter)->oper_ch_in_set) \&\& !raw))/'
mutant "frame placed on a channel the channel plan lacks with the bit for short frames" $X \
	's/if \(unlikely\(!READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)\)\)/if (unlikely(!READ_ONCE(adapter_to_rfctl(padapter)->oper_ch_in_set) \&\& !(raw \& RTW_INJECT_RAW_SHORT)))/'
mutant "frame placed on a channel the channel plan lacks with a bit for rates" $X \
	's/if \(unlikely\(!READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)\)\)/if (unlikely(!READ_ONCE(adapter_to_rfctl(padapter)->oper_ch_in_set) \&\& !(raw \& (RTW_INJECT_RAW_VHT_2G | RTW_INJECT_RAW_VHT_MCS))))/'
mutant "refused frame not counted" $X \
	's/(static void rtw_mon_xmit_drop\(.*?)\telse\n\t\tpadapter->xmitpriv.tx_drop\+\+;\n/$1/s'

# the readers
mutant "sequence number read from a frame that has none" $X \
	's/\tif \(len >= RTW_INJECT_SEQ_END &&\n\t    \(frame_ctl & RTW_IEEE80211_FCTL_FTYPE\) != RTW_IEEE80211_FTYPE_CTL\)/\tif ((frame_ctl \& RTW_IEEE80211_FCTL_FTYPE) != RTW_IEEE80211_FTYPE_CTL)/'
mutant "sequence number read one byte early" $X \
	's/#define RTW_INJECT_SEQ_END\t\t24/#define RTW_INJECT_SEQ_END\t\t23/'
mutant "sequence number taken from a control frame" $X \
	's/\tif \(len >= RTW_INJECT_SEQ_END &&\n\t    \(frame_ctl & RTW_IEEE80211_FCTL_FTYPE\) != RTW_IEEE80211_FTYPE_CTL\)/\tif (len >= RTW_INJECT_SEQ_END)/'
mutant "frame sent in another length than it came with" $X \
	's/\tpattrib->pktlen = len;\n\tpattrib->inject.injected = 1;/\tpattrib->pktlen = len < 10 ? 10 : len;\n\tpattrib->inject.injected = 1;/'
mutant "addresses read from the descriptor room" $M \
	's/(void update_mgntframe_attrib_addr\(.*?)\tpframe = \(u8 \*\)\(pmgntframe->buf_addr\) \+ TXDESC_OFFSET;/$1\tpframe = (u8 *)(pmgntframe->buf_addr);/s'
mutant "transmitter address read behind a three-address header" $M \
	's/_rtw_memcpy\(pattrib->ta, get_addr2_ptr\(pframe\), ETH_ALEN\);/_rtw_memcpy(pattrib->ta, get_addr2_ptr(pframe) + 9, ETH_ALEN);/'

# the rate a frame asks for
mutant "legacy rate that does not exist" $X \
	's/if \(!rtw_inject_legacy_rate\(req->legacy\) \|\| \(band_5g && IS_CCK_RATE\(req->legacy\)\)\)/if (band_5g \&\& IS_CCK_RATE(req->legacy))/'
mutant "CCK rate on 5 GHz" $X \
	's/if \(!rtw_inject_legacy_rate\(req->legacy\) \|\| \(band_5g && IS_CCK_RATE\(req->legacy\)\)\)/if (!rtw_inject_legacy_rate(req->legacy))/'
mutant "9 Mb\/s refused" $X \
	's/\tcase MGN_9M:\n//'
mutant "MCS 32" $X \
	's/if \(req->mcs > 31\)/if (req->mcs > 32)/'
mutant "MCS 31 refused" $X \
	's/if \(req->mcs > 31\)/if (req->mcs > 30)/'
mutant "40 MHz taken from a width that is not known" $X \
	's/if \(req->mcs_known & IEEE80211_RADIOTAP_MCS_HAVE_BW\) \{/if (1) {/'
mutant "20 MHz sideband sent as 40 MHz" $X \
	's/(\t\t\tcase IEEE80211_RADIOTAP_MCS_BW_40:\n)(\t\t\t\tr->bw = CHANNEL_WIDTH_40;\n\t\t\t\tbreak;\n)(\t\t\tcase IEEE80211_RADIOTAP_MCS_BW_20L:\n\t\t\tcase IEEE80211_RADIOTAP_MCS_BW_20U:\n)/$1$3$2/'
mutant "STBC for another stream count" $X \
	's/if \(stbc && stbc != r->nss\)/if (0)/'
mutant "STBC streams not counted twice" $X \
	's/nsts = r->stbc \? 2 \* r->nss : r->nss;/nsts = r->nss;/'
mutant "more streams than TX chains" $X \
	's/if \(nsts > GET_HAL_TX_NSS\(padapter\)\)/if (0)/'
mutant "as many streams as TX chains refused" $X \
	's/if \(nsts > GET_HAL_TX_NSS\(padapter\)\)/if (nsts >= GET_HAL_TX_NSS(padapter))/'
mutant "VHT rate on 2.4 GHz without the parameter" $X \
	's/if \(!band_5g && !\(raw & RTW_INJECT_RAW_VHT_2G\)\)/if (0)/'
mutant "VHT rate on 2.4 GHz refused with the parameter" $X \
	's/if \(!band_5g && !\(raw & RTW_INJECT_RAW_VHT_2G\)\)/if (!band_5g)/'
mutant "VHT rate on 2.4 GHz with any bit of the parameter" $X \
	's/if \(!band_5g && !\(raw & RTW_INJECT_RAW_VHT_2G\)\)/if (!band_5g \&\& !raw)/'
mutant "VHT rate on 2.4 GHz with the bit for short frames" $X \
	's/if \(!band_5g && !\(raw & RTW_INJECT_RAW_VHT_2G\)\)/if (!band_5g \&\& !(raw \& RTW_INJECT_RAW_SHORT))/'
mutant "VHT rates on 2.4 GHz on another bit" $H \
	's/#define RTW_INJECT_RAW_VHT_2G\t\t0x2/#define RTW_INJECT_RAW_VHT_2G\t\t0x8/'
mutant "VHT rate with no streams" $X \
	's/if \(!r->nss \|\| r->nss > 4 \|\| mcs > 9\)/if (r->nss > 4 || mcs > 9)/'
mutant "VHT rate with no streams with the parameter" $X \
	's/if \(!r->nss \|\| r->nss > 4 \|\| mcs > 9\)/if ((!r->nss \&\& !raw) || r->nss > 4 || mcs > 9)/'
mutant "VHT rate with five streams" $X \
	's/if \(!r->nss \|\| r->nss > 4 \|\| mcs > 9\)/if (!r->nss || r->nss > 5 || mcs > 9)/'
mutant "VHT MCS 10" $X \
	's/if \(!r->nss \|\| r->nss > 4 \|\| mcs > 9\)/if (!r->nss || r->nss > 4 || mcs > 10)/'
mutant "VHT MCS 10 with the parameter" $X \
	's/if \(!r->nss \|\| r->nss > 4 \|\| mcs > 9\)/if (!r->nss || r->nss > 4 || (mcs > 9 \&\& !raw))/'
mutant "CCK rate on 5 GHz with the parameter" $X \
	's/if \(!rtw_inject_legacy_rate\(req->legacy\) \|\| \(band_5g && IS_CCK_RATE\(req->legacy\)\)\)/if (!rtw_inject_legacy_rate(req->legacy) || (band_5g \&\& IS_CCK_RATE(req->legacy) \&\& !raw))/'
mutant "more streams than TX chains with the parameter" $X \
	's/if \(nsts > GET_HAL_TX_NSS\(padapter\)\)/if (nsts > GET_HAL_TX_NSS(padapter) \&\& !raw)/'
mutant "wider than the tuned channel with the parameter" $X \
	's/\(r->bw > hal->current_channel_bw \|\| hal->current_channel_bw > CHANNEL_WIDTH_80\)\)/(r->bw > hal->current_channel_bw || hal->current_channel_bw > CHANNEL_WIDTH_80) \&\& !raw)/'
mutant "rate resolved without the parameter" $X \
	's/rtw_inject_resolve_rate\(padapter, &req, &rate, raw\)/rtw_inject_resolve_rate(padapter, \&req, \&rate, 0)/'
mutant "VHT rate code of another stream count" $X \
	's/r->rate = MGN_VHT1SS_MCS0 \+ \(r->nss - 1\) \* 10 \+ mcs;/r->rate = MGN_VHT1SS_MCS0 + mcs;/'
mutant "160 MHz and sideband encodings sent as 20 MHz" $X \
	's/\t\t\tdefault:\n\t\t\t\t\/\* 160 MHz and its sidebands \*\/\n\t\t\t\treturn -EINVAL;/\t\t\tdefault:\n\t\t\t\tbreak;/'
mutant "VHT width taken when it is not known" $X \
	's/if \(req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH\) \{/if (1) {/'
mutant "VHT MCS 9 at 20 MHz without the parameter" $X \
	's/\(\(mcs == 9 && r->bw == CHANNEL_WIDTH_20 && r->nss != 3\) \|\|\n\t\t     \(mcs == 6/((mcs == 6/'
mutant "VHT MCS 9 at 20 MHz refused for three streams" $X \
	's/\(mcs == 9 && r->bw == CHANNEL_WIDTH_20 && r->nss != 3\)/(mcs == 9 \&\& r->bw == CHANNEL_WIDTH_20)/'
mutant "VHT MCS 6 at 80 MHz with three streams without the parameter" $X \
	's/ \|\|\n\t\t     \(mcs == 6 && r->bw == CHANNEL_WIDTH_80 && r->nss == 3\)\)\)/))/'
mutant "undefined VHT combinations without the parameter" $X \
	's/if \(!\(raw & RTW_INJECT_RAW_VHT_MCS\) &&\n/if (0 \&\&\n/'
mutant "undefined VHT combinations refused with the parameter" $X \
	's/if \(!\(raw & RTW_INJECT_RAW_VHT_MCS\) &&\n/if (1 \&\&\n/'
mutant "undefined VHT combinations with any bit of the parameter" $X \
	's/if \(!\(raw & RTW_INJECT_RAW_VHT_MCS\) &&\n/if (!raw \&\&\n/'
mutant "undefined VHT combinations with the bit for 2.4 GHz" $X \
	's/if \(!\(raw & RTW_INJECT_RAW_VHT_MCS\) &&\n/if (!(raw \& RTW_INJECT_RAW_VHT_2G) \&\&\n/'
mutant "VHT rate on 2.4 GHz with the bit for undefined combinations" $X \
	's/if \(!band_5g && !\(raw & RTW_INJECT_RAW_VHT_2G\)\)/if (!band_5g \&\& !(raw \& RTW_INJECT_RAW_VHT_MCS))/'
mutant "undefined VHT combinations on another bit" $H \
	's/#define RTW_INJECT_RAW_VHT_MCS\t\t0x4/#define RTW_INJECT_RAW_VHT_MCS\t\t0x8/'
mutant "wider than the tuned channel" $X \
	's/\(r->bw > hal->current_channel_bw \|\| hal->current_channel_bw > CHANNEL_WIDTH_80\)\)/(hal->current_channel_bw > CHANNEL_WIDTH_80))/'
mutant "40 MHz on a channel tuned to 160 MHz" $X \
	's/\(r->bw > hal->current_channel_bw \|\| hal->current_channel_bw > CHANNEL_WIDTH_80\)\)/(r->bw > hal->current_channel_bw))/'
mutant "rate identifier of one stream for every HT rate" $X \
	's/pattrib->raid = IS_HT_RATE\(r->rate\) \? ht_raid\[r->nss - 1\] : vht_raid\[r->nss - 1\];/pattrib->raid = IS_HT_RATE(r->rate) ? ht_raid[0] : vht_raid[r->nss - 1];/'
mutant "HT rate identifier for a VHT rate" $X \
	's/pattrib->raid = IS_HT_RATE\(r->rate\) \? ht_raid\[r->nss - 1\] : vht_raid\[r->nss - 1\];/pattrib->raid = ht_raid[r->nss - 1];/'

# what a header asks for and the driver does not do: marked, counted once per frame sent
mutant "short preamble not marked" $X \
	's/if \(\*arg & IEEE80211_RADIOTAP_F_SHORTPRE\)\n/if (0)\n/'
mutant "greenfield marked without its format bit known" $X \
	's/if \(\(arg\[0\] & IEEE80211_RADIOTAP_MCS_HAVE_FMT\) && /if (/'
mutant "greenfield not marked" $X \
	's/req->ignored \|= RTW_INJECT_IGN_HT_GREENFIELD;/;/'
mutant "fields not done not marked" $X \
	's/req->ignored \|= rtw_inject_ignored_field\(index\);/;/'
mutant "transmit power in dBm not marked" $X \
	's/\tcase IEEE80211_RADIOTAP_DBM_TX_POWER:\n//'
mutant "antenna marked as transmit power" $X \
	's/return RTW_INJECT_IGN_ANTENNA;/return RTW_INJECT_IGN_TX_POWER;/'
mutant "RTS retries not marked" $X \
	's/\tcase IEEE80211_RADIOTAP_RTS_RETRIES:\n\t\treturn RTW_INJECT_IGN_RTS_RETRIES;\n//'
mutant "a frame sent without what it asked for not counted" $X \
	's/if \(unlikely\(req.ignored \| rate.ignored\)\)/if (0)/'
mutant "a rate rule not done not counted" $X \
	's/if \(unlikely\(req.ignored \| rate.ignored\)\)/if (unlikely(req.ignored))/'

# the VHT group id and partial AID
mutant "group id read from another byte" $X \
	's/req->vht_group_id = arg\[9\];/req->vht_group_id = arg[8];/'
mutant "partial AID read as one byte" $X \
	's/req->vht_partial_aid = get_unaligned_le16\(arg \+ 10\);/req->vht_partial_aid = arg[10];/'
mutant "group id sent with a rate that is not VHT" $X \
	's/if \(req->rate_kind != RTW_INJECT_RATE_VHT\)\n\t\treturn _FALSE;/if (0)\n\t\treturn _FALSE;/'
mutant "group id 64 sent" $X \
	's/req->vht_group_id > RTW_INJECT_GROUP_ID_MAX\)/req->vht_group_id > 64)/'
mutant "partial AID 512 sent" $X \
	's/req->vht_partial_aid > RTW_INJECT_PARTIAL_AID_MAX\)/req->vht_partial_aid > 512)/'
mutant "group id sent when it is not known" $X \
	's/if \(req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID\)\n\t\t\t\tr->group_id/if (1)\n\t\t\t\tr->group_id/'
mutant "partial AID sent when it is not known" $X \
	's/if \(req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_PARTIAL_AID\)\n\t\t\t\tr->partial_aid/if (1)\n\t\t\t\tr->partial_aid/'
mutant "group not sent not marked" $X \
	's/r->ignored \|= RTW_INJECT_IGN_VHT_GROUP;/;/'
mutant "group sent in a build without the fields" $X \
	's/#else\n\treturn _FALSE;\n#endif/#else\n\treturn req->rate_kind == RTW_INJECT_RATE_VHT;\n#endif/'
mutant "group id not set on the frame" $X \
	's/\tpattrib->txbf_g_id = rate->group_id;\n//'
mutant "partial AID set as the group id" $X \
	's/pattrib->txbf_p_aid = rate->partial_aid;/pattrib->txbf_p_aid = rate->group_id;/'

# a narrower frame placed in a part of the tuned channel
mutant "HT 20L placed while not tuned to 40 MHz" $X \
	's/if \(hal->current_channel_bw != CHANNEL_WIDTH_40\)\n\t\t\t\t\tr->ignored/if (0)\n\t\t\t\t\tr->ignored/'
mutant "HT 20L and 20U swapped" $X \
	's/IEEE80211_RADIOTAP_MCS_BW_20L \? 2 : 3\)/IEEE80211_RADIOTAP_MCS_BW_20L ? 3 : 2)/'
mutant "VHT half of 40 MHz sent while not tuned to 40 MHz" $X \
	's/if \(hal->current_channel_bw != CHANNEL_WIDTH_40\)\n\t\t\t\t\treturn -EINVAL;/if (0)\n\t\t\t\t\treturn -EINVAL;/'
mutant "VHT 40 MHz in 80 sent while not tuned to 80 MHz" $X \
	's/(case 6:\n\t\t\t\tif \()hal->current_channel_bw != CHANNEL_WIDTH_80\)/${1}0)/'
mutant "VHT quarter of 80 MHz sent while not tuned to 80 MHz" $X \
	's/(case 10:\n\t\t\t\tif \()hal->current_channel_bw != CHANNEL_WIDTH_80\)/${1}0)/'
mutant "VHT 40 MHz in 80 sent at 20 MHz" $X \
	's/\t\t\t\tr->bw = CHANNEL_WIDTH_40;\n(\t\t\t\tr->sc = rtw_inject_sc)/$1/'
mutant "lower and upper 40 MHz of 80 swapped" $X \
	's/case 5:\n\t\treturn VHT_DATA_SC_40_LOWER_OF_80MHZ;/case 5:\n\t\treturn VHT_DATA_SC_40_UPPER_OF_80MHZ;/'
mutant "lowest quarter of 80 MHz placed as the highest" $X \
	's/case 7:\n\t\treturn VHT_DATA_SC_20_LOWEST_OF_80MHZ;/case 7:\n\t\treturn VHT_DATA_SC_20_UPPERST_OF_80MHZ;/'
mutant "second quarter of 80 MHz placed as the third" $X \
	's/case 8:\n\t\treturn VHT_DATA_SC_20_LOWER_OF_80MHZ;/case 8:\n\t\treturn VHT_DATA_SC_20_UPPER_OF_80MHZ;/'
mutant "sub-channel not set on the frame" $X \
	's/\tpattrib->inject.sc = rate->sc;\n//'

# RTS/CTS and CTS-to-self
mutant "RTS asked for, CTS-to-self set" $X \
	's/(\tif \(rts\)\n\t\tpattrib->vcs_mode = )RTS_CTS;/${1}CTS_TO_SELF;/'
mutant "CTS-to-self over RTS when both are asked for" $X \
	's/\trts = req->has_tx_flags && \(req->tx_flags & IEEE80211_RADIOTAP_F_TX_RTS\);/\trts = req->has_tx_flags \&\& (req->tx_flags \& IEEE80211_RADIOTAP_F_TX_RTS) \&\& !(req->tx_flags \& IEEE80211_RADIOTAP_F_TX_CTS);/'
mutant "CTS-to-self not set" $X \
	's/(F_TX_CTS\)\)\n\t\tpattrib->vcs_mode = )CTS_TO_SELF;/${1}NONE_VCS;/'
mutant "protection left from the frame before" $X \
	's/(F_TX_CTS\)\)\n\t\tpattrib->vcs_mode = CTS_TO_SELF;\n)\telse\n\t\tpattrib->vcs_mode = NONE_VCS;\n/$1/'

# the HAL
mutant "shared transfer reserved for the short frame only" $U \
	's/\tif \(len < WLAN_HDR_A3_LEN\)\n\t\tlen = WLAN_HDR_A3_LEN;\n//'
mutant "injected frames through the management frame protection" $I \
	's/\tif \(!pmgntframe->attrib.inject.injected &&\n/\tif (1 \&\&\n/'
mutant "sub-channel of a 20 MHz frame not written" $U \
	's/if \(pattrib->bwmode != CHANNEL_WIDTH_20 \|\| pattrib->inject.sc\)/if (pattrib->bwmode != CHANNEL_WIDTH_20)/'
mutant "sub-channel asked for replaced by the primary channel's" $U \
	's/pattrib->inject.sc \? pattrib->inject.sc :/0 ? 0 :/'
mutant "RTS written as CTS-to-self" $U \
	's/SET_TX_DESC_RTS_ENABLE_8814A\(ptxdesc, 1\);/SET_TX_DESC_CTS2SELF_8814A(ptxdesc, 1);/'
mutant "protection for every frame" $U \
	's/if \(pattrib->vcs_mode == RTS_CTS \|\| pattrib->vcs_mode == CTS_TO_SELF\) \{/if (1) {/'
mutant "protection without its rate" $U \
	's/\t\tSET_TX_DESC_RTS_RATE_8814A\(ptxdesc, DESC_RATE24M\);\n//'
mutant "RTS fallback of 5 GHz on 2.4 GHz" $U \
	's/current_band_type == BAND_ON_5G \? 4 : 0\)/current_band_type == BAND_ON_5G ? 4 : 4)/'
mutant "no RTS fallback on 5 GHz" $U \
	's/current_band_type == BAND_ON_5G \? 4 : 0\)/current_band_type == BAND_ON_5G ? 0 : 0)/'

# transmit stamps: where a placed frame is held for its stamp
mutant "a frame in its own buffer not held for its stamp" $X \
	's/\trtw_inject_tstamp_hold\(&pmgntframe->pxmitbuf->inject_tstamp, skb\);\n//'
mutant "a frame added to a shared transfer not held for its stamp" $X \
	's/\t\t\trtw_inject_tstamp_hold\(&pxmitbuf->inject_tstamp, skb\);\n//'
mutant "a frame refused for TX state held all the same" $X \
	's/(\tif \(RTW_CANNOT_TX\(padapter\)\) \{\n\t\trtw_free_xmitbuf\(pxmitpriv, pmgntframe->pxmitbuf\);)/\trtw_inject_tstamp_hold(\&pmgntframe->pxmitbuf->inject_tstamp, skb);\n$1/'
mutant "a frame in its own buffer held after it went out" $X \
	's/(\trtw_inject_tstamp_hold\(&pmgntframe->pxmitbuf->inject_tstamp, skb\);\n)(.*?\n)(sent:\n)/$2$1$3/s'
mutant "a frame that filled a shared transfer held after it went out" $X \
	's/(\t\t\trtw_inject_tstamp_hold\(&pxmitbuf->inject_tstamp, skb\);\n)(.*?)(\t\t\tif \(full\)\n\t\t\t\trtw_hal_mgnt_agg_xmit\(padapter\);\n)/$2$3$1/s'

# an RTS no station answers, and what a replayed capture carries
mutant "an RTS for a frame to a group address" $X \
	's/return len >= 4 \+ ETH_ALEN && !IS_MCAST\(GetAddr1Ptr\(pframe\)\);/return len >= 4 + ETH_ALEN;/'
mutant "an RTS for a frame sent with NOACK" $X \
	's/\tif \(req->has_tx_flags && \(req->tx_flags & IEEE80211_RADIOTAP_F_TX_NOACK\)\)\n\t\treturn _FALSE;\n\treturn len >= 4/\treturn len >= 4/'
mutant "an RTS for a frame with no receiver address" $X \
	's/return len >= 4 \+ ETH_ALEN &&/return len >= 4 + ETH_ALEN - 1 \&\&/'
mutant "no RTS for the shortest frame that names its receiver" $X \
	's/return len >= 4 \+ ETH_ALEN &&/return len >= 4 + ETH_ALEN + 1 \&\&/'
mutant "an RTS nobody answers left out and not counted" $X \
	's/\t\treq->ignored \|= RTW_INJECT_IGN_RTS;\n//'
mutant "an RTS nobody answers counted and sent all the same" $X \
	's/(\t\treq->ignored \|= RTW_INJECT_IGN_RTS;\n)\t\trts = _FALSE;\n/$1/'
mutant "the CTS-to-self asked for left out with an RTS nobody answers" $X \
	's/\t\trts = _FALSE;\n\t\}\n\tif \(rts\)\n\t\tpattrib->vcs_mode = RTS_CTS;\n\telse if \(req->has_tx_flags/\t\trts = _FALSE;\n\t\tpattrib->vcs_mode = NONE_VCS;\n\t\treturn;\n\t}\n\tif (rts)\n\t\tpattrib->vcs_mode = RTS_CTS;\n\telse if (req->has_tx_flags/'
mutant "a replayed capture's antenna field and short preamble counted" $X \
	's/\tif \(!req->has_tx_flags\)\n\t\treq->ignored &= ~\(RTW_INJECT_IGN_ANTENNA/\tif (0)\n\t\treq->ignored \&= ~(RTW_INJECT_IGN_ANTENNA/'
mutant "a sender's antenna field and short preamble passed over" $X \
	's/\tif \(!req->has_tx_flags\)\n\t\treq->ignored &= ~\(RTW_INJECT_IGN_ANTENNA/\tif (1)\n\t\treq->ignored \&= ~(RTW_INJECT_IGN_ANTENNA/'
mutant "a replayed capture's short preamble counted" $X \
	's/~\(RTW_INJECT_IGN_ANTENNA \| RTW_INJECT_IGN_SHORT_PREAMBLE\)/~(RTW_INJECT_IGN_ANTENNA)/'
mutant "a replayed capture's other requests passed over too" $X \
	's/~\(RTW_INJECT_IGN_ANTENNA \| RTW_INJECT_IGN_SHORT_PREAMBLE\)/~(RTW_INJECT_IGN_ANTENNA | RTW_INJECT_IGN_SHORT_PREAMBLE | RTW_INJECT_IGN_TX_POWER)/'


# a frame that asks for none of the newer fields is built as at 31b3976ea: each of these makes it differ
mutant "an untouched 20 MHz frame gets a bandwidth and a sub-channel" $U \
	's/if \(pattrib->bwmode != CHANNEL_WIDTH_20 \|\| pattrib->inject\.sc\)/if (pattrib->bwmode != CHANNEL_WIDTH_20 || !pattrib->inject.sc)/'
mutant "an untouched frame gets a sub-channel" $X \
	's/\tpattrib->inject\.sc = rate->sc;/\tpattrib->inject.sc = rate->sc | 1;/'
mutant "an untouched frame gets CTS-to-self" $X \
	's/(\tif \(rts\)\n\t\tpattrib->vcs_mode = RTS_CTS;\n\telse if \(req->has_tx_flags[^\n]*\n\t\tpattrib->vcs_mode = CTS_TO_SELF;\n\telse\n\t\tpattrib->vcs_mode = )NONE_VCS;/${1}CTS_TO_SELF;/'
mutant "an untouched frame gets a VHT group" $X \
	's/\tpattrib->txbf_g_id = rate->group_id;/\tpattrib->txbf_g_id = rate->group_id + 1;/'
mutant "an untouched frame keeps its stale protection" $X \
	's/(\t\tpattrib->vcs_mode = CTS_TO_SELF;\n)\telse\n\t\tpattrib->vcs_mode = NONE_VCS;\n/$1/'

mv_summary
