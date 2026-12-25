#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the headers, rebuild, and require the test run to fail (a failed
# check or a sanitizer report). A mutant that survives means that rule is
# not tested; a pattern that no longer matches the source is an error too,
# so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:36 prints
# "<file>:<line>: <check>") or a sanitizer report: the test is built with
# -fsanitize (Makefile:16), and mutants here take out bounds of the kept
# ranges and the rate tables, which only the address sanitizer may see;
# run.log is the test program's output alone, where the helper also takes
# the reports this shape does not name (the C library's fortify check)
MV_FAIL='^main\.c:[0-9]+: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 file=$2 subst=$3
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	for h in rtw_zero_keep.h rtw_tx_rate_info.h rtw_txrpt_req.h rtw_chain_signal.h rtw_sta_session.h rtw_rx_bar.h rtw_sta_flags.h rtw_sta_nss.h cmn_info/rtw_sta_info.h; do
		mkdir -p "$tmp/$(dirname "$h")" || exit 2
		[ -f "$inc/$h" ] && cp "$inc/$h" "$tmp/$h"
	done
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" --run "$tmp/run.log"
}

R=rtw_tx_rate_info.h
mutant "code past the last rate decoded" $R \
	's/if \(code > RTW_TXR_CODE_LAST\)\n\t\treturn false;\n//'
mutant "last rate refused" $R \
	's/code > RTW_TXR_CODE_LAST/code >= RTW_TXR_CODE_LAST/'
mutant "reported width ignored" $R \
	's/\tif \(rpt_bw < bw\)\n\t\tbw = rpt_bw;\n//'
mutant "reported width may widen the link" $R \
	's/if \(rpt_bw < bw\)/if (rpt_bw <= RTW_TXR_BW_160)/'
mutant "legacy rate keeps the link width" $R \
	's/\t\tout->sgi = 0;\n\t\tbw = RTW_TXR_BW_20;\n/\t\tout->sgi = 0;\n/'
mutant "legacy rate keeps short GI" $R \
	's/\t\tout->sgi = 0;\n\t\tbw = RTW_TXR_BW_20;\n/\t\tbw = RTW_TXR_BW_20;\n/'
mutant "HT rate wider than 40 MHz" $R \
	's/\t\tif \(bw > RTW_TXR_BW_40\)\n\t\t\tbw = RTW_TXR_BW_40;\n//'
mutant "HT streams not derived" $R \
	's/\t\tout->nss = out->mcs \/ 8 \+ 1;\n//'
mutant "VHT MCS not reduced per stream" $R \
	's/out->mcs = idx % 10;/out->mcs = idx;/'
mutant "VHT streams off by one" $R \
	's/out->nss = idx \/ 10 \+ 1;/out->nss = idx \/ 10;/'
mutant "80+80 link not counted as 160" $R \
	's/return bw == RTW_TXR_BW_80_80 \? RTW_TXR_BW_160 : RTW_TXR_BW_20;/return RTW_TXR_BW_20;/'
mutant "odd link width passed through" $R \
	's/\tif \(bw <= RTW_TXR_BW_160\)\n\t\treturn bw;\n\treturn bw == RTW_TXR_BW_80_80 \? RTW_TXR_BW_160 : RTW_TXR_BW_20;/\treturn bw;/'
mutant "short GI bit dropped" $R \
	's/out->sgi = !!\(rate & RTW_TXR_SGI\);/out->sgi = 0;/'
mutant "OFDM table shifted" $R \
	's/60, 90, 120, 180, 240, 360, 480, 540,/60, 90, 120, 180, 240, 360, 540, 480,/'
mutant "fixed rate not taken first" $R \
	's/\tif \(fixed\)\n\t\treturn RTW_TXR_SRC_FIXED;\n//'
mutant "initial rate taken while the firmware adapts" $R \
	's/\tif \(!fw_adapts\)\n\t\treturn macid_ok/\tif (!fw_adapts || !reported)\n\t\treturn macid_ok/'
mutant "report taken while the firmware does not adapt" $R \
	's/\tif \(!fw_adapts\)\n\t\treturn macid_ok \? RTW_TXR_SRC_INITIAL : RTW_TXR_SRC_NONE;\n//'
