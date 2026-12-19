#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when ethtool -S stops coming from the one table, or when the table
# leaves the form tools read it in (main.c tests the table's own rules):
#   1. include/rtw_ethtool_stats.h holds nothing but comments, the
#      preprocessor lines it is made with, and rows: a row is one line that
#      ends in its comment; the options a row depends on are plain
#      "#ifdef CONFIG_..." lines around it, with no #if, #elif or #else;
#      every word the table defines for a column is used by a row; the three
#      counts of the gain control's period say their period;
#   2. os_dep/linux/os_intfs.c expands the table four times (the places, the
#      check of the rows, the strings, the read) and writes no string and no
#      value of its own beside them;
#   3. include/rtw_recv.h expands it three times (struct rtw_rx_urb_stats, and
#      enum rtw_rx_drop_reason twice) and writes no counter field and no
#      reason of its own beside them; it says once, outside any condition,
#      behind the two options it decides and ahead of the first expansion,
#      that the options are decided, which the table asks for;
#   4. the scope of a reason is where the source counts it: primary for a
#      reason the walk of a USB transfer counts
#      (hal/rtl8814a/usb/usb_ops_linux.c) and for a reason of a firmware
#      report (C2H_...), which are counted before a packet has an interface;
#      interface for every other.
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
	tab=$root/include/rtw_ethtool_stats.h
	intfs=$root/os_dep/linux/os_intfs.c
	recv=$root/include/rtw_recv.h
	walk=$root/hal/rtl8814a/usb/usb_ops_linux.c

	# 1. the table, line by line
	awk '
	function fail(msg) { printf "rtw_ethtool_stats.h:%d: %s\n", NR, msg; err = 1 }
	incomment { if ($0 ~ /\*\/[ \t]*$/) incomment = 0; next }
	/^[ \t]*$/ { next }
	/^\/\*/ { if ($0 !~ /\*\/[ \t]*$/) incomment = 1; next }
	/^#ifdef CONFIG_[A-Z0-9_]+$/ { depth++; kind[depth] = "option"; next }
	/^#ifndef RTW_RECV_STAT_OPTIONS_DECIDED$/ || /^#ifndef RTW_STAT_RX_(DROP|SKIP|URB)$/ || /^#ifndef RTW_STAT_SIGNED$/ { depth++; kind[depth] = "own"; own++; next }
	/^#endif$/ {
		if (depth < 1) fail("#endif without its #ifdef")
		else { if (kind[depth] == "own") own--; depth-- }
		next
	}
	/^#error ".*"$/ { if (!own) fail("#error outside the lines the table is made with"); next }
	/^#define RTW_STAT_(KIND|SCOPE|UNIT|DOMAIN)_[A-Za-z]+ 1$/ {
		if (depth) fail("a word defined under a condition")
		w = $2; sub(/^RTW_STAT_/, "", w); word[w] = NR
		next
	}
	/^#define RTW_STAT_RX_(DROP|SKIP|URB)\([a-z, ]+\) RTW_STAT\(.+\)$/ || /^#define RTW_STAT_SIGNED\([a-z, ]+\) RTW_STAT\(.+\)$/ { if (!own) fail("a row kind defined outside its #ifndef"); next }
	/^#undef RTW_STAT(_RX_(DROP|SKIP|URB)|_SIGNED)?$/ { if (depth) fail("#undef under a condition"); next }
	/^#/ { fail("a preprocessor line the table is not made with (no #if, #elif, #else or #include here)"); next }
	/^RTW_STAT(_RX_(DROP|SKIP|URB)|_SIGNED)?\(/ {
		rows++
		if (own) fail("a row inside the lines the table is made with")
		if ($0 !~ /\)\t\/\* [^ ].* \*\/$/ || $0 ~ /\*\/.*\/\*/)
			fail("a row is one line: the row, a tab, and its comment")
		else if ($0 ~ /^RTW_STAT(_SIGNED)?\(/ && $0 !~ /^RTW_STAT(_SIGNED)?\([a-z0-9_]+, [a-z]+, [a-z]+, [A-Za-z]+, [a-z]+, [^ ].*\)\t/)
			fail("RTW_STAT(name, kind, scope, unit, domain, value) or RTW_STAT_SIGNED(name, kind, scope, unit, domain, value)")
		else if ($0 ~ /^RTW_STAT_RX_(DROP|SKIP)\(/ && $0 !~ /^RTW_STAT_RX_(DROP|SKIP)\([A-Z0-9_]+, [a-z0-9_]+, [a-z]+, [A-Za-z]+, [a-z]+\)\t/)
			fail("RTW_STAT_RX_DROP(ID, name, scope, unit, domain) or RTW_STAT_RX_SKIP(ID, name, scope, unit, domain)")
		else if ($0 ~ /^RTW_STAT_RX_URB\(/ && $0 !~ /^RTW_STAT_RX_URB\([a-z0-9_]+, [A-Za-z]+, [a-z]+\)\t/)
			fail("RTW_STAT_RX_URB(name, unit, domain)")
		else {
			# the words this row uses, by column
			s = $0; sub(/\)\t\/\*.*$/, "", s); form = s; sub(/\(.*$/, "", form); sub(/^[A-Z_]+\(/, "", s)
			split(s, c, ", ")
			if (form == "RTW_STAT" || form == "RTW_STAT_SIGNED") {
				used["KIND_" c[2]] = 1; used["SCOPE_" c[3]] = 1; used["UNIT_" c[4]] = 1; used["DOMAIN_" c[5]] = 1
				if (c[1] ~ /^dig_(fa|cca|bcn)$/ && $0 !~ /\/\* .* per 2 s[:,; ].* \*\/$/)
					fail("a count of a period of the gain control says its period: per 2 s")
			} else if (form == "RTW_STAT_RX_URB") {
				used["KIND_counter"] = 1; used["SCOPE_device"] = 1; used["UNIT_" c[2]] = 1; used["DOMAIN_" c[3]] = 1
			} else {
				used["KIND_counter"] = 1; used["SCOPE_" c[3]] = 1; used["UNIT_" c[4]] = 1; used["DOMAIN_" c[5]] = 1
			}
		}
		next
	}
	{ fail("not a comment, a row or a preprocessor line of the table") }
	END {
		if (depth) { printf "rtw_ethtool_stats.h: #ifdef without its #endif\n"; err = 1 }
		if (!rows) { printf "rtw_ethtool_stats.h: no rows\n"; err = 1 }
		for (w in word)
			if (!(w in used)) {
				printf "rtw_ethtool_stats.h:%d: the word %s is defined and no row uses it\n", word[w], w
				err = 1
			}
		exit err
	}' "$tab" || bad=1

	# 2. os_intfs.c: four expansions, nothing by hand
	n=$(awk '/^#include <rtw_ethtool_stats\.h>$/ { n++ } END { print n + 0 }' "$intfs")
	[ "$n" = 4 ] || {
		echo "os_intfs.c: the table must be expanded four times: the places, the check of the rows, the strings, the read ($n)"
		bad=1
	}
	awk '/^static const char rtw_ethtool_stat_names\[\]\[ETH_GSTRING_LEN\] = \{$/ { p = 1; s = NR; next }
	     p && /^\};$/ { e = NR; exit }
	     p && /^#define RTW_STAT\(name, kind, scope, unit, domain, value\) \[RTW_ETHTOOL_STAT_##name\] = #name,$/ { d = NR; next }
	     p && /^#include <rtw_ethtool_stats\.h>$/ { i = NR; next }
	     p { x++ }
	     END { exit !(s && d == s + 1 && i == d + 1 && e == i + 1 && !x) }' "$intfs" || {
		echo "os_intfs.c: rtw_ethtool_stat_names[] must hold the names of the table, each at its place, and nothing else"
		bad=1
	}
	awk '/^static void rtw_ethtool_get_stats\(/ { p = 1; next }
	     p && /^#define RTW_STAT\(name, kind, scope, unit, domain, value\) data\[RTW_ETHTOOL_STAT_##name\] = \(value\);$/ { d = NR; next }
	     p && d && NR == d + 1 && /^#include <rtw_ethtool_stats\.h>$/ { i = NR; next }
	     p && /data *\[|\*data|data *\+/ { x++ }
	     p && /BUILD_BUG_ON\(ARRAY_SIZE\(rtw_ethtool_stat_names\) != RTW_ETHTOOL_STAT_NUM\);/ { b = NR }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(d && i == d + 1 && e == i + 1 && b && b < d && !x) }' "$intfs" || {
		echo "os_intfs.c: rtw_ethtool_get_stats() must assign each value by its row at its place, last, and no value of its own; and check the strings against the rows"
		bad=1
	}
	awk '/^static int rtw_ethtool_get_sset_count\(/ { p = 1 }
	     p && /^\treturn sset == ETH_SS_STATS \? RTW_ETHTOOL_STAT_NUM : -EOPNOTSUPP;$/ { r = NR }
	     p && /^\}/ { exit }
	     END { exit !r }' "$intfs" || {
		echo "os_intfs.c: rtw_ethtool_get_sset_count() must give the number of rows"
		bad=1
	}

	# 3. rtw_recv.h: three expansions, nothing by hand
	n=$(awk '/^#include <rtw_ethtool_stats\.h>$/ { n++ } END { print n + 0 }' "$recv")
	[ "$n" = 3 ] || {
		echo "rtw_recv.h: the table must be expanded three times: the URB counters, the drop reasons, the skip reasons ($n)"
		bad=1
	}
	awk '/^struct rtw_rx_urb_stats \{$/ { p = 1; s = NR; next }
	     p && /^\};$/ { e = NR; exit }
	     p && /^#define RTW_STAT\(name, kind, scope, unit, domain, value\)$/ { a = NR; next }
	     p && /^#define RTW_STAT_RX_URB\(name, unit, domain\) ATOMIC_T name;$/ { d = NR; next }
	     p && /^#include <rtw_ethtool_stats\.h>$/ { i = NR; next }
	     p && /^\tu32 skbq_hwm;/ { h = NR; next }
	     p { x++ }
	     END { exit !(s && a == s + 1 && d == a + 1 && i == d + 1 && h == i + 1 && e == h + 1 && !x) }' "$recv" || {
		echo "rtw_recv.h: the counters of struct rtw_rx_urb_stats must be the RTW_STAT_RX_URB rows of the table, and no other"
		bad=1
	}
	awk '/^enum rtw_rx_drop_reason \{$/ { p = 1; s = NR; next }
	     p && /^\};$/ { e = NR; exit }
	     p && /^#define RTW_STAT\(name, kind, scope, unit, domain, value\)$/ { g++; next }
	     p && /^#define RTW_STAT_RX_DROP\(id, name, scope, unit, domain\) RTW_RX_DROP_##id,$/ { d = NR; next }
	     p && /^#define RTW_STAT_RX_SKIP\(id, name, scope, unit, domain\) RTW_RX_SKIP_##id,$/ { k = NR; next }
	     p && /^#include <rtw_ethtool_stats\.h>$/ { if (!i1) i1 = NR; else i2 = NR; next }
	     p && /^\tRTW_RX_DROP_NUM,/ { n = NR; next }
	     p && /^\tRTW_RX_SKIP_BASE = RTW_RX_DROP_NUM - 1,/ { b = NR; next }
	     p && /^\tRTW_RX_REASON_NUM$/ { r = NR; next }
	     p { x++ }
	     END { exit !(s && g == 2 && d == s + 2 && i1 == d + 1 && n == i1 + 1 && b == n + 1 && k == b + 2 && i2 == k + 1 && r == i2 + 1 && e == r + 1 && !x) }' "$recv" || {
		echo "rtw_recv.h: enum rtw_rx_drop_reason must be the drop reasons of the table, RTW_RX_DROP_NUM, then its skip reasons, and no other"
		bad=1
	}
	awk '/^#[ \t]*(if|ifdef|ifndef)/ { depth++ }
	     /^#[ \t]*endif/ { depth-- }
	     /^#define CONFIG_RTW_RX_URB_RECOVERY$/ { u = NR }
	     /^#define CONFIG_RTW_RX_AGG_ADAPTIVE$/ { g = NR }
	     /RTW_RECV_STAT_OPTIONS_DECIDED/ && !/^#define RTW_RECV_STAT_OPTIONS_DECIDED$/ { x++ }
	     /^#define RTW_RECV_STAT_OPTIONS_DECIDED$/ { n++; m = NR; md = depth }
	     /^#include <rtw_ethtool_stats\.h>$/ { if (!i) i = NR }
	     # depth 1 is the include guard of rtw_recv.h
	     END { exit !(n == 1 && !x && md == 1 && u && g && m > u && m > g && i && m < i) }' "$recv" || {
		echo "rtw_recv.h: RTW_RECV_STAT_OPTIONS_DECIDED must be defined once, outside any condition, behind the definitions of CONFIG_RTW_RX_URB_RECOVERY and CONFIG_RTW_RX_AGG_ADAPTIVE and ahead of the first expansion of the table"
		bad=1
	}

	# 4. the scope of a reason is where the source counts it
	awk '
	FNR == 1 { file++ }
	file == 1 {
		# the walk of a transfer: every reason it names, comments aside
		if ($0 ~ /^[ \t]*(\/\*|\*)/) next
		s = $0
		while (match(s, /RTW_RX_(DROP|SKIP)_[A-Z0-9_]+/)) {
			inwalk[substr(s, RSTART + 7, RLENGTH - 7)] = 1; nwalk++
			s = substr(s, RSTART + RLENGTH)
		}
		next
	}
	/^RTW_STAT_RX_(DROP|SKIP)\(/ {
		kind = ($0 ~ /^RTW_STAT_RX_DROP/) ? "DROP" : "SKIP"
		s = $0; sub(/^RTW_STAT_RX_(DROP|SKIP)\(/, "", s); split(s, c, ", ")
		want = ((kind "_" c[1]) in inwalk || c[1] ~ /^C2H_/) ? "primary" : "interface"
		if (c[3] != want) {
			printf "rtw_ethtool_stats.h:%d: %s_%s has the scope %s; the source counts it %s: %s\n", FNR, kind, c[1], c[3], \
				(want == "primary" ? "before a packet has an interface (the walk of a transfer, a firmware report)" : "on the interface of its packet"), want
			err = 1
		}
		seen[kind "_" c[1]] = 1; n++
	}
	END {
		if (!nwalk) { printf "usb_ops_linux.c: the walk names no reason\n"; err = 1 }
		for (r in inwalk)
			if (!(r in seen)) { printf "usb_ops_linux.c: the walk counts RTW_RX_%s, which is no row of the table\n", r; err = 1 }
		if (!n) err = 1
		exit err
	}' "$walk" "$tab" || bad=1

	# 4b. and the other way, as far as it holds: a reason of the transfer walk (usb_ops_linux.c) is
	# counted on the primary's receive state (precvpriv) only if the table says "primary", and every
	# other site counts on the receive state of an adapter. A "primary" reason is also counted later on
	# the frame's interface (no skb, an FCS error at the hand-over), so only those two are held.
	for f in "$root"/core/*.c "$root"/hal/hal_com.c "$root"/os_dep/linux/recv_linux.c "$walk"; do
		[ -f "$f" ] && echo "$f"
	done | xargs awk '{ print FILENAME "\t" FNR "\t" $0 }' |
	awk -F'\t' -v tab="$tab" '
	BEGIN {
		while ((getline l < tab) > 0)
			if (l ~ /^RTW_STAT_RX_(DROP|SKIP)\(/) {
				k = (l ~ /^RTW_STAT_RX_DROP/) ? "DROP" : "SKIP"
				s = l; sub(/^RTW_STAT_RX_(DROP|SKIP)\(/, "", s); split(s, c, ", ")
				scope[k "_" c[1]] = c[3]
			}
	}
	{
		s = $0; sub(/^[^\t]*\t[^\t]*\t/, "", s)
		if (s !~ /rtw_rx_drop\(/ || s ~ /^[ \t]*(\/\*|\*)/) next
		arg = s; sub(/^.*rtw_rx_drop\(/, "", arg); sub(/,.*$/, "", arg)
		while (match(s, /RTW_RX_(DROP|SKIP)_[A-Z0-9_]+/)) {
			r = substr(s, RSTART + 7, RLENGTH - 7)
			s = substr(s, RSTART + RLENGTH)
			n++
			if (!(r in scope)) { printf "%s:%d: %s is no row of the table\n", $1, $2, r; err = 1; continue }
			if (arg == "precvpriv" && $1 ~ /usb_ops_linux\.c$/ && scope[r] != "primary") {
				printf "%s:%d: %s is counted on the primary'"'"'s receive state, and the table says it belongs to the interface of its packet\n", $1, $2, r; err = 1
			} else if ($1 ~ /usb_ops_linux\.c$/ && arg != "precvpriv") {
				printf "%s:%d: %s is counted in the walk of a transfer on %s, not on the primary receive state (precvpriv)\n", $1, $2, r, arg; err = 1
			} else if (arg != "precvpriv" && arg !~ /^&(adapter|padapter)->recvpriv$/) {
				printf "%s:%d: %s is counted on %s, which is neither the primary'"'"'s receive state nor an adapter'"'"'s\n", $1, $2, r, arg; err = 1
			}
		}
	}
	END { if (!n) err = 1; exit err }' || bad=1

	return $bad
}

# Negative tests: each plants one defect in a scratch tree; the audit must fail.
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
	tmp=$here/audit.tmp
	fail=0 total=0
	files="include/rtw_ethtool_stats.h os_dep/linux/os_intfs.c include/rtw_recv.h hal/rtl8814a/usb/usb_ops_linux.c core/rtw_recv.c"

	fresh() {
		rm -rf "$tmp" && mkdir -p "$tmp/include" "$tmp/os_dep/linux" "$tmp/hal/rtl8814a/usb" "$tmp/core" || exit 2
		for f in $files; do
			cp "$here/../../$f" "$tmp/$f" || exit 2
		done
	}

	neg() { # neg <name> <file> <perl substitution over the whole file>
		total=$((total + 1))
		fresh
		perl -0pi -e "$3" "$tmp/$2"
		if cmp -s "$here/../../$2" "$tmp/$2"; then
			echo "STALE    $1: the pattern does not match $2"
			fail=$((fail + 1))
		elif out=$(audit "$tmp" 2>&1); then
			echo "MISSED   $1"
			fail=$((fail + 1))
		else
			echo "caught   $1"
			attrib "$1" "$(printf '%s\n' "$out" | head -1 | sed "s#$tmp#TMP#g")"
		fi
	}

	fresh
	audit "$tmp" >/dev/null 2>&1 || { echo "the audit fails on an unchanged scratch tree"; rm -rf "$tmp"; exit 2; }

	t=include/rtw_ethtool_stats.h
	neg "a row split over two lines" $t 's/^(RTW_STAT\(sta_tim_wake, counter, interface,) /$1\n\t/m'
	neg "a row whose comment is on the next line" $t 's/^(RTW_STAT\(dig_fa,[^\n]*\))\t(\/\*)/$1\n$2/m'
	neg "a row without a comment" $t 's/^(RTW_STAT\(dig_cca,[^\n]*\))\t\/\*[^\n]*\*\/$/$1/m'
	neg "a row with two comments" $t 's/^(RTW_STAT_RX_DROP\(RUNT,[^\n]*\))\t/$1\t\/\* air \*\/\t/m'
	neg "a row under #else" $t 's/^(RTW_STAT\(rx_agg_switches,[^\n]*\n)#endif$/#else\n$1#endif/m'
	neg "a row under #if" $t 's/^#ifdef CONFIG_PROC_DEBUG$/#if defined(CONFIG_PROC_DEBUG)/m'
	neg "a row under an option that is not a CONFIG_ one" $t 's/^#ifdef CONFIG_PROC_DEBUG$/#ifdef RTW_DEBUG/m'
	neg "a name with a capital letter" $t 's/^RTW_STAT\(dig_igi,/RTW_STAT(dig_IGI,/m'
	neg "a reason whose ID is not in capitals" $t 's/^RTW_STAT_RX_SKIP\(SEQ_GAP,/RTW_STAT_RX_SKIP(seq_gap,/m'
	neg "a row with five columns" $t 's/^RTW_STAT\(tx_acked, counter, interface, frames, air, tx_rpt\.ok\)/RTW_STAT(tx_acked, counter, interface, frames, tx_rpt.ok)/m'
	neg "a signed row with five columns" $t 's/^RTW_STAT_SIGNED\(cfo_khz, gauge, device, khz, air, tele\.cfo_khz\)/RTW_STAT_SIGNED(cfo_khz, gauge, device, khz, tele.cfo_khz)/m'
	neg "the default of the signed row defined outside its #ifndef" $t 's/^#ifndef RTW_STAT_SIGNED\n(#define RTW_STAT_SIGNED\([^\n]*\))\n#endif$/$1\n#endif/m'
	neg "an URB row with a value of its own" $t 's/^RTW_STAT_RX_URB\(halt, events, usb\)/RTW_STAT_RX_URB(halt, events, usb, 0)/m'
	neg "a statement between the rows" $t 's/^(RTW_STAT\(tx_failed,)/data[0] = 0;\n$1/m'
	neg "another header included from the table" $t 's/^(#ifdef CONFIG_PROC_DEBUG)$/#include <rtw_debug.h>\n$1/m'
	neg "a missing #endif" $t 's/^(RTW_STAT\(rx_physt_shift,[^\n]*\n)#endif\n/$1/m'
	neg "a word defined under an option" $t 's/^(#define RTW_STAT_UNIT_URBs 1)$/#ifdef CONFIG_PROC_DEBUG\n$1\n#endif/m'
	neg "a unit no row uses" $t 's/^(#define RTW_STAT_UNIT_URBs 1)$/$1\n#define RTW_STAT_UNIT_bytes 1/m'
	neg "a scope no row uses" $t 's/^(#define RTW_STAT_SCOPE_device 1)$/$1\n#define RTW_STAT_SCOPE_chip 1/m'
	neg "a count of a period without its period" $t 's/^(RTW_STAT\(dig_fa,[^\n]*\t\/\* false alarms) per 2 s:/$1:/m'
	neg "a reason with four columns" $t 's/^RTW_STAT_RX_DROP\(HDR_SHORT, hdr_short, interface, /RTW_STAT_RX_DROP(HDR_SHORT, hdr_short, /m'
	neg "a reason the walk counts is the interface's" $t 's/^RTW_STAT_RX_DROP\(DESC_LEN, desc_len, primary,/RTW_STAT_RX_DROP(DESC_LEN, desc_len, interface,/m'
	neg "an FCS error the walk drops is the interface's" $t 's/^RTW_STAT_RX_SKIP\(CRC_ERR, crc_err, primary,/RTW_STAT_RX_SKIP(CRC_ERR, crc_err, interface,/m'
	neg "a firmware report is an interface's" $t 's/^RTW_STAT_RX_SKIP\(C2H_QUEUE, c2h_queue, primary,/RTW_STAT_RX_SKIP(C2H_QUEUE, c2h_queue, interface,/m'
	neg "a reason counted on the frame's interface is the primary's" $t 's/^RTW_STAT_RX_DROP\(REPLAY, replay, interface,/RTW_STAT_RX_DROP(REPLAY, replay, primary,/m'
	neg "the table asks only that rtw_recv.h has started" $t 's/^#ifndef RTW_RECV_STAT_OPTIONS_DECIDED$/#ifndef _RTW_RECV_H_/m'

	w=hal/rtl8814a/usb/usb_ops_linux.c
	neg "the walk counts a reason the table gives to the interface" $w 's/(\t\t\trtw_rx_drop\(precvpriv, RTW_RX_DROP_NO_RECVFRAME\);\n)/$1\t\t\trtw_rx_drop(precvpriv, RTW_RX_DROP_HDR_SHORT);\n/'
	neg "the walk no longer counts a reason the table gives to the primary" $w 's/\t\treturn RTW_RX_DROP_DESC_RATE;/\t\treturn RTW_RX_DROP_RUNT;/'

	i=os_dep/linux/os_intfs.c
	neg "a string written by hand among the names" $i 's/(\[RTW_ETHTOOL_STAT_##name\] = #name,\n#include <rtw_ethtool_stats\.h>\n)/$1\t"rx_by_hand",\n/'
	neg "the names without their places" $i 's/\[RTW_ETHTOOL_STAT_##name\] = #name,/#name,/'
	neg "a value written by hand after the rows" $i 's/(data\[RTW_ETHTOOL_STAT_##name\] = \(value\);\n#include <rtw_ethtool_stats\.h>\n)/$1\tdata[0] = 0;\n/'
	neg "a value written by hand before the rows" $i 's/(\trtw_phydm_get_dig_stat\(self, &dig\);\n)/$1\tdata[RTW_ETHTOOL_STAT_NUM - 1] = 0;\n/'
	neg "the values by a running index" $i 's/data\[RTW_ETHTOOL_STAT_##name\] = \(value\);/*data++ = (value);/'
	neg "no check of the strings against the rows" $i 's/\tBUILD_BUG_ON\(ARRAY_SIZE\(rtw_ethtool_stat_names\) != RTW_ETHTOOL_STAT_NUM\);\n//'
	neg "the count is not the number of rows" $i 's/\? RTW_ETHTOOL_STAT_NUM : -EOPNOTSUPP/? RTW_ETHTOOL_STAT_NUM - 1 : -EOPNOTSUPP/'
	neg "the check of the rows is gone" $i 's/enum \{\n#define RTW_STAT\(name, kind, scope, unit, domain, value\) \\\n[^\n]*\n[^\n]*\n#include <rtw_ethtool_stats\.h>\n\};\n//'

	r=include/rtw_recv.h
	neg "an URB counter written by hand" $r 's/(#define RTW_STAT_RX_URB\(name, unit, domain\) ATOMIC_T name;\n#include <rtw_ethtool_stats\.h>\n)/$1\tATOMIC_T by_hand;\n/'
	neg "a drop reason written by hand" $r 's/(\tRTW_RX_DROP_NUM,)/\tRTW_RX_DROP_BY_HAND,\n$1/'
	neg "a skip reason written by hand" $r 's/(\tRTW_RX_REASON_NUM\n)/\tRTW_RX_SKIP_BY_HAND,\n$1/'
	neg "the skip reasons numbered before the drop reasons" $r 's/(#define RTW_STAT_RX_DROP\(id, name, scope, unit, domain\)) RTW_RX_DROP_##id,/$1 RTW_RX_SKIP_##id,/'
	neg "the options are called decided when rtw_recv.h starts" $r 's/\n#define RTW_RECV_STAT_OPTIONS_DECIDED\n/\n/; s/(#define _RTW_RECV_H_\n)/$1#define RTW_RECV_STAT_OPTIONS_DECIDED\n/'
	neg "the options are called decided ahead of the second one" $r 's/\n#define RTW_RECV_STAT_OPTIONS_DECIDED\n/\n/; s/(\n#include <rtw_rx_agg\.h>\n)/\n#define RTW_RECV_STAT_OPTIONS_DECIDED$1/'
	neg "the options are called decided under a condition" $r 's/^#define RTW_RECV_STAT_OPTIONS_DECIDED$/#ifdef CONFIG_USB_HCI\n#define RTW_RECV_STAT_OPTIONS_DECIDED\n#endif/m'
	neg "the options are called decided twice" $r 's/^(#define RTW_RECV_STAT_OPTIONS_DECIDED)$/$1\n#undef RTW_RECV_STAT_OPTIONS_DECIDED\n$1/m'

	neg "an interface reason counted in the walk of a transfer, on the primary's receive state" $w 's/rtw_rx_drop\(precvpriv, RTW_RX_DROP_NO_RECVFRAME\)/rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_KEY)/'
	neg "a reason of the transfer walk counted on an adapter's receive state" $w 's/rtw_rx_drop\(precvpriv, RTW_RX_DROP_NO_SKB\)/rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_NO_SKB)/'
	rm -rf "$tmp"
	echo "ethtool-stats-test audit: $((total - fail)) of $total negative tests caught"
	if [ -n "${SELFTEST_WRITE:-}" ]; then
		mv "$here/selftest.expected.new" "$here/selftest.expected"
		return 0
	fi
	[ "$fail" -eq 0 ]
}

if [ "${1:-}" = "--selftest" ]; then
	selftest
	exit $?
fi

ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
if audit "$ROOT"; then
	echo "ethtool-stats-test audit: the table is in the form tools read, and ethtool -S and the RX counters are its expansions"
else
	echo "ethtool-stats-test audit: FAILED"
	exit 1
fi
