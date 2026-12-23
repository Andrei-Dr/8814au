#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: take one rule at a time out of a scratch copy
# of core/rtw_tdls.c, and require "make check" on that copy to fail. A mutant
# that survives means nothing holds the rule; a pattern that no longer matches
# the handler it names is an error too, so this list cannot silently rot.
#
# A mutant is killed only by a case of the test that failed: the line that
# names the case is printed with it. A run that fails any other way (a copy
# that does not compile, say) is ABORTED, which is an error, not a kill.
#
# Each entry: name | handler | perl substitution applied to that handler's
# text only (other handlers of the file share lines with it).
set -u
cd "$(dirname "$0")" || exit 2
drv=$(cd "${DRV:-../..}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the log the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0
only=${MUTANT_ONLY:-}
F=core/rtw_tdls.c

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" || exit 2
	cp Makefile main.c shim.h "$tmp/t/" || exit 2
	cp "$drv/$F" "$drv/core/rtw_mlme_ext.c" "$tmp/src/core/" || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s -C "$tmp/t" CORE=../src/core INC="$drv/include" RXP="$drv/tools/rx-parser-test" WARN=-w check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it: a copy that
# fails by itself would count every mutant as killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 fn=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	total=$((total + 1))
	scratch
	FN="$fn" SUB="$subst" perl -0pi -e 'my ($fn, $sub) = @ENV{qw(FN SUB)};
		s/^(sint \Q$fn\E\(.*?^\}\n)/my $f = $1; eval "\$f =~ $sub; 1" or die $@; $f/mse' "$tmp/src/$F" || exit 2
	if cmp -s "$drv/$F" "$tmp/src/$F"; then
		echo "STALE    $name: the pattern does not match $fn() in $F"
		fail=$((fail + 1))
		return
	fi
	if passes; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	elif line=$(grep -m 1 -E '^FAILED case: ' "$tmp/run.log"); then
		echo "killed   $name [$line]"
	else
		echo "ABORTED  $name: the run failed and named no failed case; its last lines:"
		tail -n 3 "$tmp/run.log"
		fail=$((fail + 1))
	fi
}

Q=On_TDLS_Ch_Switch_Req
mutant "request: stored without asking the channel set" $Q \
	's/if \(!rtw_rfctl_chset_is_chbw_valid\(adapter_to_rfctl\(padapter\), off_ch, bw, ch_offset\)\) \{/if (0) {/'
mutant "request: a refusal that only logs" $Q \
	's/(on side %u\\n", __func__, off_ch, bw, ch_offset\);\n)\t\treturn _FAIL;\n/$1/'
mutant "request: the set asked about the frame's channel, not the one stored" $Q \
	's/adapter_to_rfctl\(padapter\), off_ch, bw, ch_offset\)\)/adapter_to_rfctl(padapter), *(ptr + 2), bw, ch_offset))/'
mutant "request: the set asked at one width whatever the side" $Q \
	's/bw = ch_offset \? CHANNEL_WIDTH_40 : CHANNEL_WIDTH_20;/bw = CHANNEL_WIDTH_20;/'
mutant "request: the set asked about no side" $Q \
	's/adapter_to_rfctl\(padapter\), off_ch, bw, ch_offset\)\)/adapter_to_rfctl(padapter), off_ch, bw, HAL_PRIME_CHNL_OFFSET_DONT_CARE))/'
mutant "request: the side of an earlier switch kept" $Q \
	's/ch_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;\n\n\t\/\* Parsing/ch_offset = pchsw_info->ch_offset;\n\n\t\/* Parsing/'
mutant "request: the switch times stored before the set is asked" $Q \
	's/\tbw = ch_offset \?/\tptdls_sta->ch_switch_time = switch_time;\n\tptdls_sta->ch_switch_timeout = switch_timeout;\n\tbw = ch_offset ?/'
mutant "request: the channel stored before the set is asked" $Q \
	's/\tbw = ch_offset \?/\tpchsw_info->off_ch_num = off_ch;\n\tbw = ch_offset ?/'