mutant "initial rate for a MAC ID that has none" $R \
	's/return macid_ok \? RTW_TXR_SRC_INITIAL : RTW_TXR_SRC_NONE;/return RTW_TXR_SRC_INITIAL;/'
mutant "report taken before one came" $R \
	's/return reported \? RTW_TXR_SRC_REPORT : RTW_TXR_SRC_NONE;/return RTW_TXR_SRC_REPORT;/'

Q=rtw_txrpt_req.h
mutant "counts taken with no request open" $Q \
	's/if \(!req->open \|\| macid != req->macid/if (macid != req->macid/'
mutant "counts taken for another MAC ID" $Q \
	's/if \(!req->open \|\| macid != req->macid\n\t    \|\|/if (!req->open ||/'
mutant "second counts report overwrites the first" $Q \
	's/if \(!req->open \|\| macid != req->macid\n\t    \|\| \(req->got & RTW_TXRPT_GOT_COUNTS\)\)/if (!req->open || macid != req->macid)/'
mutant "retry taken with no request open" $Q \
	's/if \(!req->open \|\| \(req->got & RTW_TXRPT_GOT_RETRY\)\)/if (req->got & RTW_TXRPT_GOT_RETRY)/'
mutant "second retry report overwrites the first" $Q \
	's/if \(!req->open \|\| \(req->got & RTW_TXRPT_GOT_RETRY\)\)/if (!req->open)/'
mutant "counts alone complete the request" $Q \
	's/req->got \|= RTW_TXRPT_GOT_COUNTS;\n\n\treturn req->got == RTW_TXRPT_GOT_ALL;/req->got |= RTW_TXRPT_GOT_COUNTS;\n\n\treturn true;/'
mutant "retry alone completes the request" $Q \
	's/req->got \|= RTW_TXRPT_GOT_RETRY;\n\n\treturn req->got == RTW_TXRPT_GOT_ALL;/req->got |= RTW_TXRPT_GOT_RETRY;\n\n\treturn true;/'
mutant "request never completes" $Q \
	's/return req->got == RTW_TXRPT_GOT_ALL;/return false;/g'
mutant "close leaves the request open" $Q \
	's/\treq->open = 0;\n\treq->got = 0;\n/\treq->got = 0;\n/'
mutant "close reports counts that did not come" $Q \
	's/res->ok = \(got & RTW_TXRPT_GOT_COUNTS\) \? req->ok : 0;/res->ok = req->ok;/'
mutant "close reports a retry count that did not come" $Q \
	's/res->retry = \(got & RTW_TXRPT_GOT_RETRY\) \? req->retry : 0;/res->retry = req->retry;/'
mutant "open keeps the last request's reports" $Q \
	's/\treq->macid = macid;\n\treq->got = 0;\n/\treq->macid = macid;\n/'
mutant "open does not open" $Q \
	's/\treq->retry = 0;\n\treq->open = 1;\n/\treq->retry = 0;\n/'
mutant "unsent request keeps the retry report that came" $Q \
	's/\tif \(!sent\)\n\t\tgot &= RTW_TXRPT_GOT_COUNTS;\n//'
mutant "unsent request drops the counts that came" $Q \
	's/\t\tgot &= RTW_TXRPT_GOT_COUNTS;\n/\t\tgot = 0;\n/'
mutant "late counts report dropped" $Q \
	's/\t\t\treq->late_have = 1;\n//'
mutant "late counts report kept though none is waited for" $Q \
	's/if \(req->late_wait && !req->late_have/if (!req->late_have/'
mutant "second late counts report overwrites the first" $Q \
	's/if \(req->late_wait && !req->late_have\n\t\t    && macid/if (req->late_wait\n\t\t    \&\& macid/'
mutant "late counts report of another MAC ID kept" $Q \
	's/ && !req->late_have\n\t\t    && macid == req->late_macid\)/ \&\& !req->late_have)/'
mutant "unsent request waits for a late report" $Q \
	's/if \(sent && !\(got & RTW_TXRPT_GOT_COUNTS\) && !req->late_have\)/if (!(got \& RTW_TXRPT_GOT_COUNTS) \&\& !req->late_have)/'
