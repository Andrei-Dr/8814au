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
MV_FAIL='^main\.c:[0-9]+: |^raw-sites: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the files the Makefile reads, in a scratch tree of the driver's layout
FILES="include/rtw_inject_raw.h include/rtw_mgnt_agg.h include/ieee80211.h include/wifi.h include/rtw_xmit.h include/hal_com.h
include/rtw_rf.h include/cmn_info/rtw_sta_info.h core/rtw_xmit.c core/rtw_mlme_ext.c hal/hal_intf.c
hal/rtl8814a/usb/rtl8814au_xmit.c"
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
	make -s INC="$tmp/include" CORE="$tmp/core" HAL="$tmp/hal" GEN="$tmp/gen" OUT="$tmp/t" "$@"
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
	if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the baseline first: a scratch copy that fails without a mutation would "kill" every mutant
scratch
if ! mk raw-sites >"$tmp/sites.log" 2>&1 || ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 ||
   ! "$tmp/t" "$iters" >"$tmp/run.log" 2>&1; then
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
	's/if \(\(req->mcs_known & IEEE80211_RADIOTAP_MCS_HAVE_BW\) &&\n/if (1 \&\&\n/'
mutant "20 MHz sideband sent as 40 MHz" $X \
	's/\(req->mcs_flags & IEEE80211_RADIOTAP_MCS_BW_MASK\) == IEEE80211_RADIOTAP_MCS_BW_40\)/(req->mcs_flags \& IEEE80211_RADIOTAP_MCS_BW_MASK) != 0)/'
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
	's/\t\t\tdefault:\n\t\t\t\t\/\* sideband encodings and 160 MHz \*\/\n\t\t\t\treturn -EINVAL;/\t\t\tdefault:\n\t\t\t\tbreak;/'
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

# the HAL
mutant "shared transfer reserved for the short frame only" $U \
	's/\tif \(len < WLAN_HDR_A3_LEN\)\n\t\tlen = WLAN_HDR_A3_LEN;\n//'
mutant "injected frames through the management frame protection" $I \
	's/\tif \(!pmgntframe->attrib.inject.injected &&\n/\tif (1 \&\&\n/'

mv_summary