mutant "request: the side stored before the set is asked" $Q \
	's/\tbw = ch_offset \?/\tpchsw_info->ch_offset = ch_offset;\n\tbw = ch_offset ?/'
mutant "request: the peer's address stored before the set is asked" $Q \
	's/\tbw = ch_offset \?/\t_rtw_memcpy(pchsw_info->addr, ptdls_sta->cmn.mac_addr, ETH_ALEN);\n\tbw = ch_offset ?/'
mutant "request: the monitor timer stopped before the set is asked" $Q \
	's/\tbw = ch_offset \?/\t_cancel_timer_ex(&ptdls_sta->ch_sw_monitor_timer);\n\tbw = ch_offset ?/'
mutant "request: the switch times stored before the frame is read" $Q \
	's/(\n\tptr \+= prx_pkt_attrib->hdrlen)/\n\tptdls_sta->ch_switch_time = switch_time;\n\tptdls_sta->ch_switch_timeout = switch_timeout;\n$1/'
mutant "request: the channel stored as it is read" $Q \
	's/\toff_ch = \*\(ptr \+ 2\);\n/\toff_ch = *(ptr + 2);\n\tpchsw_info->off_ch_num = off_ch;\n/'
mutant "request: the side stored as its element is read" $Q \
	's/\t\t\t\tch_offset = HAL_PRIME_CHNL_OFFSET_LOWER;\n/\t\t\t\tch_offset = HAL_PRIME_CHNL_OFFSET_LOWER;\n\t\t\t\tpchsw_info->ch_offset = ch_offset;\n/'
mutant "request: the switch times stored as their element is read" $Q \
	's/\t\t\tswitch_time = \(RTW_GET_LE16/\t\t\tptdls_sta->ch_switch_time = switch_time = (RTW_GET_LE16/'
mutant "request: a channel the station may not transmit first on taken" $Q \
	's/\n\t\t\|\| !rtw_rfctl_chset_can_beacon\(adapter_to_rfctl\(padapter\), off_ch, bw, ch_offset\)\)\) \{/)) {/'
mutant "request: a radar channel taken where the rule lets an AP of ours onto it" $Q \
	's/\(rtw_is_dfs_chbw\(off_ch, bw, ch_offset\)\n\t\t\|\| /(/'
mutant "request: the pair asked about as its channel alone" $Q \
	's/!rtw_rfctl_chset_can_beacon\(adapter_to_rfctl\(padapter\), off_ch, bw, ch_offset\)/!rtw_rfctl_chset_can_beacon(adapter_to_rfctl(padapter), off_ch, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE)/'
mutant "request: the way back refused" $Q \
	's/if \(!\(off_ch == pmlmeext->cur_channel\n/if (!(0\n/'
mutant "request: any side of the link's channel taken as the way back" $Q \
	's/ && ch_offset == pmlmeext->cur_ch_offset\)\)\)/)))/'
mutant "request: any width around the link's channel taken as the way back" $Q \
	's/\n\t      && \(bw == CHANNEL_WIDTH_20\n\t\t  \|\| \(pmlmeext->cur_bwmode >= CHANNEL_WIDTH_40 && ch_offset == pmlmeext->cur_ch_offset\)\)\)/)/'
mutant "request: a 20 MHz link taken to have a side" $Q \
	's/pmlmeext->cur_bwmode >= CHANNEL_WIDTH_40 && //'
mutant "request: a refusal for transmitting first that only logs" $Q \
	's/(may not transmit first on ch%u at width %u on side %u\\n", __func__, off_ch, bw, ch_offset\);\n)\t\treturn _FAIL;\n/$1/'
mutant "request: the channel stored between the two questions" $Q \
	's/\tif \(!\(off_ch == pmlmeext->cur_channel\n/\tpchsw_info->off_ch_num = off_ch;\n\tif (!(off_ch == pmlmeext->cur_channel\n/'

rm -rf "$tmp"
echo "mutants: $((total - fail)) of $total killed"
[ "$fail" -eq 0 ]