mutant "request that got its counts waits for a late report" $Q \
	's/if \(sent && !\(got & RTW_TXRPT_GOT_COUNTS\) && !req->late_have\)/if (sent \&\& !req->late_have)/'
mutant "a new wait renames a kept late report" $Q \
	's/if \(sent && !\(got & RTW_TXRPT_GOT_COUNTS\) && !req->late_have\)/if (sent \&\& !(got \& RTW_TXRPT_GOT_COUNTS))/'
mutant "late report taken though none came" $Q \
	's/\tif \(!req->late_have\)\n\t\treturn false;\n//'
mutant "late report taken twice" $Q \
	's/\treq->late_have = 0;\n\treq->late_wait = 0;\n/\treq->late_wait = 0;\n/'
mutant "late report still waited for after it was taken" $Q \
	's/\treq->late_have = 0;\n\treq->late_wait = 0;\n/\treq->late_have = 0;\n/'
mutant "late report carries a retry count" $Q \
	's/\tres->retry = 0;\n\treq->late_have = 0;/\treq->late_have = 0;/'

# when a station is asked
mutant "station asked without the one-second gap" $Q \
	's/gap = RTW_TXRPT_MIN_GAP_MS;/gap = 0;/'
mutant "one-second gap is not one second" $Q \
	's/#define RTW_TXRPT_MIN_GAP_MS\t1000\n/#define RTW_TXRPT_MIN_GAP_MS\t999\n/'
mutant "no backoff after a request given up" $Q \
	's/\tif \(gave_up\)\n\t\tgap = RTW_TXRPT_BACKOFF_MS;\n\telse\n\t\tgap = /\tgap = /'
mutant "backoff is not five seconds" $Q \
	's/#define RTW_TXRPT_BACKOFF_MS\t5000\n/#define RTW_TXRPT_BACKOFF_MS\t1000\n/'
mutant "gap comparison inverted" $Q \
	's/return since_ask_ms >= gap;/return since_ask_ms < gap;/'
mutant "asked one millisecond late" $Q \
	's/return since_ask_ms >= gap;/return since_ask_ms > gap;/'
mutant "station never asked before waits for a gap" $Q \
	's/\tif \(!asked\)\n\t\treturn true;\n//'
mutant "settle time ignored" $Q \
	's/\tif \(settling && since_settle_ms < RTW_TXRPT_SETTLE_MS\)\n\t\treturn false;\n//'
mutant "settle time never ends" $Q \
	's/if \(settling && since_settle_ms < RTW_TXRPT_SETTLE_MS\)/if (settling)/'
mutant "settle time applies though nothing settles" $Q \
	's/if \(settling && since_settle_ms < RTW_TXRPT_SETTLE_MS\)/if (since_settle_ms < RTW_TXRPT_SETTLE_MS)/'
mutant "request not sent is waited for" $Q \
	's/return sent \? RTW_TXRPT_WAIT_MS : 0;/return RTW_TXRPT_WAIT_MS;/'
mutant "request sent is not waited for" $Q \
	's/return sent \? RTW_TXRPT_WAIT_MS : 0;/return 0;/'

# what follows from a closed request
mutant "request not sent counted as a timeout" $Q \
	's/\tif \(sent\) \{\n\t\tout \|= RTW_TXRPT_O_TIMEOUT;/\tout |= RTW_TXRPT_O_TIMEOUT;\n\tif (sent) {/'
mutant "timeout not counted" $Q \
	's/\t\tout \|= RTW_TXRPT_O_TIMEOUT;\n//'
mutant "complete request treated as given up" $Q \
	's/\tif \(got == RTW_TXRPT_GOT_ALL\)\n\t\treturn 0;\n\n\tout = /\tout = /'
mutant "failed hand-over not backed off" $Q \
	's/\tout = RTW_TXRPT_O_BACKOFF;/\tout = sent ? RTW_TXRPT_O_BACKOFF : 0;/'
