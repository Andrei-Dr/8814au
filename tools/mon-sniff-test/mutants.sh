#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rules of rtw_mon_sniff.h one way at
# a time in a scratch copy, rebuild, and require the test run to fail. A
# mutant that survives means that rule is not tested; a pattern that no
# longer matches the header is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
host=$(cd "${HOST:-../rx-parser-test}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:42
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. HOST="$host" WARN=-w mon_sniff_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/mon_sniff_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile main.c "$inc"/rtw_mon_sniff.h "$inc"/rtw_rx_frame.h "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/rtw_mon_sniff.h"
	if cmp -s "$inc/rtw_mon_sniff.h" "$tmp/rtw_mon_sniff.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_mon_sniff.h"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "the filter is opened without a vif that is up" \
	's/return vif_up && sta && !monitor && !mp && hw_ready;/return sta \&\& !monitor \&\& !mp \&\& hw_ready;/'
mutant "the filter is opened beside an AP" \
	's/return vif_up && sta && !monitor && !mp && hw_ready;/return vif_up \&\& !monitor \&\& !mp \&\& hw_ready;/'
mutant "the filter is opened over the monitor mode's" \
	's/return vif_up && sta && !monitor && !mp && hw_ready;/return vif_up \&\& sta \&\& !mp \&\& hw_ready;/'
mutant "the filter is opened in MP mode" \
	's/return vif_up && sta && !monitor && !mp && hw_ready;/return vif_up \&\& sta \&\& !monitor \&\& hw_ready;/'
mutant "the filter is opened with the hardware down" \
	's/return vif_up && sta && !monitor && !mp && hw_ready;/return vif_up \&\& sta \&\& !monitor \&\& !mp;/'
mutant "the filter is never opened" \
	's/return vif_up && sta && !monitor && !mp && hw_ready;/return false;/'
mutant "a vif beside a station is said to transmit only" \
	's/return sta \? RTW_MON_VIF_RX_STA : RTW_MON_VIF_RX_NONE;/return RTW_MON_VIF_RX_NONE;/'
mutant "a vif beside an AP is said to receive" \
	's/return sta \? RTW_MON_VIF_RX_STA : RTW_MON_VIF_RX_NONE;/return RTW_MON_VIF_RX_STA;/'
mutant "a vif beside a station in monitor mode is said to receive as beside a station" \
	's/\tif \(monitor\)\n\t\treturn RTW_MON_VIF_RX_ALL;\n\treturn sta/\tif (monitor \&\& !sta)\n\t\treturn RTW_MON_VIF_RX_ALL;\n\treturn sta/'
mutant "the beacon check is opened under a linked station" \
	's/return !ld && !lg && !tsf_periodic;/return !lg \&\& !tsf_periodic;/'
mutant "the beacon check is opened under a station that is linking" \
	's/return !ld && !lg && !tsf_periodic;/return !ld \&\& !tsf_periodic;/'
mutant "the beacon check is opened during a TSF update" \
	's/return !ld && !lg && !tsf_periodic;/return !ld \&\& !lg;/'
mutant "the beacon check is never opened" \
	's/return !ld && !lg && !tsf_periodic;/return false;/'
mutant "recording the checks drops the open state" \
	's/flags &= ~\(unsigned int\)\(RTW_MON_SNIFF_DATA_CHK \| RTW_MON_SNIFF_BCN_CHK\);/flags = 0;/'
mutant "a check that was recorded stays when the station drops it" \
	's/\tflags &= ~\(unsigned int\)\(RTW_MON_SNIFF_DATA_CHK \| RTW_MON_SNIFF_BCN_CHK\);\n//'
mutant "the check on data is recorded as the one on beacons" \
	's/\tif \(data\)\n\t\tflags \|= RTW_MON_SNIFF_DATA_CHK;/\tif (data)\n\t\tflags |= RTW_MON_SNIFF_BCN_CHK;/'
mutant "the check on beacons is not recorded" \
	's/\tif \(bcn\)\n\t\tflags \|= RTW_MON_SNIFF_BCN_CHK;\n//'
mutant "the deadline can be the value that means none" \
	's/return \(now \+ span\) \| 1;/return now + span;/'
mutant "the deadline is now" \
	's/return \(now \+ span\) \| 1;/return now | 1;/'
mutant "the deadline is compared without regard to a wrap" \
	's/return \(long\)\(now - until\) > 0;/return now > until;/'
mutant "the drain ends at its deadline, not behind it" \
	's/return \(long\)\(now - until\) > 0;/return (long)(now - until) >= 0;/'
mutant "the drain never ends" \
	's/return \(long\)\(now - until\) > 0;/return false;/'
mutant "monitor mode is filtered by the overlay" \
	's/\tif \(monitor\)\n\t\treturn RTW_MON_SNIFF_RX_OFF;\n\tif \(flags/\tif (flags/'
mutant "an open overlay copies nothing" \
	's/\tif \(flags & RTW_MON_SNIFF_OPEN\)\n\t\treturn RTW_MON_SNIFF_RX_COPY;\n//'
mutant "a drain wins over an overlay that is open again" \
	's/(\tif \(flags & RTW_MON_SNIFF_OPEN\)\n\t\treturn RTW_MON_SNIFF_RX_COPY;\n)(\treturn draining \? RTW_MON_SNIFF_RX_DRAIN : RTW_MON_SNIFF_RX_OFF;\n)/\tif (draining)\n\t\treturn RTW_MON_SNIFF_RX_DRAIN;\n$1$2/'
mutant "frames on their way at the close reach the station unfiltered" \
	's/return draining \? RTW_MON_SNIFF_RX_DRAIN : RTW_MON_SNIFF_RX_OFF;/return RTW_MON_SNIFF_RX_OFF;/'
mutant "the vif keeps getting copies while the close drains" \
	's/return draining \? RTW_MON_SNIFF_RX_DRAIN : RTW_MON_SNIFF_RX_OFF;/return draining ? RTW_MON_SNIFF_RX_COPY : RTW_MON_SNIFF_RX_OFF;/'
mutant "the software filter stays on without a drain" \
	's/return draining \? RTW_MON_SNIFF_RX_DRAIN : RTW_MON_SNIFF_RX_OFF;/return RTW_MON_SNIFF_RX_DRAIN;/'
mutant "a frame the parser refuses is the station's" \
	's/\tif \(rtw_rx_hdr_parse\(f, len, &h\) != RTW_RX_HDR_OK\)\n\t\treturn false;\n/\th.type = len ? RTW_RX_FC_TYPE(f) : 0; h.stype = len ? RTW_RX_FC_STYPE(f) : 0; h.to_ds = h.from_ds = 0;\n\tif (len < 10)\n\t\treturn false;\n/'
mutant "a frame to another receiver is the station's" \
	's/\tif \(!group && !rtw_mon_sniff_addr_eq\(f \+ 4, s->mac\)\)\n\t\treturn false;\n//'
mutant "a group-addressed frame is not the station's" \
	's/if \(!group && !rtw_mon_sniff_addr_eq\(f \+ 4, s->mac\)\)/if (!rtw_mon_sniff_addr_eq(f + 4, s->mac))/'
mutant "the receiver address is compared in its first byte only" \
	's/for \(i = 0; i < 6; i\+\+\) \{/for (i = 0; i < 1; i++) {/'
mutant "the receiver address is compared without its last byte" \
	's/for \(i = 0; i < 6; i\+\+\) \{/for (i = 0; i < 5; i++) {/'
mutant "every control frame to the station is the station's" \
	's/return \(\(s->map1 >> \(h\.stype >> 4\)\) & 1\) != 0;/return true;/'
mutant "no control frame is the station's" \
	's/return \(\(s->map1 >> \(h\.stype >> 4\)\) & 1\) != 0;/return false;/'
mutant "control frames go by the management map" \
	's/return \(\(s->map1 >> \(h\.stype >> 4\)\) & 1\) != 0;/return ((s->map0 >> (h.stype >> 4)) \& 1) != 0;/'
mutant "the control map is read one subtype off" \
	's/return \(\(s->map1 >> \(h\.stype >> 4\)\) & 1\) != 0;/return ((s->map1 >> ((h.stype >> 4) + 1)) \& 1) != 0;/'
mutant "the management map is not asked" \
	's/\t\tif \(!\(\(s->map0 >> \(h\.stype >> 4\)\) & 1\)\)\n\t\t\treturn false;\n//'
mutant "management frames go by the control map" \
	's/if \(!\(\(s->map0 >> \(h\.stype >> 4\)\) & 1\)\)/if (!((s->map1 >> (h.stype >> 4)) \& 1))/'
mutant "beacons of other BSSs reach a linked station" \
	's/\t\tif \(\(h\.stype == 0x80 \|\| h\.stype == 0x50\) && \(s->flags & RTW_MON_SNIFF_BCN_CHK\)\)\n\t\t\treturn s->link && rtw_mon_sniff_addr_eq\(f \+ 16, s->bssid\);\n//'
mutant "probe responses are not under the BSSID check" \
	's/\(h\.stype == 0x80 \|\| h\.stype == 0x50\) && \(s->flags/(h.stype == 0x80) \&\& (s->flags/'
mutant "beacons are not under the BSSID check" \
	's/\(h\.stype == 0x80 \|\| h\.stype == 0x50\) && \(s->flags/(h.stype == 0x50) \&\& (s->flags/'
mutant "the BSSID check on beacons holds during a scan" \
	's/\(h\.stype == 0x80 \|\| h\.stype == 0x50\) && \(s->flags & RTW_MON_SNIFF_BCN_CHK\)/(h.stype == 0x80 || h.stype == 0x50)/'
mutant "the BSSID check on beacons goes by the check on data" \
	's/h\.stype == 0x50\) && \(s->flags & RTW_MON_SNIFF_BCN_CHK\)/h.stype == 0x50) \&\& (s->flags \& RTW_MON_SNIFF_DATA_CHK)/'
mutant "an unlinked station gets beacons under the check" \
	's/return s->link && rtw_mon_sniff_addr_eq\(f \+ 16, s->bssid\);/return rtw_mon_sniff_addr_eq(f + 16, s->bssid);/'
mutant "a beacon is matched by its sender, not its BSSID" \
	's/return s->link && rtw_mon_sniff_addr_eq\(f \+ 16, s->bssid\);/return s->link \&\& rtw_mon_sniff_addr_eq(f + 10, s->mac);/'
mutant "every beacon passes the check while linked" \
	's/return s->link && rtw_mon_sniff_addr_eq\(f \+ 16, s->bssid\);/return s->link;/'
mutant "an unlinked station gets data" \
	's/if \(!s->link \|\| \(h\.to_ds && h\.from_ds\)\)/if (h.to_ds \&\& h.from_ds)/'
mutant "a four-address frame is the station's" \
	's/if \(!s->link \|\| \(h\.to_ds && h\.from_ds\)\)/if (!s->link)/'
mutant "group data reaches a station that does not take it" \
	's/\t\tif \(group && !s->bmc_data\)\n\t\t\treturn false;\n//'
mutant "unicast data is dropped with the group data" \
	's/if \(group && !s->bmc_data\)/if (!s->bmc_data)/'
mutant "data of other BSSs reaches the station" \
	's/\t\tif \(s->flags & RTW_MON_SNIFF_DATA_CHK\) \{\n\t\t\tbssid = rtw_rx_frame_bssid\(f, len\);\n\t\t\treturn bssid && rtw_mon_sniff_addr_eq\(bssid, s->bssid\);\n\t\t\}\n//'
mutant "the BSSID check on data holds when the station took it off" \
	's/if \(s->flags & RTW_MON_SNIFF_DATA_CHK\) \{/if (1) {/'
mutant "the BSSID check on data goes by the check on beacons" \
	's/if \(s->flags & RTW_MON_SNIFF_DATA_CHK\) \{/if (s->flags \& RTW_MON_SNIFF_BCN_CHK) {/'
mutant "the BSSID of a data frame is always address 3" \
	's/bssid = rtw_rx_frame_bssid\(f, len\);/bssid = f + 16;/'
mutant "a data frame is matched against the station's own address" \
	's/return bssid && rtw_mon_sniff_addr_eq\(bssid, s->bssid\);/return bssid \&\& rtw_mon_sniff_addr_eq(bssid, s->mac);/'

mv_summary