mutant "no settle time after a missing retry report" $Q \
	's/\t\tif \(!\(got & RTW_TXRPT_GOT_RETRY\)\)\n\t\t\tout \|= RTW_TXRPT_O_SETTLE;\n//'
mutant "settle time after every timeout" $Q \
	's/\t\tif \(!\(got & RTW_TXRPT_GOT_RETRY\)\)\n\t\t\tout \|= RTW_TXRPT_O_SETTLE;/\t\tout |= RTW_TXRPT_O_SETTLE;/'

# the station re-check and the valid totals
mutant "answer added to an entry the address no longer leads to" $Q \
	's/return same_entry && macid_asked == macid_now/return macid_asked == macid_now/'
mutant "answer added though the MAC ID changed" $Q \
	's/return same_entry && macid_asked == macid_now\n\t       && epoch_asked/return same_entry\n\t       \&\& epoch_asked/'
mutant "answer added though the statistics started again" $Q \
	's/ && macid_asked == macid_now\n\t       && epoch_asked == epoch_now;/ \&\& macid_asked == macid_now;/'
mutant "retry total valid once the counts came" $Q \
	's/return valid \| \(got & RTW_TXRPT_GOT_ALL\);/return valid | (got ? RTW_TXRPT_GOT_ALL : 0);/'
mutant "valid totals forgotten" $Q \
	's/return valid \| \(got & RTW_TXRPT_GOT_ALL\);/return got \& RTW_TXRPT_GOT_ALL;/'

# the driver's own round
mutant "station that moved no frame is asked" $Q \
	's/return tx_pkts - tx_pkts_asked >= limit;/return true;/'
mutant "station is asked for any frame, whatever the limit" $Q \
	's/return tx_pkts - tx_pkts_asked >= limit;/return tx_pkts != tx_pkts_asked;/'
mutant "station at its limit is not asked yet" $Q \
	's/return tx_pkts - tx_pkts_asked >= limit;/return tx_pkts - tx_pkts_asked > limit;/'
mutant "frame count compared in its low half only" $Q \
	's/return tx_pkts - tx_pkts_asked >= limit;/return (u32)tx_pkts - (u32)tx_pkts_asked >= limit;/'
mutant "statistics that started again are not asked" $Q \
	's/return tx_pkts - tx_pkts_asked >= limit;/return tx_pkts >= tx_pkts_asked \&\& tx_pkts - tx_pkts_asked >= limit;/'
mutant "the limit ignores retransmissions" $Q \
	's/\tlimit = RTW_TXRPT_POLL_ROOM \* frames \/ \(2 \* retry\);\n/\tlimit = RTW_TXRPT_POLL_FRAMES;\n/'
mutant "the limit assumes the retry rate stays" $Q \
	's/frames \/ \(2 \* retry\);/frames \/ retry;/'
mutant "the limit's product overflows for counts past 16 bits" $Q \
	's/\tif \(frames > 2 \* 65535\)\n\t\tframes = 2 \* 65535;\n//'
mutant "the limit can be 0" $Q \
	's/\tif \(limit < 1\)\n\t\tlimit = 1;\n//'
mutant "the limit can pass the full one" $Q \
	's/\tif \(limit > RTW_TXRPT_POLL_FRAMES\)\n\t\tlimit = RTW_TXRPT_POLL_FRAMES;\n//'
mutant "the full limit leaves no room for a period on air" $Q \
	's/#define RTW_TXRPT_POLL_FRAMES\t16384/#define RTW_TXRPT_POLL_FRAMES\t19100/'
mutant "the air's bound for a period is understated" $Q \
	's/#define RTW_TXRPT_POLL_AIR\t46512/#define RTW_TXRPT_POLL_AIR\t40000/'
mutant "round held to the reader's gap" $Q \
	's/\tif \(poll\)\n\t\treturn since_ask_ms >= \(dead \? RTW_TXRPT_BACKOFF_MS : 0\);\n//'
mutant "round does not back off from a silent firmware" $Q \
	's/return since_ask_ms >= \(dead \? RTW_TXRPT_BACKOFF_MS : 0\);/return true;/'
mutant "round backs off after a request that brought one report" $Q \
	's/return since_ask_ms >= \(dead \? RTW_TXRPT_BACKOFF_MS : 0\);/return since_ask_ms >= (gave_up ? RTW_TXRPT_BACKOFF_MS : 0);/'
mutant "request that brought one report shows no sign of the firmware" $Q \
	's/\tif \(!sent \|\| !got\)\n\t\tout \|= RTW_TXRPT_O_DEAD;/\tif (!sent || got != RTW_TXRPT_GOT_ALL)\n\t\tout |= RTW_TXRPT_O_DEAD;/'
mutant "silent firmware not noticed" $Q \
	's/\tif \(!sent \|\| !got\)\n\t\tout \|= RTW_TXRPT_O_DEAD;\n//'
mutant "failed hand-over taken for a sign of the firmware" $Q \
	's/\tif \(!sent \|\| !got\)\n/\tif (!got)\n/'
mutant "poll period too long for a 16-bit count" $Q \
	's/#define RTW_TXRPT_POLL_MS\t100\n/#define RTW_TXRPT_POLL_MS\t150\n/'
mutant "round time not taken off the pause" $Q \
	's/return RTW_TXRPT_POLL_MS - round_ms;/return RTW_TXRPT_POLL_MS;/'
mutant "no minimum pause between rounds" $Q \
	's/\tif \(round_ms >= RTW_TXRPT_POLL_MS - RTW_TXRPT_POLL_MIN_MS\)\n\t\treturn RTW_TXRPT_POLL_MIN_MS;\n\n//'
mutant "reader waits for the lock for a station it may not ask" $Q \
	's/\treturn can_ask && may;/\treturn can_ask;/'
mutant "reader waits for the lock where nothing can be asked" $Q \
	's/\treturn can_ask && may;/\treturn may;/'
mutant "reader always waits for the lock" $Q \
	's/\treturn can_ask && may;/\treturn true;/'
mutant "reader never waits for the lock, not even to ask" $Q \
	's/\treturn can_ask && may;/\treturn false;/'

C=rtw_chain_signal.h
mutant "CCK frame reported per chain" $C \
	's/\tif \(rate <= RTW_CHAIN_RATE_CCK_LAST\)\n\t\treturn 0;\n//'
mutant "11M counted as OFDM" $C \
	's/rate <= RTW_CHAIN_RATE_CCK_LAST/rate < RTW_CHAIN_RATE_CCK_LAST/'
mutant "6M counted as CCK" $C \
	's/#define RTW_CHAIN_RATE_CCK_LAST\t0x03/#define RTW_CHAIN_RATE_CCK_LAST\t0x04/'
mutant "path that is off reported" $C \
	's/if \(!\(rx_paths & \(1u << i\)\)\n\t\t    \|\| pwr/if (pwr/'
mutant "bottom of the scale reported" $C \
	's/pwr\[i\] <= RTW_CHAIN_SIGNAL_MIN \|\| //'
mutant "-110 reported" $C \
	's/pwr\[i\] <= RTW_CHAIN_SIGNAL_MIN/pwr[i] < RTW_CHAIN_SIGNAL_MIN/'
mutant "0 dBm and above reported" $C \
	's/ \|\| pwr\[i\] >= 0\)/)/'
mutant "-1 dBm refused" $C \
	's/pwr\[i\] >= 0/pwr[i] >= -1/'
mutant "value not stored" $C \
	's/\t\tout\[i\] = pwr\[i\];\n//'
mutant "three paths only" $C \
	's/#define RTW_CHAIN_SIGNAL_NUM\t4/#define RTW_CHAIN_SIGNAL_NUM\t3/'

Z=rtw_zero_keep.h
mutant "a member of no size, listed after one at its offset, zeroes backwards from that one's end" $Z \
	's/\t\tif \(off > pos\)\n\t\t\tmemset/\t\t\tmemset/'
mutant "an entry that ends before the walk's place moves the walk back, into a kept member" $Z \
	's/\t\tif \(off \+ len > pos\)\n\t\t\tpos = off \+ len;/\t\t\tpos = off + len;/'
mutant "the list is walked in the order it was written" $Z \
	's/j > 0 && keep\[j - 1\]\.off > keep\[j\]\.off/j > 0 \&\& 0/'
mutant "an entry that starts past the end is zeroed up to" $Z \
	's/off = keep\[i\]\.off < size \? keep\[i\]\.off : size;/off = keep[i].off;/'
mutant "an entry that runs past the end takes the walk past it" $Z \
	's/len = keep\[i\]\.len < size - off \? keep\[i\]\.len : size - off;/len = keep[i].len;/'
mutant "the bytes after the last kept member stay as they were" $Z \
	's/\tmemset\(base \+ pos, 0, size - pos\);\n//'
mutant "the gap before a kept member stays as it was" $Z \
	's/\t\t\tmemset\(base \+ pos, 0, off - pos\);/\t\t\t;/'

S=rtw_sta_session.h
mutant "re-association in place does not move the session" $S \
	's/return \(s & 1\) \? s \+ 2 : s \+ 1;/return s | 1;/'
mutant "re-association in place leaves the entry free" $S \
	's/return \(s & 1\) \? s \+ 2 : s \+ 1;/return s + 1;/'
mutant "a free entry given back becomes a station's" $S \
	's/return \(s & 1\) \? s \+ 1 : s;/return s + 1;/'
mutant "an entry given back keeps its session" $S \
	's/return \(s & 1\) \? s \+ 1 : s;/return s;/'
mutant "a record from a free entry counts" $S \
	's/return now == then && rtw_sta_session_live\(then\);/return now == then;/'
mutant "a removal whose command was not made is not done, the association over or not" $S \
	's/return made \|\| !there;/return made;/'
mutant "a removal whose command was not made is done, the association standing or not" $S \
	's/return made \|\| !there;/return 1;/'
mutant "a removal is done only once its association is over" $S \
	's/return made \|\| !there;/return !there;/'
mutant "any live session is the same" $S \
	's/return now == then && rtw_sta_session_live\(then\);/return rtw_sta_session_live(then) \&\& rtw_sta_session_live(now);/'

B=rtw_rx_bar.h
mutant "a request moves the window of a TID without a session" $B \
	's/if \(!enabled \|\| win_start > 0xfff\)/if (win_start > 0xfff)/'
mutant "a request places a window no frame has placed" $B \
	's/if \(!enabled \|\| win_start > 0xfff\)/if (!enabled)/'
mutant "a request for the window start counts as a move" $B \
	's/return ahead != 0 && ahead < 0x800;/return ahead < 0x800;/'
mutant "half the sequence space ahead moves the window" $B \
	's/ahead < 0x800;/ahead <= 0x800;/'
mutant "a number behind the start moves the window" $B \
	's/return ahead != 0 && ahead < 0x800;/return ahead != 0;/'
mutant "the distance is not taken modulo 4096" $B \
	's/ahead = \(u16\)\(ssn - win_start\) & 0xfff;/ahead = (u16)(ssn - win_start);/'

mutant "a request moves the window as far as it names" $B \
	's/return \(a > r && a < 0x800\) \? \(u16\)\(win_start \+ r\) & 0xfff : ssn;/return ssn;/'
mutant "a request is held one short of the reach" $B \
	's/return \(a > r && a < 0x800\) \? \(u16\)\(win_start \+ r\) & 0xfff : ssn;/return (a >= r \&\& a < 0x800) ? (u16)(win_start + r - 1) \& 0xfff : ssn;/'
mutant "a request behind the start is moved up to the reach" $B \
	's/return \(a > r && a < 0x800\) \?/return (a > r) ?/'
mutant "no frame yet lets a request move the window anywhere" $B \
	's/(\tif \(win_start > 0xfff\)\n\t\treturn ssn;\n\tr = reach > 0xfff \?) 0 :/$1 0x7ff :/'
mutant "a frame lowers the reach" $B \
	's/\tif \(a > r && a < 0x800\)\n\t\tr = a;/\tr = a;/'
mutant "a frame does not raise the reach" $B \
	's/\tif \(a > r && a < 0x800\)\n\t\tr = a;\n//'
mutant "the reach is the frame'\''s own number, not the one after it" $B \
	's/u16 a = \(u16\)\(seq \+ 1 - win_start\) & 0xfff;/u16 a = (u16)(seq - win_start) \& 0xfff;/'
mutant "a reach the start has passed still counts" $B \
	's/(u16 a = \(u16\)\(seq \+ 1 - win_start\) & 0xfff;\n\n)\tif \(r >= 0x800\)\n\t\tr = 0;\n/$1/'

F=rtw_sta_flags.h
mutant "station flags: a role nothing models reports flags" $F \
	's/if \(in->ap_role \|\| in->sta_linked\) \{/if (1) {/'
mutant "station flags: the station role reports nothing" $F \
	's/if \(in->ap_role \|\| in->sta_linked\) \{/if (in->ap_role) {/'
mutant "station flags: short preamble in the station role's mask" $F \
	's/\t\tif \(in->ap_role\)\n\t\t\tm \|= 1u << RTW_STA_FLAG_SHORT_PREAMBLE;/\t\tm |= 1u << RTW_STA_FLAG_SHORT_PREAMBLE;/'
mutant "station flags: authorized with the port blocked" $F \
	's/\t\t\tif \(!in->port_blocked\)\n\t\t\t\ts \|= 1u << RTW_STA_FLAG_AUTHORIZED;/\t\t\ts |= 1u << RTW_STA_FLAG_AUTHORIZED;/'
mutant "station flags: authorized before the association" $F \
	's/(\} else if \(in->ap_role && in->authenticated\) \{\n\t\t\ts \|= 1u << RTW_STA_FLAG_AUTHENTICATED;)/$1\n\t\t\tif (!in->port_blocked)\n\t\t\t\ts |= 1u << RTW_STA_FLAG_AUTHORIZED;/'
mutant "station flags: an authenticated client not reported as such" $F \
	's/\} else if \(in->ap_role && in->authenticated\) \{\n\t\t\ts \|= 1u << RTW_STA_FLAG_AUTHENTICATED;\n\t\t\}/}/'
mutant "station flags: authenticated in the station role from the AP role's input" $F \
	's/\} else if \(in->ap_role && in->authenticated\) \{/} else if (in->authenticated) {/'
mutant "station flags: WME before the association" $F \
	's/\t\t\tif \(in->wme\)\n\t\t\t\ts \|= 1u << RTW_STA_FLAG_WME;\n//; s/(\t\}\n\t\*mask = m;)/\t\tif (in->wme)\n\t\t\ts |= 1u << RTW_STA_FLAG_WME;\n$1/'
mutant "station flags: MFP not reported" $F \
	's/\t\t\tif \(in->mfp\)\n\t\t\t\ts \|= 1u << RTW_STA_FLAG_MFP;\n//'
mutant "station flags: short preamble set in the station role" $F \
	's/if \(in->ap_role && in->short_preamble\)/if (in->short_preamble)/'
mutant "station flags: associated not set" $F \
	's/s \|= \(1u << RTW_STA_FLAG_ASSOCIATED\)\n\t\t\t     \| /s |= /'
mutant "station flags: the mask without WME" $F \
	's/\(1u << RTW_STA_FLAG_AUTHORIZED\) \| \(1u << RTW_STA_FLAG_WME\)/(1u << RTW_STA_FLAG_AUTHORIZED)/'
mutant "port after: a request without AUTHORIZED changes the port" $F \
	's/\tif \(!\(mask & \(1u << RTW_STA_FLAG_AUTHORIZED\)\)\)\n\t\treturn blocked;\n//'
mutant "port after: a clear leaves the port open" $F \
	's/\tif \(!\(set & \(1u << RTW_STA_FLAG_AUTHORIZED\)\) \|\| stopping\)\n\t\treturn true;/\tif (stopping)\n\t\treturn true;/'
mutant "port after: a set opens without the key install'\''s rule" $F \
	's/\treturn blocked && key_rule_blocked;/\treturn false;/'
mutant "port after: a set closes an open port" $F \
	's/\treturn blocked && key_rule_blocked;/\treturn key_rule_blocked;/'
mutant "port after: an AP that stops opens a port" $F \
	's/ \|\| stopping\)\n\t\treturn true;/)\n\t\treturn true;/'

N=rtw_sta_nss.h
mutant "streams: no floor, a peer of no stream gets none" $N \
	's/return nss < 1 \? 1 : nss;/return nss;/'
mutant "streams: the floor lets no stream through" $N \
	's/return nss < 1 \?/return nss < 0 ?/'
mutant "streams: the floor raises one stream to two" $N \
	's/return nss < 1 \? 1 : nss;/return nss < 2 ? 2 : nss;/'
mutant "MIMO type: a pair without one keeps the entry's old type" $N \
	's/\telse \{\n\t\ts8 n = .*?\n\t\treturn false;\n\t\}/\telse\n\t\treturn false;/s'
mutant "MIMO type: a pair without one is 1T2R at one stream" $N \
	's/(\t\telse\n\t\t\t\*type = )RF_1T1R;/$1RF_1T2R;/'
mutant "MIMO type: a pair without one says it has one" $N \
	's/(\t\t\t\*type = RF_1T1R;\n\t\t)return false;/$1return true;/'
mutant "MIMO type: a pair without one is 1T1R again" $N \
	's/\t\ts8 n = tx_nss < rx_nss \? tx_nss : rx_nss;/\t\ts8 n = 1;/'
mutant "MIMO type: a pair without one takes its larger side" $N \
	's/s8 n = tx_nss < rx_nss \? tx_nss : rx_nss;/s8 n = tx_nss > rx_nss ? tx_nss : rx_nss;/'
mutant "MIMO type: a pair without one takes its transmit side" $N \
	's/s8 n = tx_nss < rx_nss \? tx_nss : rx_nss;/s8 n = tx_nss;/'
mutant "MIMO type: a pair without one past four streams is 1T1R" $N \
	's/if \(n >= 4\)/if (n == 4)/'
mutant "MIMO type: a pair without one at three streams is 2T2R" $N \
	's/(n == 3\)\n\t\t\t\*type = )RF_3T3R;/$1RF_2T2R;/'
mutant "MIMO type: one stream each way falls back" $N \
	's/\tif \(tx_nss == 1 && rx_nss == 1\)\n\t\t\*type = RF_1T1R;\n\telse if/\tif/'
mutant "MIMO type: 2T3R taken as 2T4R" $N \
	's/(rx_nss == 3\)\n\t\t\*type = )RF_2T3R;/$1RF_2T4R;/'
mutant "MIMO type: 3T4R falls back" $N \
	's/\telse if \(tx_nss == 3 && rx_nss == 4\)\n\t\t\*type = RF_3T4R;\n//'
mutant "MIMO type: four transmit streams are 4T4R whatever the receive side" $N \
	's/tx_nss == 4 && rx_nss == 4/tx_nss == 4/'

R=rtw_tx_rate_info.h
mutant "RX rate: an entry no frame was kept for reports CCK 1M" $R \
	's/return \(u16\)\(\(\(bw \+ 1\) << 8\) \| rate\);/return (u16)((bw << 8) | rate);/;s/u8 bw = \(u8\)\(\(w >> 8\) - 1\);/u8 bw = (u8)(w >> 8);/'
mutant "RX rate: the width is read one too wide" $R \
	's/u8 bw = \(u8\)\(\(w >> 8\) - 1\);/u8 bw = (u8)(w >> 8);/'
mutant "RX rate: a width that is not known decodes" $R \
	's/if \(code > RTW_TXR_CODE_LAST \|\| bw > RTW_TXR_BW_80_80\)\n\t\treturn false;\n\treturn rtw_tx_rate_decode\(code, bw, bw, out\);/if (code > RTW_TXR_CODE_LAST)\n\t\treturn false;\n\treturn rtw_tx_rate_decode(code, bw, bw, out);/'
mutant "RX rate: bit 7 of the rate is taken into the code" $R \
	's/u8 code = w & RTW_TXR_CODE_MASK;/u8 code = w \& 0xff;/'
mutant "RX rate: the kept word loses the rate" $R \
	's/return \(u16\)\(\(\(bw \+ 1\) << 8\) \| rate\);/return (u16)((bw + 1) << 8);/'

mv_summary
