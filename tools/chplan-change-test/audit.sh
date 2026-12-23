#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the places that carry out a change of the channel plan stop
# holding to the rules of include/rtw_chplan_rules.h (main.c tests the rules
# themselves) and of struct rf_ctl_t's chset_lock (include/drv_types.h):
#   1. rtw_regd_apply_flags() computes every channel's flags as what the
#      kernel allows of it narrowed by a copy of the channel set
#      (rtw_regd_ch_narrow(), rtw_regd_ch_rule()), and stores a word once and
#      only where it changes; nothing disables the channels first. What the
#      kernel allows is read by the notifier only (rtw_regd_kernel_read()):
#      nothing for the core's and a driver's request, and for the user's and a
#      country IE's the flags cfg80211 computed but the driver's three, which
#      come from the rule of the kernel's domain (freq_reg_info()) as
#      rtw_regd_kernel_take() and rtw_regd_kernel_ch_rule() say;
#   2. the wiphy's flags are written under RTNL only: by the notifier, by the
#      wiphy's setup, and by the work, which is the one place that takes RTNL
#      and asks rtw_regd_flags_may_follow() first. set_chplan_hdl() schedules
#      the work and writes no flag;
#   3. the work stops before wiphy_unregister() and again where the adapter's
#      RF state is torn down, and only rtw_regd_flags_stop() turns it off; it
#      fetches the wiphy under RTNL and only while it is on, and a wiphy is
#      freed only after its slot was emptied under RTNL (rtw_cfg80211_wiphy_put(),
#      also when wiphy_register() failed late);
#   4. a request that names a channel is held to the driver's own channel set
#      (remain on channel, monitor channel, a frame to send), and a BSS of ours
#      (an IBSS, an AP) beacons only where the set lets it transmit first on
#      every channel its width covers (rtw_rfctl_chset_can_beacon(), by the
#      rule of the set, rtw_chset_ch_rule());
#   5. set_chplan_locked() builds the next channel set aside and publishes it:
#      it fills nothing in place, and the count has no other writer;
#   6. a change of the plan runs whole under chplan_mutex (set_chplan_hdl()
#      over set_chplan_locked()); its caller makes it only when no command
#      thread runs, asked under chplan_mutex, which the thread takes to say
#      that it runs and that it stops; a caller that waits for the command
#      waits by rtw_cmd_wait() (tools/cmd-wait-test holds that wait), asks
#      again for a command nobody runs, and reports the change made only when
#      it was; dump_cur_chset() reads the plan under it,
#      and the other readers of its country read the word once;
#   7. every step of a scan asks rtw_scan_step() with the channel set in
#      force, the steps of an in-driver P2P scan (the operating channel of an
#      invitation, the social channels) too;
#   8. every function that names the channel set, its count or the P2P list
#      is in ./table with its class, and is what its row says; no source file
#      names them outside a function, and the headers name them in one place,
#      the definition of adapter_to_chset(); the symbols of the rows that no
#      configuration builds are defined nowhere, and no makefile of the tree
#      passes them or builds their objects, not even under a make variable.
#      The word of the set's plan (reg_plan) is among those names; the
#      function that writes it without the lock, where the plan of load time
#      is recorded, runs before registration only: the MP test mode's second
#      read of the chip info chooses a plan into the HAL data and records
#      nothing;
#   9. the choice of an AP's channel (rtw_choose_shortest_waiting_ch())
#      works on the device's own copy of the set, one choice at a time: it
#      allocates nothing, so it never answers "no channel" for want of
#      memory.
#  10. nothing stands on a channel the plan in force lacks: the handlers
#      of a monitor's channel, a join, an IBSS, a listen and a frame to send
#      check the set again before they use the channel, and their waiting
#      callers report a refusal with their own errno; set_chplan_locked()
#      ends what stands on a channel the new set lacks, and an IBSS or AP
#      whose width covers a channel where the new set does not let it
#      beacon (the width the interface has, not its primary channel alone),
#      and a station whose link's width the new set no longer has whole
#      (rtw_sta_width_in_plan(); its join takes the width the set has,
#      rtw_sta_bw_in_plan() in join_cmd_hdl())
#      (rtw_chplan_end_users(), by rtw_ch_user_after_plan()), and a monitor
#      injects only while the chip's channel is in the set (oper_ch_in_set,
#      written where the chip is tuned and by the change, under setch_mutex).
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2
table=$here/table # the negative tests point it at a changed copy

# the lines of a function's body: body <file> <regex of its first line>
body() {
	START=$2 awk '$0 ~ ENVIRON["START"] { p = 1; next } p && /^\}/ { exit } p { print }' "$1"
}

code() { # stdin with its comments cut out (a statement that starts with a dereference, "* p = x;", is code)
	awk -f "$here/../strip-comments.awk"
}

# the code of every .c and .h file under the directories given, comments cut out file by file (a
# line taken out of a block comment by grep would no longer be known for one); SKIP: a file name to leave out
scode() {
	find "$@" \( -name '*.c' -o -name '*.h' \) ${SKIP:+! -name "$SKIP"} 2>/dev/null | sort | while IFS= read -r f; do
		awk -f "$here/../strip-comments.awk" "$f"
	done
}

# the text of every makefile of the tree: the fragments the top one can include (with "all": and the top one).
# A file that cannot be read is an error, never an empty answer.
makefiles() { # makefiles <root> all|fragments
	if [ "$2" = all ]; then
		cat "$1/Makefile" || return 1
	fi
	find "$1" \( -name .git -o -path "$1/tools" \) -prune -o -name '*.mk' -print | sort > "$here/mk.tmp" || return 1
	while IFS= read -r mk; do
		cat "$mk" || return 1
	done < "$here/mk.tmp"
	rm -f "$here/mk.tmp"
}

# is the symbol (or @object) of a fence row defined by no configuration? fence_holds <root> <row...>
fence_holds() {
	root=$1 sym=$3 defines= via= mkvar=
	shift 3
	for kv in "$@"; do
		case "$kv" in
		defines=*) defines=${kv#defines=} ;;
		via=*) via=${kv#via=} ;;
		makefile=*) mkvar=${kv#makefile=} ;;
		*) echo "table: fence $sym: unknown field $kv"; return 1 ;;
		esac
	done
	case "$sym" in
	@*)
		makefiles "$root" all > "$here/mkall.tmp" || { echo "the makefiles of $root cannot be read"; rm -f "$here/mkall.tmp"; return 1; }
		n=$(grep -c -- "${sym#@}" "$here/mkall.tmp")
		rm -f "$here/mkall.tmp"
		[ "$n" = 0 ] || { echo "a makefile builds ${sym#@} ($n line(s)): its channel set readers are not under the lock"; return 1; }
		return 0 ;;
	esac
	[ -n "$defines" ] && [ -n "$mkvar" ] || { echo "table: fence $sym needs defines= and makefile="; return 1; }
	sites=$(cd "$root" && grep -rlE "^[[:space:]]*#[[:space:]]*define[[:space:]]+$sym([[:space:]]|\$)" include core hal os_dep 2>/dev/null |
		xargs awk -v SYM="$sym" -v VIA="$via" -f "$here/defsites.awk" /dev/null)
	n=$(printf '%s\n' "$sites" | grep -c .)
	[ "$n" = "$defines" ] || { echo "$sym has $n #define line(s), the table says $defines: $(printf '%s' "$sites" | tr '\n' ' ')"; return 1; }
	if printf '%s\n' "$sites" | grep -q ' bare$'; then
		echo "$sym is defined outside a conditional on ${via:-a fenced symbol}: $(printf '%s\n' "$sites" | grep ' bare$' | tr '\n' ' ')"
		return 1
	fi
	for v in $(printf '%s' "$via" | tr ',' ' '); do
		grep -Eq "^fence $v " "$table" || { echo "table: $sym is fenced via $v, which has no fence row"; return 1; }
	done
	if [ "$mkvar" = none ]; then
		makefiles "$root" all > "$here/mkall.tmp" || { echo "the makefiles of $root cannot be read"; rm -f "$here/mkall.tmp"; return 1; }
		n=$(grep -Ec -- "-D$sym([[:space:]=]|\$)|^$sym[[:space:]]*[?:+]?=" "$here/mkall.tmp")
		rm -f "$here/mkall.tmp"
		[ "$n" = 0 ] || { echo "a makefile names $sym ($n line(s)), the table says none does"; return 1; }
	else
		makefiles "$root" fragments > "$here/mkall.tmp" || { echo "the makefiles of $root cannot be read"; rm -f "$here/mkall.tmp"; return 1; }
		n=$(grep -Ec -- "-D$sym([[:space:]=]|\$)" "$here/mkall.tmp")
		rm -f "$here/mkall.tmp"
		[ "$n" = 0 ] || { echo "a makefile fragment passes -D$sym ($n line(s)), outside the switch $mkvar"; return 1; }
		grep -qx "$mkvar = n" "$root/Makefile" || { echo "the Makefile's default of $mkvar is not n: $sym would be defined"; return 1; }
		awk -v sym="$sym" -v var="$mkvar" '
			/^[ \t]*#/ { next }
			$0 ~ ("-D" sym "([ \t=]|$)") { n++; if (prev != "ifeq ($(" var "), y)") bad++ }
			{ prev = $0 }
			END { exit !(n >= 1 && !bad) }' "$root/Makefile" || {
			echo "the Makefile passes -D$sym outside \"ifeq (\$($mkvar), y)\""; return 1; }
	fi
	return 0
}

# does no switch of the Makefile build a not-built row: is its symbol, and every symbol it is fenced via, a fence
# row with makefile=none (or an object)? switchless <symbol> <depth>. A function that "make <VAR>=y" builds follows
# the rule of its class instead.
switchless() {
	[ "$2" -lt 8 ] || { echo "table: the fences of $1 go round"; return 1; }
	sl_row=$(grep -E "^fence $1( |\$)" "$table") || return 0 # a symbol without a fence row is reported by audit()
	case "$sl_row" in
	"fence @"*|*" makefile=none") ;;
	*)
		echo "table: $1 is a switch of the Makefile (${sl_row##* makefile=}): a not-built row under it is built by one make variable, so its function must follow the lock rule and have another class"
		return 1 ;;
	esac
	for sl_v in $(printf '%s\n' "$sl_row" | sed -n 's/.* via=\([^ ]*\).*/\1/p' | tr ',' ' '); do
		switchless "$sl_v" $(($2 + 1)) || return 1
	done
	return 0
}

audit() {
	root=$1
	bad=0
	regd=$root/os_dep/linux/wifi_regd.c
	cfg=$root/os_dep/linux/ioctl_cfg80211.c
	mlme=$root/core/rtw_mlme_ext.c
	cmd=$root/core/rtw_cmd.c

	# 1. the flags of a channel
	body "$regd" '^static void rtw_regd_flags_write\(struct wiphy \*wiphy, struct rf_ctl_t \*rfctl, u8 num\)$' | code | awk '
		/^\tconst RT_CHANNEL_INFO \*set = rfctl->regd_set;$/ { s++ }
		/rtw_rfctl_chset_snapshot|_mutex/ { snap++ }
		/^\tu8 shown\[ARRAY_SIZE\(rfctl->regd_kernel\)\];$/ { sh++ }
		/^\tunsigned int i, j, k, idx = 0, base, rule;$/ { i0++ }
		/^\t\tfor \(j = 0; j < sband->n_channels && idx < ARRAY_SIZE\(shown\); j\+\+, idx\+\+\) \{$/ { lp1 = NR }
		/^\tidx = 0;$/ { z = NR }
		/^\t\tbase = idx;$/ { bs = NR }
		/^\t\tfor \(j = 0; j < sband->n_channels; j\+\+, idx\+\+\) \{$/ { lp2 = NR }
		/^\t\t\tkernel = rtw_regd_kernel_at\(rfctl, idx\);$/ { kc[++nk] = NR }
		/^\t\t\tshown\[idx\] = rtw_regd_ch_narrow\(kernel->rule, rtw_chset_ch_rule\(dvobj, ch->hw_value, in_set, passive\)\);$/ { n1 = NR }
		/^\t\t\trule = idx < ARRAY_SIZE\(shown\) \? shown\[idx\] : RTW_REGD_CH_DISABLED;$/ { ru = NR }
		/^\t\t\tif \(kernel->ht40 && idx < ARRAY_SIZE\(shown\)\) \{$/ { h = NR }
		/^\t\t\t\trule = rtw_regd_ch_ht40\(rule, rtw_regd_shown_at\(sband, shown, ARRAY_SIZE\(shown\), base, ch->center_freq - 20\),$/ { d = NR }
		/^\t\t\t\t\trtw_regd_shown_at\(sband, shown, ARRAY_SIZE\(shown\), base, ch->center_freq \+ 20\)\);$/ { d2 = NR }
		/^\t\t\t\tshown\[idx\] = rule;$/ { ip = NR }
		/^\t\t\tflags = kernel->flags \| rtw_regd_ch_flags\(rule\);$/ { r = NR }
		/^\t\t\tif \(ch->flags != flags\)$/ { g = NR }
		/^\t\t\t\tch->flags = flags;$/ { w = NR }
		/->flags[ \t]*[|&]?=[^=]/ { nw++ }
		/shown\[[^]]*\][ \t]*[|&]?=[^=]/ { ns++ }
		/IEEE80211_CHAN_|->channel_set|->max_chan_nums/ { raw++ }
		END { exit !(s == 1 && !snap && sh == 1 && i0 == 1 && nk == 2 && lp1 && lp1 < kc[1] && n1 == kc[1] + 1 &&
			z > n1 && bs > z && lp2 == bs + 1 && kc[2] > lp2 && ru == kc[2] + 1 && h == ru + 1 && d == h + 1 && d2 == d + 1 &&
			ip > d2 && r > ip && g == r + 1 && w == g + 1 && nw == 1 && ns == 2 && !raw) }' || {
		echo "wifi_regd.c: rtw_regd_flags_write() must compute each channel's rule from the copy its caller took (rfctl->regd_set) as what the kernel allows of it (rfctl->regd_kernel, by its place in the bands) narrowed by a copy of the channel set (rtw_regd_ch_narrow(), rtw_regd_ch_rule()), then, where the kernel's domain is in force, the 40 MHz bits from the neighbors' rules in channel order, in place (rtw_regd_ch_ht40()), and store the word once, only where it changes"
		bad=1
	}
	body "$regd" '^static unsigned int rtw_regd_shown_at\(const struct ieee80211_supported_band \*sband,$' | code | awk '
		/^\t\tif \(sband->channels\[j\]\.center_freq == freq\)$/ { f = NR }
		f && NR == f + 1 && /^\t\t\treturn base \+ j < n \? shown\[base \+ j\] : RTW_REGD_CH_DISABLED;$/ { in_t++ }
		/^\treturn RTW_REGD_CH_DISABLED;$/ { none++ }
		/shown\[/ { rd++ }
		END { exit !(in_t == 1 && none == 1 && rd == 1) }' || {
		echo "wifi_regd.c: rtw_regd_shown_at() must give the rule of the band's channel at the frequency asked, inside the table, and disabled for one the band does not have or one past the table"
		bad=1
	}
	body "$regd" '^static u32 rtw_regd_ch_flags\(unsigned int rule\)$' | code | awk '
		/^\tif \(rule & RTW_REGD_CH_NO_HT40MINUS\)$/ { m = NR }
		m && NR == m + 1 && /^\t\tflags \|= IEEE80211_CHAN_NO_HT40MINUS;$/ { mm++ }
		/^\tif \(rule & RTW_REGD_CH_NO_HT40PLUS\)$/ { p = NR }
		p && NR == p + 1 && /^\t\tflags \|= IEEE80211_CHAN_NO_HT40PLUS;$/ { pp++ }
		END { exit !(mm == 1 && pp == 1) }' || {
		echo "wifi_regd.c: rtw_regd_ch_flags() must write the two 40 MHz bits of the rule as the flags IEEE80211_CHAN_NO_HT40MINUS and _NO_HT40PLUS"
		bad=1
	}

	# 1a. every wiphy of the device follows one copy of the set, taken and used under regd_mutex (Db-5): under RTNL
	# the wiphys rtw_regd_wiphys() names, before a wiphy's registration that wiphy alone
	body "$regd" '^static void rtw_regd_apply_flags\(struct dvobj_priv \*dvobj, struct wiphy \*self\)$' | code | awk '
		/^\tstruct wiphy \*wiphys\[CONFIG_IFACE_NUMBER \+ 1\];$/ { a++ }
		/^\tn = rtw_regd_wiphys\(dvobj, self, wiphys\);$/ { wl = NR }
		wl && NR == wl + 1 && /^\tif \(!n\)$/ { z = NR }
		/^\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);$/ { e = NR }
		/^\tnum = rtw_rfctl_chset_snapshot_plan\(rfctl, rfctl->regd_set, &plan\);$/ { s = NR }
		/^\tfor \(i = 0; i < n; i\+\+\)$/ { f = NR }
		/^\t\trtw_regd_flags_write\(wiphys\[i\], rfctl, num\);$/ { w = NR }
		/^\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);$/ { x = NR }
		/rtw_rfctl_chset_snapshot|rtw_regd_flags_write\(|_mutex/ { c++ }
		END { exit !(a == 1 && z && e > z && s == e + 1 && f == s + 1 && w == f + 1 && x == w + 1 && c == 4) }' || {
		echo "wifi_regd.c: rtw_regd_apply_flags() must write the flags of every wiphy rtw_regd_wiphys() names from one copy of the set, the copy taken and used under regd_mutex, and none when it names none"
		bad=1
	}
	body "$regd" '^static void rtw_regd_apply_flags_setup\(struct wiphy \*wiphy\)$' | code | awk '
		/^\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);$/ { e = NR }
		/^\tnum = rtw_rfctl_chset_snapshot\(rfctl, rfctl->regd_set\);$/ { s = NR }
		/^\trtw_regd_flags_write\(wiphy, rfctl, num\);$/ { w = NR }
		/^\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);$/ { x = NR }
		/rtw_regd_wiphys|rtw_regd_apply_flags\(/ { o++ }
		END { exit !(e && s == e + 1 && w == s + 1 && x == w + 1 && !o) }' || {
		echo "wifi_regd.c: rtw_regd_apply_flags_setup() must write the flags of its own wiphy only, from a copy of the set taken and used under regd_mutex"
		bad=1
	}
	# the wiphys: the work being off is read before any wiphy is fetched; one that is not there or not registered is
	# passed over; each once (one wiphy serves every interface with RTW_SINGLE_WIPHY); the notifier's own first
	body "$regd" '^static unsigned int rtw_regd_wiphys\(struct dvobj_priv \*dvobj, struct wiphy \*self, struct wiphy \*\*w\)$' | code | awk '
		/^\tbool off = READ_ONCE\(dvobj_to_rfctl\(dvobj\)->regd_flags_off\) != 0;$/ { o = NR }
		/^\tif \(self\)$/ { sf = NR }
		sf && NR == sf + 1 && /^\t\tw\[n\+\+\] = self;$/ { sf2 = NR }
		/^\tfor \(i = 0; !off && i < dvobj->iface_nums && i < CONFIG_IFACE_NUMBER; i\+\+\) \{$/ { lp = NR }
		/^\t\twiphy = dvobj->padapters\[i\] \? adapter_to_wiphy\(dvobj->padapters\[i\]\) : NULL;$/ { f = NR }
		/adapter_to_wiphy|dvobj_to_wiphy|->wiphy/ { if (!g) g = NR; gn++ }
		/^\t\tif \(!wiphy \|\| !rtw_regd_flags_may_follow\(off, wiphy->registered\)\)$/ { m = NR }
		/^\t\tfor \(k = 0; k < n && w\[k\] != wiphy; k\+\+\)$/ { d = NR }
		/^\t\tif \(k == n\)$/ { d2 = NR }
		d2 && NR == d2 + 1 && /^\t\t\tw\[n\+\+\] = wiphy;$/ { d3 = NR }
		/w\[n\+\+\]/ { st++ }
		END { exit !(o && sf2 > o && lp > sf2 && f == lp + 1 && g == f && gn == 1 && m == f + 1 && d > m && d2 == d + 2 && d3 && st == 2) }' || {
		echo "wifi_regd.c: rtw_regd_wiphys() must read regd_flags_off before it fetches a wiphy and fetch none while the work is off, name the notifier's wiphy first, then every registered wiphy of an interface that rtw_regd_flags_may_follow() lets follow, each once"
		bad=1
	}
	# regd_set and regd_kernel are named only by the functions that take regd_mutex or are called under it
	n=$(code < "$regd" | awk '
		/^[A-Za-z].*\(/ && !/;$/ { fn = $0; sub(/\(.*/, "", fn); sub(/.*[ *]/, "", fn) }
		/->regd_set|->regd_kernel[^_]|rtw_regd_kernel_at\(|rtw_regd_kernel_read\(|rtw_regd_flags_write\(/ && fn !~ /^(rtw_regd_flags_write|rtw_regd_kernel_at|rtw_regd_kernel_read|rtw_regd_apply_flags|rtw_regd_apply_flags_setup|rtw_reg_notifier)$/ { print fn }' | sort -u | tr '\n' ' ')
	[ -z "$n" ] || {
		echo "wifi_regd.c: the copies the flags are computed from (regd_set, regd_kernel) must be named only under regd_mutex, by rtw_regd_apply_flags(), rtw_regd_apply_flags_setup(), the notifier and what they call: $n"
		bad=1
	}
	n=$(grep -c '^	_rtw_mutex_init(&rfctl->regd_mutex);$' "$regd")
	n2=$(body "$mlme" '^void rtw_rfctl_deinit\(_adapter \*adapter\)$' | code | awk '
		/^\trtw_regd_flags_stop\(rfctl\);$/ { s = NR }
		/^\t_rtw_mutex_free\(&rfctl->regd_mutex\);$/ { f = NR }
		END { print (s && f == s + 1) ? 1 : 0 }')
	[ "$n" = 1 ] && [ "$n2" = 1 ] || {
		echo "regd_mutex must be made by rtw_regd_flags_init() ($n of 1) and freed by rtw_rfctl_deinit() right after the work is stopped ($n2 of 1)"
		bad=1
	}

	# 1b. what the kernel allows: read by the notifier, from the kernel's domain, for the user's and a country IE's request
	code < "$regd" | awk '
		/^static void rtw_reg_notifier\(struct wiphy \*wiphy, struct regulatory_request \*request\)$/ { n = 1 }
		n && /^\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);$/ { e = NR }
		n && /^\trtw_regd_kernel_read\(wiphy, request->initiator\);$/ { rd = NR }
		n && /^\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);$/ { x = NR }
		n && /^\trtw_regd_apply_flags\(wiphy_to_dvobj\(wiphy\), wiphy\);$/ { ap = NR }
		n && /^\}/ { n = 0 }
		/rtw_regd_kernel_read\(/ { calls++ }
		END { exit !(e && rd == e + 1 && x == rd + 1 && ap == x + 1 && calls == 2) }' || {
		echo "wifi_regd.c: the notifier, and nothing else, must read what the kernel allows (rtw_regd_kernel_read()), under regd_mutex, right before it writes the flags of every wiphy of the device"
		bad=1
	}
	body "$regd" '^static void rtw_regd_kernel_read\(struct wiphy \*wiphy, enum nl80211_reg_initiator initiator\)$' | code | awk '
		/^\tbool kernel = initiator == NL80211_REGDOM_SET_BY_USER \|\| initiator == NL80211_REGDOM_SET_BY_COUNTRY_IE;$/ { kd++ }
		/^\t\t\t\terr = rtw_regd_kernel_rule_of\(wiphy, ch, &rule\);$/ { ro++ }
		/^\t\t\tswitch \(rtw_regd_kernel_take\(kernel, initiator == NL80211_REGDOM_SET_BY_COUNTRY_IE,$/ { sw = NR }
		sw && NR == sw + 1 && /^\t\t\t\tkernel && !err, err == -ERANGE\)\) \{$/ { sw2 = NR }
		/^\t\t\t\tk->flags = 0;$/ { z1 = NR }
		z1 && NR == z1 + 1 && /^\t\t\t\tk->rule = 0;$/ { z2 = NR }
		z2 && NR == z2 + 1 && /^\t\t\t\tk->ht40 = 0;$/ { z3++ }
		/^\t\t\t\tk->flags = ch->flags & ~rtw_regd_ch_flags_own\(\);$/ { kf = NR }
		kf && NR == kf + 1 && /^\t\t\t\tk->rule = err \? rtw_regd_kernel_ch_rule\(false, false, false\) : rule;$/ { kr = NR }
		kr && NR == kr + 1 && /^\t\t\t\tk->ht40 = 1;$/ { kh++ }
		/k->(flags|rule|ht40)[ \t]*=[^=]/ { kw++ }
		END { exit !(kd == 1 && ro == 1 && sw2 && z3 == 1 && kh == 1 && kw == 6) }' || {
		echo "wifi_regd.c: rtw_regd_kernel_read() must take nothing of the kernel for a request of the core or a driver, and for one of the user or a country IE the flags cfg80211 computed but the ones the rule says, with the own rule of the domain for those (disabled without one) and the 40 MHz bits derived again (ht40), as rtw_regd_kernel_take() says"
		bad=1
	}
	body "$regd" '^static int rtw_regd_kernel_rule_of\(struct wiphy \*wiphy, struct ieee80211_channel \*ch, unsigned int \*rule\)$' | code | awk '
		/^\treg_rule = freq_reg_info\(wiphy, MHZ_TO_KHZ\(ch->center_freq\)\);$/ { f++ }
		/^\tno_ir = NL80211_RRF_NO_IR_ALL;$/ { ir++ }
		/^\t\*rule = rtw_regd_kernel_ch_rule\(true, \(reg_rule->flags & no_ir\) != 0, \(reg_rule->flags & NL80211_RRF_DFS\) != 0\);$/ { r = NR }
		r && NR == r + 1 && /^\t\*rule \|= rtw_regd_kernel_ch_ht40\(rtw_regd_kernel_no_ht40minus\(reg_rule\), rtw_regd_kernel_no_ht40plus\(reg_rule\),$/ { h = NR }
		h && NR == h + 1 && /^\t\trtw_regd_kernel_bw_khz\(reg_rule\) < MHZ_TO_KHZ\(40\)\);$/ { h2++ }
		END { exit !(f == 1 && ir == 1 && h2 == 1) }' || {
		echo "wifi_regd.c: rtw_regd_kernel_rule_of() must read the rule of the domain of the kernel (freq_reg_info()), its NO_IR and DFS, and its own 40 MHz bits and width"
		bad=1
	}
	body "$regd" '^static u32 rtw_regd_kernel_bw_khz\(const struct ieee80211_reg_rule \*reg_rule\)$' | code | awk '
		/^\tif \(reg_rule->flags & NL80211_RRF_AUTO_BW\)$/ { a = NR }
		a && NR == a + 1 && /^\t\treturn reg_rule->freq_range\.end_freq_khz - reg_rule->freq_range\.start_freq_khz;$/ { s++ }
		/^\treturn reg_rule->freq_range\.max_bandwidth_khz;$/ { m++ }
		END { exit !(s == 1 && m == 1) }' || {
		echo "wifi_regd.c: rtw_regd_kernel_bw_khz() must take an automatic width as the rule's own range (the least cfg80211 can make of it), and the rule's maximum otherwise"
		bad=1
	}
	for pm in minus:MINUS plus:PLUS; do
		body "$regd" "^static bool rtw_regd_kernel_no_ht40${pm%%:*}\\(const struct ieee80211_reg_rule \\*reg_rule\\)\$" | code |
			grep -qx "	return (reg_rule->flags & NL80211_RRF_NO_HT40${pm##*:}) != 0;" || {
			echo "wifi_regd.c: rtw_regd_kernel_no_ht40${pm%%:*}() must read the rule's NL80211_RRF_NO_HT40${pm##*:}"
			bad=1
		}
	done
	body "$regd" '^static u32 rtw_regd_ch_flags_own\(void\)$' | code | grep -qx '	return rtw_regd_ch_flags(RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR | RTW_REGD_CH_RADAR | RTW_REGD_CH_NO_HT40);' || {
		echo "wifi_regd.c: rtw_regd_ch_flags_own() must be the flags of every bit of the rule: the driver's three and the two of 40 MHz"
		bad=1
	}
	n=$(grep -rlw regd_kernel "$root/core" "$root/hal" "$root/os_dep" "$root/include" 2>/dev/null | sed "s|^$root/||" | sort | tr '\n' ' ')
	[ "$n" = "include/drv_types.h os_dep/linux/wifi_regd.c " ] || {
		echo "what the kernel allows (regd_kernel) must be named in drv_types.h and wifi_regd.c only: $n"
		bad=1
	}

	# 2. who writes the flags, and under what
	body "$regd" '^static void rtw_regd_flags_work\(struct work_struct \*work\)$' | code | awk '
		/^\trtnl_lock\(\);$/ { l = NR }
		/^\trtw_regd_apply_flags\(rfctl_to_dvobj\(rfctl\), NULL\);$/ { a = NR }
		/^\trtnl_unlock\(\);$/ { u = NR }
		/adapter_to_wiphy|dvobj_to_wiphy|->wiphy|regd_flags_off/ { gn++ }
		END { exit !(l && a == l + 1 && u == a + 1 && !gn) }' || {
		echo "wifi_regd.c: rtw_regd_flags_work() must take RTNL and only then write the flags of every wiphy of the device (rtw_regd_apply_flags(), which asks whether the work is off before it fetches a wiphy), and fetch no wiphy itself"
		bad=1
	}
	n=$(code < "$regd" | grep -Ec 'rtnl_lock\(|rtnl_trylock\(')
	n2=$(code < "$regd" | grep -c 'schedule_work(&rfctl->regd_flags_work);')
	[ "$n" = 1 ] && [ "$n2" = 1 ] || {
		echo "wifi_regd.c: RTNL must be taken by the work only ($n place(s)), and the work scheduled by rtw_regd_flags_follow() only ($n2): cfg80211 calls the notifier under RTNL"
		bad=1
	}
	n=$(code < "$regd" | grep -c 'rtw_regd_apply_flags(')
	n3=$(code < "$regd" | grep -c 'rtw_regd_apply_flags_setup(')
	n4=$(code < "$regd" | grep -c 'rtw_regd_flags_write(')
	n5=$(SKIP=wifi_regd.c scode "$root/core" "$root/hal" "$root/include" "$root/os_dep" | grep 'rtw_regd_apply_flags\|rtw_regd_flags_write' | grep -c .)
	[ "$n" = 3 ] && [ "$n3" = 2 ] && [ "$n4" = 3 ] && [ "$n5" = 0 ] || {
		echo "the wiphys' flags must be written by the notifier and the work (wifi_regd.c: $n uses of rtw_regd_apply_flags(), want its definition and 2 calls), by a wiphy's setup ($n3 uses of rtw_regd_apply_flags_setup(), want 2) and through rtw_regd_flags_write() only ($n4 uses, want 3), all in wifi_regd.c (lines outside it that name them: $n5, want 0)"
		bad=1
	}
	body "$mlme" '^u8 set_chplan_locked\(_adapter \*padapter, unsigned char \*pbuf\)$' | code | awk '
		/^\trtw_regd_flags_follow\(rfctl\);$/ { f++ }
		/rtw_regd_apply_flags|->flags/ { w++ }
		/^\tgen = rtw_rfctl_chset_build\(padapter, / { b = NR }
		b && NR == b + 1 && /^\tif \(!gen\)$/ { c = NR }
		/^\trfctl->country_ent = / { e = NR }
		/^\trfctl->ChannelPlan = / { p = NR }
		/^\trtw_rfctl_chset_publish\(rfctl, gen\);$/ { q = NR; nq++ }
		/init_channel_set\(|init_channel_list\(|->channel_set|->max_chan_nums|->channel_list/ { raw++ }
		END { exit !(f == 1 && !w && b && c && e > c && p > c && q > e && q > p && nq == 1 && !raw) }' || {
		echo "rtw_mlme_ext.c: set_chplan_locked() must build the next channel set aside, name the plan, publish the set in one step, and leave the wiphy's flags to the work it schedules"
		bad=1
	}

	# 3. the work against the teardown
	body "$regd" '^void rtw_regd_flags_stop\(struct rf_ctl_t \*rfctl\)$' | code | awk '
		/^\tWRITE_ONCE\(rfctl->regd_flags_off, 1\);$/ { o = NR }
		/^\tcancel_work_sync\(&rfctl->regd_flags_work\);$/ { c = NR }
		END { exit !(o && c == o + 1) }' || {
		echo "wifi_regd.c: rtw_regd_flags_stop() must turn the work off, then wait for it"
		bad=1
	}
	body "$cfg" '^void rtw_wiphy_unregister\(struct wiphy \*wiphy\)$' | code | awk '
		/^\trtw_regd_flags_stop\(dvobj_to_rfctl\(wiphy_to_dvobj\(wiphy\)\)\);$/ { s = NR }
		/^\treturn wiphy_unregister\(wiphy\);$/ { u = NR }
		/rtnl_lock/ { r++ }
		END { exit !(s && u > s && !r) }' || {
		echo "ioctl_cfg80211.c: rtw_wiphy_unregister() must stop the work that writes the channel flags before wiphy_unregister(), without RTNL"
		bad=1
	}
	body "$cfg" '^static void rtw_cfg80211_wiphy_put\(struct dvobj_priv \*dvobj, struct wiphy \*\*slot\)$' | code | awk '
		/^\tu8 rtnl_lock_needed = rtw_rtnl_lock_needed\(dvobj\);$/ { n = NR }
		/^\tif \(rtnl_lock_needed\)$/ { i++; if (i == 1) i1 = NR; else i2 = NR }
		i1 && NR == i1 + 1 && /^\t\trtnl_lock\(\);$/ { l = NR }
		/^\t\*slot = NULL;$/ { s = NR }
		i2 && NR == i2 + 1 && /^\t\trtnl_unlock\(\);$/ { u = NR }
		/^\trtw_wiphy_free\(wiphy\);$/ { f = NR }
		END { exit !(n && i == 2 && l && s == l + 1 && i2 == s + 1 && u && f > u) }' || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_wiphy_put() must empty the slot the work reads the wiphy through under RTNL (taken unless the caller holds it), and free the wiphy only after"
		bad=1
	}
	n=$(code < "$cfg" | grep -c 'rtw_wiphy_free(')
	n2=$(find "$root/core" "$root/hal" "$root/os_dep" -name '*.c' -exec grep -h 'rtw_wiphy_free(' {} + 2>/dev/null | code | grep -c .)
	n3=$(code < "$cfg" | grep -cE '(->|^[[:space:]]*)wiphy = NULL;')
	n4=$(code < "$cfg" | grep -c 'rtw_cfg80211_wiphy_put(')
	[ "$n" = 2 ] && [ "$n2" = 2 ] && [ "$n3" = 0 ] && [ "$n4" = 4 ] || {
		echo "ioctl_cfg80211.c: a wiphy must be freed only through rtw_cfg80211_wiphy_put() (rtw_wiphy_free(): $n here, $n2 in all, want its definition and 1 call; a slot emptied elsewhere: $n3, want 0; the put: $n4, want its definition and 3 calls)"
		bad=1
	}
	# ... and no function that reaches it by a call takes RTNL: the stop waits for the work, which waits for RTNL
	callers=$(scode "$root/core" "$root/os_dep" "$root/hal" | awk -v TARGET=rtw_wiphy_unregister -f "$here/callers.awk")
	echo "$callers" | grep -q '^caller ' || {
		echo "the callers of rtw_wiphy_unregister() were not found: the check of their locks has nothing to look at"
		bad=1
	}
	echo "$callers" | grep -q '^rtnl ' && {
		echo "$(echo "$callers" | grep '^rtnl ' | tr '\n' ' '): takes RTNL and reaches rtw_wiphy_unregister(), whose stop waits for the work that writes the channel flags under RTNL"
		bad=1
	}
	body "$mlme" '^void rtw_rfctl_deinit\(_adapter \*adapter\)$' | code | grep -q '^	rtw_regd_flags_stop(rfctl);$' || {
		echo "rtw_mlme_ext.c: rtw_rfctl_deinit() must stop the work that writes the channel flags: the command thread could schedule it after the wiphy was unregistered"
		bad=1
	}
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -c 'rtw_regd_flags_stop(')
	n2=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -c 'regd_flags_off')
	n3=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -c 'cancel_work_sync(&rfctl->regd_flags_work)')
	[ "$n" = 3 ] && [ "$n2" = 2 ] && [ "$n3" = 1 ] || {
		echo "the work that writes the channel flags must be stopped in two places by rtw_regd_flags_stop() and turned off nowhere else (uses of the stop: $n of 3, of regd_flags_off: $n2 of 2, of the cancel: $n3 of 1)"
		bad=1
	}

	# 4. a request that names a channel
	for arg in 'remain_ch' 'target_channal' 'chan_target' 'tx_ch'; do
		n=$(grep -cF "if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), $arg))" "$cfg")
		[ "$n" = 1 ] || {
			echo "ioctl_cfg80211.c: the request with the channel $arg must be refused when the driver's channel set does not have it ($n checks, want 1)"
			bad=1
		}
	done
	# a BSS of ours beacons only where the set lets it transmit first: an IBSS, the channel of an AP
	n=$(grep -cF 'if (!rtw_rfctl_chset_can_beacon(adapter_to_rfctl(padapter), rtw_freq2ch(pch->center_freq), CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE)) {' "$cfg")
	[ "$n" = 1 ] || {
		echo "ioctl_cfg80211.c: an IBSS must be refused where the driver's channel set does not let it beacon ($n checks, want 1)"
		bad=1
	}
	body "$root/core/rtw_ap.c" '^static u8 rtw_ap_ch_specific_chk\(_adapter \*adapter, u8 ch, u8 \*bw, u8 \*offset, const char \*caller\)$' | code | awk '
		/^\twhile \(!rtw_rfctl_chset_is_chbw_valid\(rfctl, ch, \*bw, \*offset\)$/ { w = NR }
		w && NR <= w + 2 && /^\t\t\|\| !rtw_rfctl_chset_can_beacon\(rfctl, ch, \*bw, \*offset\)$/ { wl++ }
		/^\tif \(!rtw_rfctl_chset_can_beacon\(rfctl, ch, \*bw, \*offset\)\) \{$/ { f = NR }
		f && NR == f + 2 && /^\t\tret = _FAIL;$/ { ff++ }
		/^exit:$/ { e = NR }
		END { exit !(wl == 1 && ff == 1 && f < e) }' || {
		echo "rtw_ap.c: rtw_ap_ch_specific_chk() must narrow the width until the set lets the AP beacon on every channel it covers, and refuse the channel where it does not"
		bad=1
	}
	# the rule on a set the caller holds (rtw_chset_chbw_can_beacon(), which the choice of a channel also asks
	# with RTW_CHF_NO_IR, on its copy), and the live set's answer under its lock
	{ body "$mlme" '^static bool rtw_chset_chbw_can_beacon\(struct dvobj_priv \*dvobj, RT_CHANNEL_INFO \*chset, u8 ch, u8 bw, u8 offset\)$' | code | awk '
		/^\tif \(!rtw_get_op_chs_by_cch_bw\(rtw_get_center_ch\(ch, bw, offset\), bw, &op_chs, &op_ch_num\) \|\| !op_ch_num\)$/ { o = NR }
		o && NR == o + 1 && /^\t\treturn false;$/ { of = NR }
		/^\t\tidx = rtw_chset_search_ch\(chset, op_chs\[i\]\);$/ { s = NR }
		/^\t\tif \(idx < 0 \|\| \(rtw_chset_ch_rule\(dvobj, op_chs\[i\], true, chset\[idx\]\.ScanType == SCAN_PASSIVE\)$/ { r = NR }
		r && NR == r + 1 && /^\t\t\t& \(RTW_REGD_CH_DISABLED \| RTW_REGD_CH_NO_IR\)\)\)$/ { m = NR }
		m && NR == m + 1 && /^\t\t\treturn false;$/ { mf = NR }
		/^\treturn true;$/ { t = NR }
		END { exit !(of && s > of && r == s + 1 && m && mf && t > mf) }' &&
	body "$mlme" '^bool rtw_rfctl_chset_can_beacon\(struct rf_ctl_t \*rfctl, u8 ch, u8 bw, u8 offset\)$' | code | awk '
		/^\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { l = NR }
		/^\tcan = rtw_chset_chbw_can_beacon\(rfctl_to_dvobj\(rfctl\), rfctl->channel_set, ch, bw, offset\);$/ { c = NR }
		/^\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { u = NR }
		END { exit !(l && c == l + 1 && u == c + 1) }'; } || {
		echo "rtw_mlme_ext.c: rtw_rfctl_chset_can_beacon() must find, under the lock, every channel the width around its center covers in the set, and refuse one that the rule of the set (rtw_chset_ch_rule()) disables or keeps from transmitting first"
		bad=1
	}
	body "$mlme" '^unsigned int rtw_chset_ch_rule\(struct dvobj_priv \*dvobj, u8 ch, bool in_set, bool passive\)$' | code | awk '
		/^\tdfs = rtw_is_dfs_ch\(ch\);$/ { d++ }
		/^\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)$/ { k = NR }
		k && NR == k + 1 && /^\t\tpassive = dfs = false;$/ { km++ }
		/^\treturn rtw_regd_ch_rule\(in_set, passive, dfs\);$/ { r++ }
		END { exit !(d == 1 && km == 1 && r == 1) }' || {
		echo "rtw_mlme_ext.c: rtw_chset_ch_rule() must give rtw_regd_ch_rule() what the set says of the channel, with radar detection on a DFS channel unless a DFS master knows its region, and with a passive channel that is no DFS channel passive in every build"
		bad=1
	}

	# 5. the count has two writers: the setup and the publish
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -cE -- '->max_chan_nums[[:space:]]*=[^=]')
	[ "$n" = 2 ] || {
		echo "the count of the channel set is written in $n places, want 2 (rtw_rfctl_init() and rtw_rfctl_chset_publish())"
		bad=1
	}

	# 6. one change of the plan at a time; outside the command thread only while no thread runs
	body "$mlme" '^u8 set_chplan_hdl\(_adapter \*padapter, unsigned char \*pbuf\)$' | code | awk '
		/^\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);$/ { l = NR }
		/^\tres = set_chplan_locked\(padapter, pbuf\);$/ { c = NR }
		/^\t_exit_critical_mutex\(&rfctl->chplan_mutex, NULL\);$/ { u = NR }
		END { exit !(l && c == l + 1 && u == c + 1) }' || {
		echo "rtw_mlme_ext.c: set_chplan_hdl() must run the change (set_chplan_locked()) under chplan_mutex"
		bad=1
	}
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep 'set_chplan_locked(' | grep -Evc '^u8 set_chplan_locked\(')
	[ "$n" = 2 ] || {
		echo "set_chplan_locked() is called in $n places, want 2 (set_chplan_hdl() and _rtw_set_chplan_cmd(), each under chplan_mutex)"
		bad=1
	}
	body "$cmd" '^thread_return rtw_cmd_thread\(thread_context context\)$' | code | awk '
		{ line[NR] = $0 }
		/cmdthd_running/ && /ATOMIC_SET/ { s[++ns] = NR }
		END {
			if (ns != 2)
				exit 1
			for (i = 1; i <= ns; i++)
				if (line[s[i] - 1] != "\t_enter_critical_mutex_lock(&rfctl->chplan_mutex, NULL);" ||
				    line[s[i] + 1] != "\t_exit_critical_mutex(&rfctl->chplan_mutex, NULL);")
					exit 1
		}' || {
		echo "rtw_cmd.c: rtw_cmd_thread() must say that it runs, and that it stops, under chplan_mutex"
		bad=1
	}
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep 'cmdthd_running' | grep -c 'ATOMIC_SET')
	[ "$n" = 2 ] || {
		echo "the flag of the command thread is set in $n places, want 2 (the start and the stop of rtw_cmd_thread())"
		bad=1
	}
	body "$cmd" '^static bool rtw_cmd_thread_runs\(_adapter \*adapter\)$' | code | grep -qx '	return ATOMIC_READ(&GET_PRIMARY_ADAPTER(adapter)->cmdpriv.cmdthd_running) == _TRUE;' || {
		echo "rtw_cmd.c: rtw_cmd_thread_runs() must ask the primary adapter's command thread, the one every adapter queues to"
		bad=1
	}
	body "$cmd" '^u8 _rtw_set_chplan_cmd\(' | code | awk '
		/^\t\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);$/ { l = NR; nl++ }
		/^ask:$/ { k = NR; nk++ }
		l && NR == l + 1 && /^\t\twho = rtw_chplan_who\(rtw_cmd_thread_runs\(adapter\), taken_back\);$/ { a = NR }
		/^\t\t\tif \(who == RTW_CHPLAN_HERE && H2C_SUCCESS == set_chplan_locked\(adapter, \(u8 \*\)parm\)\)$/ { h = NR }
		h && !uh && /^\t\t\t_exit_critical_mutex\(&rfctl->chplan_mutex, NULL\);$/ { uh = NR }
		/^\t\tres = rtw_enqueue_cmd\(pcmdpriv, cmdobj\);$/ { e = NR; ne++ }
		e && NR == e + 1 && /^\t\t_exit_critical_mutex\(&rfctl->chplan_mutex, NULL\);$/ { ue = NR }
		/^\t\tnext = rtw_cmd_wait\(adapter, cmdobj, &sctx, &taken_back\);$/ { w = NR; nw++ }
		/^\t\tif \(next == RTW_CMD_NOT_RUN\) \{$/ { aa = NR }
		/^\t\t\tgoto ask;$/ { ga = NR; nga++ }
		/^\t\tres = next == RTW_CMD_MADE \? _SUCCESS : _FAIL;$/ { rr = NR }
		/sctx = NULL|rtw_sctx_wait\(|sctx_mutex/ { ns++ }
		/taken_back/ { ntb++ }
		/set_chplan_hdl\(/ { nh++; hh = NR }
		/set_chplan_locked\(/ { nc++ }
		END { exit !(nl == 1 && nk == 1 && k < l && a && h > a && uh > h && e > uh && ne == 1 && ue &&
			w > ue && nw == 1 && aa > w && ga > aa && nga == 1 && rr > ga &&
			!ns && ntb == 3 && nh == 1 && hh < l && nc == 1) }' || {
		echo "rtw_cmd.c: _rtw_set_chplan_cmd() must ask who makes the change under chplan_mutex (rtw_chplan_who()), make it there when no command thread runs, queue the command to the one that does before it lets go, and wait for it by rtw_cmd_wait() until it is made, refused, or run by nobody (asked again; given up while a thread runs after a take-back)"
		bad=1
	}
	body "$mlme" '^void dump_cur_chset\(void \*sel, struct rf_ctl_t \*rfctl\)$' | code | awk '
		/^\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);$/ { l = NR }
		/RTW_PRINT_SEL|dump_country_chplan|dump_chset\(|rtw_rfctl_chset_snapshot|country_ent|ChannelPlan|regd_name/ { if (!f) f = NR; z = NR }
		/^\t_exit_critical_mutex\(&rfctl->chplan_mutex, NULL\);$/ { u = NR }
		END { exit !(l && f > l && u > z) }' || {
		echo "rtw_mlme_ext.c: dump_cur_chset() must print the words of the plan and its set of one change, under chplan_mutex"
		bad=1
	}
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -E 'COUNTRY_CHPLAN_EN_11AC\(rfctl->country_ent\)|dump_country_chplan\(m, rfctl->country_ent\)' | grep -c .)
	[ "$n" = 0 ] || {
		echo "the country of the plan is tested and then used by $n reader(s) outside chplan_mutex: read it once (rtw_rfctl_country_en_11ac())"
		bad=1
	}

	# 7. a step of a scan
	body "$mlme" '^static u8 sitesurvey_pick_ch_behavior\(' | code | awk '
		/^\t\twhile \(ss->channel_idx < ss->ch_num\) \{$/ { w = NR }
		/^\t\t\tch_set_idx = rtw_chset_search_ch\(rfctl->channel_set, ch->hw_value\);$/ { x = NR }
		/^\t\t\tstep = rtw_scan_step\(ch_set_idx >= 0,$/ { s = NR }
		/^\t\t\t\tch_set_idx >= 0 && rfctl->channel_set\[ch_set_idx\]\.ScanType == SCAN_PASSIVE,$/ { s2 = NR }
		/^\t\t\t\t\(ch->flags & RTW_IEEE80211_CHAN_PASSIVE_SCAN\) != 0\);$/ { s3 = NR }
		/^\t\t\tif \(step != RTW_SCAN_STEP_SKIP\)$/ { k = NR }
		/^\t\t\t\tbreak;$/ && k && NR == k + 1 { b = NR }
		/^\t\t\tss->channel_idx\+\+;$/ && b && NR == b + 1 { i = NR }
		/^\t\t\t\tscan_type = step == RTW_SCAN_STEP_PASSIVE \? SCAN_PASSIVE : SCAN_ACTIVE;$/ { t = NR }
		/scan_type = \(ch->flags & RTW_IEEE80211_CHAN_PASSIVE_SCAN\)/ { old++ }
		/^\t\t\tp2p_ch = pwdinfo->rx_invitereq_info\.operation_ch;$/ { a1 = NR }
		/^\t\t\tp2p_ch = pwdinfo->p2p_info\.operation_ch;$/ { a2 = NR }
		/^\t\tp2p_ch = pwdinfo->social_chan;$/ { a3 = NR }
		/^\t\twhile \(ss->channel_idx < p2p_n && p2p_ch\[ss->channel_idx\]\) \{$/ { pw = NR }
		/^\t\t\tch_set_idx = rtw_chset_search_ch\(rfctl->channel_set, p2p_ch\[ss->channel_idx\]\);$/ { px = NR }
		/^\t\t\tp2p_step = rtw_scan_step\(ch_set_idx >= 0,$/ { ps = NR }
		/^\t\t\t\tch_set_idx >= 0 && rfctl->channel_set\[ch_set_idx\]\.ScanType == SCAN_PASSIVE, false\);$/ { ps2 = NR }
		/^\t\t\tif \(p2p_step != RTW_SCAN_STEP_SKIP\) \{$/ { pk = NR }
		/^\t\t\t\tscan_type = p2p_step == RTW_SCAN_STEP_PASSIVE \? SCAN_PASSIVE : SCAN_ACTIVE;$/ { pt = NR }
		/^\t\t\tss->channel_idx\+\+;$/ && pt && !pi { pi = NR }
		/scan_ch = pwdinfo->(rx_invitereq_info\.|p2p_info\.)?(operation_ch|social_chan)\[/ { oldp++ }
		END { exit !(w && x > w && s == x + 1 && s2 == s + 1 && s3 == s2 + 1 && k == s3 + 1 && b && i && t > i && !old &&
			     a1 && a2 && a3 && pw > a3 && px == pw + 1 && ps == px + 1 && ps2 == ps + 1 && pk == ps2 + 1 && pt > pk &&
			     pi > pt && pw < w && !oldp) }' || {
		echo "rtw_mlme_ext.c: sitesurvey_pick_ch_behavior() must pass over a channel the set in force does not have and take the scan type from rtw_scan_step(), at every step, the steps of a P2P scan included"
		bad=1
	}

	# 8. the table
	( cd "$root" && find core hal os_dep -name '*.c' | sort | xargs awk -f "$here/scan.awk" ) > "$here/scan.tmp" || bad=1
	awk -v T="$table" '
		BEGIN {
			while ((getline line < T) > 0) {
				if (line ~ /^#/ || line ~ /^[ \t]*$/ || line ~ /^fence /)
					continue
				split(line, f, /[ \t]+/)
				k = f[2] " " f[3]
				if (k in cls) { print "table: " k " is listed twice"; bad = 1 }
				cls[k] = f[1]; sym[k] = f[4]
				if (f[1] != "locked" && f[1] != "thread-only" && f[1] != "before-registration" && f[1] != "not-built") {
					print "table: " k ": unknown class " f[1]; bad = 1 }
				if ((f[1] == "not-built") != (f[4] != "")) { print "table: " k ": a not-built row, and only that, names its symbols"; bad = 1 }
			}
		}
		{
			k = $1 " " $2
			if (!(k in cls)) { print k "() names the channel set and is not in the table (" $3 ")"; bad = 1; next }
			seen[k] = 1
			want = cls[k] == "locked" ? "locked" : "unlocked"
			if (cls[k] != "not-built" && $3 != want) { print k "() is " $3 ", its row says " cls[k]; bad = 1 }
		}
		END {
			for (k in cls)
				if (!(k in seen)) { print "table: " k "() no longer names the channel set, or is gone"; bad = 1 }
			exit bad
		}' "$here/scan.tmp" || bad=1
	rm -f "$here/scan.tmp"
	# the headers: one line names them, the definition of adapter_to_chset(), whose users the scan finds by its name
	n=$( (cd "$root" && find include -name '*.h' | sort | xargs awk -f "$here/scan.awk" /dev/null) | grep -c .)
	n2=$(grep -c '^#define adapter_to_chset(adapter) (adapter_to_rfctl((adapter))->channel_set)$' "$root/include/drv_types.h")
	n3=$(scode "$root/include" | grep -cE -- '->channel_set[^A-Za-z0-9_]|->max_chan_nums[^A-Za-z0-9_]|adapter_to_chset\(|->channel_list[^A-Za-z0-9_]|->reg_plan[^A-Za-z0-9_]')
	[ "$n" = 1 ] && [ "$n2" = 1 ] && [ "$n3" = 1 ] || {
		echo "the headers must name the channel set in one place, the definition of adapter_to_chset() (headers with a use: $n, the definition: $n2, lines: $n3; want 1 each): a macro or an inline function there reads the set in whoever uses it"
		bad=1
	}
	# the plan of load time is recorded by the probe alone (hal_com_record_channel_plan(), a before-registration
	# row: it writes reg_plan without the lock, called by rtw_rfctl_init()); it is chosen
	# (hal_com_config_channel_plan(), into the HAL data only) by the read of the chip info, which only the MP
	# test mode (a make switch, off by default) makes again
	n6=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -c 'hal_com_record_channel_plan(')
	n7=$(grep -c '^	hal_com_record_channel_plan(adapter);$' "$root/core/rtw_mlme_ext.c")
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -c 'hal_com_config_channel_plan(')
	n2=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep -c 'rtw_hal_read_chip_info(')
	n3=$(grep -c '^	if (rtw_hal_read_chip_info(padapter) == _FAIL)$' "$root/os_dep/linux/usb_intf.c")
	mp=$(awk -v LINE='rtw_hal_read_chip_info\\(' -v VIA=CONFIG_MP_INCLUDED -f "$here/defsites.awk" /dev/null "$root/core/rtw_cmd.c" "$root/os_dep/linux/ioctl_linux.c")
	n4=$(printf '%s\n' "$mp" | grep -c ' fenced$')
	n5=$(printf '%s\n' "$mp" | grep -c ' bare$')
	[ "$n" = 2 ] && [ "$n2" = 4 ] && [ "$n3" = 1 ] && [ "$n4" = 2 ] && [ "$n5" = 0 ] && [ "$n6" = 2 ] && [ "$n7" = 1 ] || {
		echo "the plan of load time must be recorded before registration only: hal_com_record_channel_plan() by rtw_rfctl_init() ($n6 uses of 2, $n7 of 1 there), and chosen by the read of the chip info ($n uses of 2), that read made by the probe ($n3 of 1) and inside CONFIG_MP_INCLUDED ($n4 of 2, outside it: $n5) and nowhere else ($n2 uses of 4)"
		bad=1
	}
	grep -q '^fence CONFIG_MP_INCLUDED ' "$table" || { echo "table: CONFIG_MP_INCLUDED has no fence row"; bad=1; }
	# and the HAL's read of the chip info is called by rtw_hal_read_chip_info() and, in the MP test mode's own object
	# (os_dep/linux/ioctl_mp.o, built under the switch only), by its BT "down" (rtw_mp_SetBT()): nothing else reads
	# the chip info again past the caller list above
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep 'read_adapter_info(' | grep -c .)
	n2=$(body "$root/hal/hal_intf.c" '^u8 rtw_hal_read_chip_info\(' | code | grep -c '^	rtn = padapter->hal_func\.read_adapter_info(padapter);$')
	n3=$(body "$root/os_dep/linux/ioctl_mp.c" '^int rtw_mp_SetBT\(' | code | grep -c '^		pHalFunc->read_adapter_info(padapter);$')
	n4=$(makefiles "$root" all | grep -c 'ioctl_mp\.o')
	n5=$(awk '/^[ \t]*#/ { next } /ioctl_mp\.o/ { n++; if (prev != "ifeq ($(CONFIG_MP_INCLUDED), y)") bad++ } { prev = $0 } END { print (n == 1 && !bad) ? 1 : 0 }' "$root/Makefile")
	[ "$n" = 2 ] && [ "$n2" = 1 ] && [ "$n3" = 1 ] && [ "$n4" = 1 ] && [ "$n5" = 1 ] || {
		echo "the HAL's read of the chip info must be called by rtw_hal_read_chip_info() ($n2 of 1) and by rtw_mp_SetBT() ($n3 of 1) only ($n calls of 2), and ioctl_mp.o built by the Makefile under CONFIG_MP_INCLUDED only (makefile lines: $n4 of 1, under the switch: $n5 of 1)"
		bad=1
	}
	# the RX path takes no lock of the set and walks none for a frame: a scan step's frames are counted with one
	# atomic increment and added to the set once per step, by the command thread (sitesurvey_rx_count_flush())
	n=$(code <"$root/core/rtw_recv.c" | grep -Ec 'chset_lock|channel_set|rtw_chset_|max_chan_nums')
	n2=$(code <"$root/core/rtw_recv.c" | grep -c '^		ATOMIC_INC(&pmlmeext->sitesurvey_res\.rx_count);$')
	n3=$(code <"$root/core/rtw_mlme_ext.c" | grep -c '^	sitesurvey_rx_count_flush(padapter);$')
	[ "$n" = 0 ] && [ "$n2" = 1 ] && [ "$n3" = 1 ] || {
		echo "rtw_recv.c: a received frame must not take the lock of the channel set or walk it ($n uses): one atomic count per scan step ($n2 of 1), added by sitesurvey_cmd_hdl() ($n3 of 1)"
		bad=1
	}
	# the choice of an AP's channel cannot fail for memory and answer "no channel" for a plan that has one: it copies
	# the set into the device's own buffer (rf_ctl_t, choose_chset) and works on it, one choice at a time under
	# choose_chset_mutex (which rtw_rfctl_init() and rtw_rfctl_deinit() make and free), and returns nothing inside it
	n=$(body "$root/core/rtw_mlme_ext.c" '^bool rtw_choose_shortest_waiting_ch\(' | code | awk '
		/rtw_(z|v)?malloc\(|rtw_mfree\(/ { alloc++ }
		/^\t_enter_critical_mutex_lock\(&rfctl->choose_chset_mutex, NULL\);$/ { if (held || done) bad++; held = 1; en++; next }
		/^\t_exit_critical_mutex\(&rfctl->choose_chset_mutex, NULL\);$/ { if (!held) bad++; held = 0; done = 1; ex++; next }
		/choose_chset_mutex/ { bad++ }
		/^\tchset = rfctl->choose_chset;$/ { if (!held) bad++; cp++; next }
		/^\tchset_num = rtw_rfctl_chset_snapshot\(rfctl, chset\);$/ { if (!held || cp != 1) bad++; sn++; next }
		/(^|[^A-Za-z0-9_])chset([^A-Za-z0-9_]|$)/ && !/^\tRT_CHANNEL_INFO \*chset;$/ && (!held || sn != 1) { bad++ }
		/(^|[^A-Za-z0-9_])return([^A-Za-z0-9_]|$)/ && held { bad++ }
		END { printf "%d %d %d %d %d %d\n", alloc, en, ex, cp, sn, bad }')
	n2=$(body "$root/core/rtw_mlme_ext.c" '^void rtw_rfctl_init\(' | code | grep -c '^	_rtw_mutex_init(&rfctl->choose_chset_mutex);$')
	n3=$(body "$root/core/rtw_mlme_ext.c" '^void rtw_rfctl_deinit\(' | code | grep -c '^	_rtw_mutex_free(&rfctl->choose_chset_mutex);$')
	[ "$n" = "0 1 1 1 1 0" ] && [ "$n2" = 1 ] && [ "$n3" = 1 ] || {
		echo "rtw_choose_shortest_waiting_ch() must work on the device's copy of the set under choose_chset_mutex, allocate nothing and return nothing inside it (allocations, locks, unlocks, copies, snapshots, outside uses or returns: $n; want 0 1 1 1 1 0), with the mutex made by rtw_rfctl_init() ($n2 of 1) and freed by rtw_rfctl_deinit() ($n3 of 1)"
		bad=1
	}
	# every symbol of a not-built row, and CONFIG_DFS_MASTER (scan.awk passes over the non-occupancy helpers), is fenced
	for s in CONFIG_DFS_MASTER $(awk '$1 == "not-built" { n = split($4, a, ","); for (i = 1; i <= n; i++) print a[i] }' "$table" | sort -u); do
		grep -Eq "^fence $s( |\$)" "$table" || { echo "table: $s has no fence row"; bad=1; }
	done
	# and no switch of the Makefile builds one
	for s in $(awk '$1 == "not-built" { n = split($4, a, ","); for (i = 1; i <= n; i++) print a[i] }' "$table" | sort -u); do
		switchless "$s" 0 || bad=1
	done
	grep -E '^fence ' "$table" > "$here/fence.tmp"
	while read -r row; do
		# shellcheck disable=SC2086
		fence_holds "$root" $row || bad=1
	done < "$here/fence.tmp"
	rm -f "$here/fence.tmp"

	# 9. nothing transmits on a channel the plan in force lacks
	p2p=$root/core/rtw_p2p.c
	xmit=$root/core/rtw_xmit.c
	wlan=$root/core/rtw_wlan_util.c
	# the handlers check the set again, before they tune or send: name | file | first line | check | refusal | the use it comes before
	while IFS='|' read -r name file first check refuse use; do
		body "$file" "$first" | code | awk -v ck="$check" -v rf="$refuse" -v use="$use" '
			$0 == ck { c = NR; n++ }
			c && NR == c + 1 && index($0, rf) { r = NR }
			index($0, use) && !u { u = NR }
			END { exit !(n == 1 && r && u > r) }' || {
			echo "$name must check the channel set in force again before it uses the channel, and refuse a channel the set lacks"
			bad=1
		}
	done <<EOF
rtw_mlme_ext.c: rtw_set_chbw_hdl()|$mlme|^u8 rtw_set_chbw_hdl\(_adapter \*padapter, u8 \*pbuf\)$|	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), set_ch_parm->ch))|		return H2C_PARAMETERS_ERROR;|set_channel_bwmode(
rtw_mlme_ext.c: join_cmd_hdl()|$mlme|^u8 join_cmd_hdl\(_adapter \*padapter, u8 \*pbuf\)$|	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), pnetwork->Configuration.DSConfig)) {|		report_join_res(padapter, (-4), WLAN_STATUS_UNSPECIFIED_FAILURE);|rtw_chk_start_clnt_join(
rtw_mlme_ext.c: createbss_hdl() (an IBSS, where the set lets it beacon)|$mlme|^u8 createbss_hdl\(_adapter \*padapter, u8 \*pbuf\)$|		if (!(pnetwork->Configuration.DSConfig <= 0xff && rtw_rfctl_chset_can_beacon(adapter_to_rfctl(padapter), (u8)pnetwork->Configuration.DSConfig, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE))) {|			ret = H2C_PARAMETERS_ERROR;|start_create_ibss(
rtw_p2p.c: ro_ch_handler()|$p2p|^static int ro_ch_handler\(_adapter \*adapter, u8 \*buf\)$|	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(adapter), remain_ch)) {|		ret = H2C_PARAMETERS_ERROR;|roch_stay_in_cur_chan(
ioctl_cfg80211.c: rtw_mgnt_tx_handler()|$cfg|^u8 rtw_mgnt_tx_handler\(_adapter \*adapter, u8 \*buf\)$|	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(adapter), mgnt_parm->tx_ch))|		return H2C_PARAMETERS_ERROR;|_cfg80211_rtw_mgmt_tx(
EOF
	# the callers that wait for those handlers report a refusal with their own errno
	n=$(code < "$cfg" | awk '/^\tif \(rtw_set_chbw_cmd\(padapter, [a-z_]+, [a-z_]+, [a-z_]+, RTW_CMDF_WAIT_ACK\) != _SUCCESS\)$/ { c = NR }
		c && NR == c + 1 && /^\t\treturn -EINVAL;$/ { n++ } END { print n + 0 }')
	ncb=$(code < "$cfg" | grep -c 'rtw_set_chbw_cmd(')
	[ "$n" = 2 ] && [ "$ncb" = 2 ] || {
		echo "ioctl_cfg80211.c: a channel the handler refuses must fail the request with -EINVAL ($n of $ncb callers)"
		bad=1
	}
	code < "$cfg" | awk '/^\tif \(p2p_roch_cmd\(padapter, \*cookie, wdev, channel, pcfg80211_wdinfo->remain_on_ch_type,$/ { c = NR }
		c && NR == c + 1 && /^\t\tduration, RTW_CMDF_WAIT_ACK\) != _SUCCESS\) \{$/ { d = NR }
		d && NR == d + 1 && /^\t\trtw_cfg80211_set_is_roch\(padapter, _FALSE\);$/ { s = NR }
		s && NR == s + 1 && /^\t\terr = -EFAULT;$/ { e = NR }
		/rtw_cfg80211_ready_on_channel\(wdev, \*cookie/ { y = NR }
		END { exit !(e && y > e) }' || {
		echo "ioctl_cfg80211.c: a listen the handler refuses must fail with -EFAULT, unmarked, and never be reported ready"
		bad=1
	}
	body "$cmd" '^u8 rtw_set_chbw_cmd\(' | code |
		grep -qx '			res = rtw_cmd_wait(padapter, pcmdobj, &sctx, NULL) == RTW_CMD_MADE ? _SUCCESS : _FAIL;' || {
		echo "rtw_cmd.c: rtw_set_chbw_cmd() must answer _FAIL for a command its handler refused"
		bad=1
	}
	# a change of the plan ends what stands on a channel it removed
	body "$mlme" '^u8 set_chplan_locked\(_adapter \*padapter, unsigned char \*pbuf\)$' | code | awk '
		/^\trtw_rfctl_chset_publish\(rfctl, gen\);$/ { p = NR }
		/^\trtw_chplan_end_users\(padapter\);$/ { e = NR; n++ }
		END { exit !(p && e > p && n == 1) }' || {
		echo "rtw_mlme_ext.c: set_chplan_locked() must end the users of a removed channel (rtw_chplan_end_users()) once, after the new set is published"
		bad=1
	}
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep 'rtw_chplan_end_users(' | grep -c .)
	[ "$n" = 2 ] || {
		echo "rtw_chplan_end_users() is named $n times, want 2 (its definition and set_chplan_locked())"
		bad=1
	}
	body "$mlme" '^static void rtw_chplan_end_users\(_adapter \*padapter\)$' | code | awk '
		/^\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);$/ { l = NR }
		l && NR == l + 1 && /^\tWRITE_ONCE\(rfctl->oper_ch_in_set, rtw_ch_user_after_plan\(RTW_CH_USER_MONITOR,$/ { w = NR }
		/^\t_exit_critical_mutex\(&dvobj->setch_mutex, NULL\);$/ { u = NR }
		/rtw_ch_user_after_plan\(RTW_CH_USER_ROC, / { r = NR }
		r && /^\t\t\t\tp2p_cancel_roch_cmd\(iface, 0, NULL, RTW_CMDF_DIRECTLY\);$/ { x = NR }
		/^\t\tif \(user == RTW_CH_USER_AP \|\| user == RTW_CH_USER_IBSS\) \{$/ { b = NR; nb++ }
		b && NR == b + 1 && /^\t\t\tin_set = rtw_rfctl_chset_can_beacon\(rfctl, ch, iface->mlmeextpriv\.cur_bwmode, iface->mlmeextpriv\.cur_ch_offset\);$/ { cb = NR }
		cb && NR == cb + 1 && /^\t\t\} else \{$/ { el = NR }
		el && /^\t\t\trtw_rfctl_chset_sta_widths\(rfctl, ch, iface->mlmeextpriv\.cur_bwmode, iface->mlmeextpriv\.cur_ch_offset, whole\);$/ { sw = NR }
		sw && NR == sw + 1 && /^\t\t\tin_set = rtw_sta_width_in_plan\(rtw_rfctl_chset_has_ch\(rfctl, ch\), iface->mlmeextpriv\.cur_bwmode, whole\);$/ { hs = NR }
		/in_set = / { ni++ }
		/^\t\tif \(rtw_ch_user_after_plan\(user, in_set\) == RTW_CH_USER_LEAVES\) \{$/ { a = NR }
		a && /^\t\t\trtw_chplan_iface_leave\(iface, user\);$/ { v = NR }
		/^\tfor \(i = 0; i < dvobj->iface_nums; i\+\+\) \{$/ { f = NR }
		END { exit !(w && u > w && x > r && f < r && nb == 1 && ni == 2 && hs > f && a > hs && v > a) }' || {
		echo "rtw_mlme_ext.c: rtw_chplan_end_users() must refuse a monitor's injection on a removed channel (under setch_mutex), end a listen on one, stop every station on one or on a link whose width the new set no longer has whole (rtw_sta_width_in_plan()), and every IBSS and AP whose width (cur_bwmode, cur_ch_offset) covers a channel where the new set does not let it beacon (rtw_rfctl_chset_can_beacon()), by rtw_ch_user_after_plan()"
		bad=1
	}
	body "$mlme" '^u8 join_cmd_hdl\(_adapter \*padapter, u8 \*pbuf\)$' | code | awk '
		/^\trtw_adjust_chbw\(padapter, pmlmeext->cur_channel, &pmlmeext->cur_bwmode, &pmlmeext->cur_ch_offset\);$/ { j = NR }
		j && /^\t\trtw_rfctl_chset_sta_widths\(adapter_to_rfctl\(padapter\), pmlmeext->cur_channel$/ { q = NR }
		q && /^\t\tbw = rtw_sta_bw_in_plan\(pmlmeext->cur_bwmode, whole\);$/ { r = NR }
		r && /^\t\tif \(bw != pmlmeext->cur_bwmode\) \{$/ { c = NR }
		c && /^\t\t\tpmlmeext->cur_bwmode = bw;$/ { s = NR }
		s && NR == s + 1 && /^\t\t\tif \(bw == CHANNEL_WIDTH_20\)$/ { o = NR }
		o && NR == o + 1 && /^\t\t\t\tpmlmeext->cur_ch_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;$/ { d = NR }
		/rtw_chk_start_clnt_join\(/ && !k { k = NR }
		END { exit !(j && d > j && k > d) }' || {
		echo "rtw_mlme_ext.c: join_cmd_hdl() must narrow the link's width to what the channel set in force has whole (rtw_sta_bw_in_plan()), behind the options' cap (rtw_adjust_chbw()) and before the join's channel is worked out (rtw_chk_start_clnt_join())"
		bad=1
	}
	body "$mlme" '^static void rtw_rfctl_chset_sta_widths\(struct rf_ctl_t \*rfctl, u8 ch, u8 bw, u8 offset, bool whole\[RTW_STA_BW_MAX \+ 1\]\)$' | code | awk '
		/^\twhole\[CHANNEL_WIDTH_20\] = true;$/ { a = 1 }
		/^\twhole\[CHANNEL_WIDTH_40\] = bw >= CHANNEL_WIDTH_40$/ { b = NR }
		b && NR == b + 1 && /^\t\t&& rtw_rfctl_chset_sta_chbw\(rfctl, ch, CHANNEL_WIDTH_40, offset\);$/ { b2 = 1 }
		/^\twhole\[CHANNEL_WIDTH_80\] = bw >= CHANNEL_WIDTH_80$/ { c = NR }
		c && NR == c + 1 && /^\t\t&& rtw_rfctl_chset_sta_chbw\(rfctl, ch, CHANNEL_WIDTH_80, offset\);$/ { c2 = 1 }
		END { exit !(a && b2 && c2) }' || {
		echo "rtw_mlme_ext.c: rtw_rfctl_chset_sta_widths() must ask about the 40 and the 80 MHz width around the link's primary channel (rtw_rfctl_chset_sta_chbw())"
		bad=1
	}
	body "$mlme" '^static bool rtw_rfctl_chset_sta_chbw\(struct rf_ctl_t \*rfctl, u8 ch, u8 bw, u8 offset\)$' | code | awk '
		/^\tif \(!rtw_rfctl_chset_is_chbw_valid\(rfctl, ch, bw, offset\)\)$/ { v = NR }
		v && NR == v + 1 && /^\t\treturn false;$/ { v2 = 1 }
		/^\tif \(IS_DFS_SLAVE_WITH_RD\(rfctl\)$/ { d = NR }
		d && NR == d + 1 && /^\t    && !rtw_odm_dfs_domain_unknown\(rfctl_to_dvobj\(rfctl\)\)$/ { d2 = NR }
		d2 && NR == d2 + 1 && /^\t    && rtw_chset_is_chbw_non_ocp\(rfctl->channel_set, ch, bw, offset\)\)$/ { d3 = NR }
		d3 && NR == d3 + 1 && /^\t\treturn false;$/ { d4 = 1 }
		/^\treturn true;$/ { t = 1 }
		END { exit !(v2 && d4 && d > v && t) }' || {
		echo "rtw_mlme_ext.c: rtw_rfctl_chset_sta_chbw() must refuse a width the channel set in force does not have whole (rtw_rfctl_chset_is_chbw_valid()), and one with a channel in its non-occupancy time where the build detects radar as a DFS slave, as the capabilities of the association request do"
		bad=1
	}
	body "$mlme" '^static void rtw_chplan_iface_leave\(_adapter \*iface, enum rtw_ch_user user\)$' | code | awk '
		/^\tif \(rtw_cfg80211_stop_iface\(iface\)\)$/ { s = NR }
		s && NR == s + 1 && /^\t\treturn;$/ { r = NR }
		END { exit !r }' || {
		echo "rtw_mlme_ext.c: rtw_chplan_iface_leave() must have cfg80211 stop the interface where it can (its own leave, userspace told)"
		bad=1
	}
	body "$cfg" '^bool rtw_cfg80211_stop_iface\(_adapter \*adapter\)$' | code | grep -qx '		cfg80211_stop_iface(adapter_to_wiphy(adapter), adapter->rtw_wdev, GFP_KERNEL);' || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_stop_iface() must ask cfg80211_stop_iface() for the adapter's own wdev"
		bad=1
	}
	# a monitor injects only on a channel of the set in force; the word has two writers, each under setch_mutex
	body "$xmit" '^static int rtw_monitor_xmit_one\(struct sk_buff \*skb, struct net_device \*ndev\)$' | code | awk '
		/^\tif \(unlikely\(!READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)\)\)$/ { g = NR }
		g && NR == g + 1 && /^\t\tgoto fail;$/ { f = NR }
		/alloc_mgtxmitframe\(/ && !a { a = NR }
		END { exit !(f && a > f) }' || {
		echo "rtw_xmit.c: rtw_monitor_xmit_one() must refuse a frame while the chip is on a channel the plan in force lacks"
		bad=1
	}
	body "$wlan" '^void set_channel_bwmode\(_adapter \*padapter, unsigned char channel, unsigned char channel_offset, unsigned short bwmode\)$' | code | awk '
		/^\t_enter_critical_mutex_lock\(&\(adapter_to_dvobj\(padapter\)->setch_mutex\), NULL\);$/ { l = NR }
		/rtw_hal_set_chnl_bw\(padapter, / { h = NR }
		/^\tWRITE_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set,$/ { w = NR }
		w && NR == w + 1 && /^\t\t   rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), channel\)\);$/ { c = NR }
		/^\t_exit_critical_mutex\(&\(adapter_to_dvobj\(padapter\)->setch_mutex\), NULL\);$/ { u = NR }
		END { exit !(l && h > l && c > h && u > c) }' || {
		echo "rtw_wlan_util.c: set_channel_bwmode() must say, under setch_mutex and after it tuned, whether the chip's channel is in the set in force"
		bad=1
	}
	n=$(scode "$root/core" "$root/os_dep" "$root/hal" | grep 'oper_ch_in_set' | grep -Evc 'READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)')
	[ "$n" = 2 ] || {
		echo "the word of the chip's channel (oper_ch_in_set) is written in $n places, want 2 (set_channel_bwmode() and rtw_chplan_end_users())"
		bad=1
	}

	return $bad
}

# Negative tests: each plants one defect in a scratch tree; the audit must fail.
selftest() {
	tmp=$here/audit.tmp
	fail=0 total=0
	files="Makefile hal/phydm/phydm.mk include/drv_conf.h include/autoconf.h include/drv_types.h os_dep/linux/wifi_regd.c
		os_dep/linux/ioctl_cfg80211.c os_dep/linux/os_intfs.c os_dep/linux/ioctl_linux.c os_dep/linux/ioctl_mp.c os_dep/linux/usb_intf.c
		core/rtw_mlme_ext.c core/rtw_cmd.c core/rtw_ap.c core/rtw_mlme.c core/rtw_debug.c core/rtw_p2p.c core/rtw_recv.c core/rtw_rm.c core/rtw_tdls.c core/rtw_xmit.c core/rtw_wlan_util.c
		core/mesh/rtw_mesh.c hal/hal_com.c hal/hal_intf.c hal/hal_dm_acs.c hal/hal_halmac.c hal/rtl8814a/rtl8814a_hal_init.c"

	fresh() {
		rm -rf "$tmp" && mkdir -p "$tmp/os_dep/linux" "$tmp/hal/phydm" "$tmp/hal/rtl8814a" "$tmp/core/mesh" "$tmp/include" || exit 2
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
		elif audit "$tmp" >/dev/null 2>&1; then
			echo "MISSED   $1"
			fail=$((fail + 1))
		else
			echo "caught   $1"
		fi
	}

	# negt <name> <perl substitution over the table> <file> <perl substitution over it>: a changed table over a
	# changed tree that agree with each other in everything but the rule under test
	negt() {
		total=$((total + 1))
		fresh
		cp "$here/table" "$tmp/table" || exit 2
		perl -0pi -e "$2" "$tmp/table"
		perl -0pi -e "$4" "$tmp/$3"
		table=$tmp/table
		if cmp -s "$here/table" "$tmp/table" || cmp -s "$here/../../$3" "$tmp/$3"; then
			echo "STALE    $1: a pattern does not match the table or $3"
			fail=$((fail + 1))
		elif audit "$tmp" >/dev/null 2>&1; then
			echo "MISSED   $1"
			fail=$((fail + 1))
		else
			echo "caught   $1"
		fi
		table=$here/table
	}

	pos() { # pos <name> <file> <perl substitution>: a change the audit must let through
		total=$((total + 1))
		fresh
		perl -0pi -e "$3" "$tmp/$2"
		if cmp -s "$here/../../$2" "$tmp/$2"; then
			echo "STALE    $1: the pattern does not match $2"
			fail=$((fail + 1))
		elif audit "$tmp" >/dev/null 2>&1; then
			echo "passed   $1"
		else
			echo "REFUSED  $1"
			fail=$((fail + 1))
		fi
	}

	fresh
	audit "$tmp" >/dev/null 2>&1 || { echo "the audit fails on an unchanged scratch tree"; rm -rf "$tmp"; exit 2; }

	r=os_dep/linux/wifi_regd.c
	neg "every channel is disabled before the flags are written" $r 's/(\t\t\tch = &sband->channels\[j\];\n)(\n\t\t\tin_set = passive = false;)/$1\t\t\tch->flags = IEEE80211_CHAN_DISABLED;\n$2/'
	neg "the flags are stored whether they change or not" $r 's/\t\t\tif \(ch->flags != flags\)\n\t\t\t\tch->flags = flags;/\t\t\tch->flags = flags;/'
	neg "the flags are not computed by the rule" $r 's/flags = kernel->flags \| rtw_regd_ch_flags\(rule\);/flags = in_set ? 0 : IEEE80211_CHAN_DISABLED;/'
	neg "the flags are computed from the channel set in place" $r 's/\tconst RT_CHANNEL_INFO \*set = rfctl->regd_set;/\tconst RT_CHANNEL_INFO *set = rfctl->channel_set;/'
	neg "the writer of one wiphy's flags takes its own copy of the set" $r 's/(\tu32 flags;\n\n)/$1\tnum = rtw_rfctl_chset_snapshot(rfctl, rfctl->regd_set);\n/'
	neg "the work writes the flags without RTNL" $r 's/\trtnl_lock\(\);\n(\trtw_regd_apply_flags\(rfctl_to_dvobj\(rfctl\), NULL\);\n)/$1/'
	neg "the work fetches the primary's wiphy before RTNL and hands it over as the notifier's" $r 's/(\tstruct rf_ctl_t \*rfctl = container_of\(work, struct rf_ctl_t, regd_flags_work\);\n)(\n\trtnl_lock\(\);\n)\trtw_regd_apply_flags\(rfctl_to_dvobj\(rfctl\), NULL\);/$1\tstruct wiphy *wiphy = adapter_to_wiphy(dvobj_get_primary_adapter(rfctl_to_dvobj(rfctl)));\n$2\trtw_regd_apply_flags(rfctl_to_dvobj(rfctl), wiphy);/'
	neg "the work reads regd_flags_off itself" $r 's/(\n\trtnl_lock\(\);\n)(\trtw_regd_apply_flags\(rfctl_to_dvobj\(rfctl\), NULL\);\n)/$1\tif (!READ_ONCE(rfctl->regd_flags_off))\n\t$2/'
	neg "the walk does not ask whether a wiphy may follow" $r 's/\t\tif \(!wiphy \|\| !rtw_regd_flags_may_follow\(off, wiphy->registered\)\)\n\t\t\tcontinue;\n/\t\tif (!wiphy)\n\t\t\tcontinue;\n/'
	neg "the walk does not ask whether the wiphy is going away" $r 's/rtw_regd_flags_may_follow\(off, wiphy->registered\)/rtw_regd_flags_may_follow(false, wiphy->registered)/'
	neg "the walk fetches a wiphy while the work is off" $r 's/\tfor \(i = 0; !off && i < dvobj->iface_nums/\tfor (i = 0; i < dvobj->iface_nums/'
	neg "the walk reads a wiphy that is gone" $r 's/\t\tif \(!wiphy \|\| !rtw_regd_flags_may_follow/\t\tif (!rtw_regd_flags_may_follow/'
	neg "the walk reads past the slots of the interfaces" $r 's/ && i < dvobj->iface_nums && i < CONFIG_IFACE_NUMBER; i\+\+\) \{/ \&\& i < dvobj->iface_nums; i++) {/'
	neg "the walk names the primary's wiphy only" $r 's/\tfor \(i = 0; !off && i < dvobj->iface_nums.*?\n\t\}\n/\tif (!off)\n\t\tw[n++] = adapter_to_wiphy(dvobj_get_primary_adapter(dvobj));\n/s'
	neg "the walk names a wiphy twice" $r 's/\t\tfor \(k = 0; k < n && w\[k\] != wiphy; k\+\+\)\n\t\t\t;\n\t\tif \(k == n\)\n\t\t\tw\[n\+\+\] = wiphy;\n/\t\tw[n++] = wiphy;\n/'
	neg "the walk leaves out the notifier's wiphy" $r 's/\tif \(self\)\n\t\tw\[n\+\+\] = self;\n//'
	neg "the list of wiphys has no room for the notifier's" $r 's/\tstruct wiphy \*wiphys\[CONFIG_IFACE_NUMBER \+ 1\];/\tstruct wiphy *wiphys[CONFIG_IFACE_NUMBER];/'
	neg "the flags are written when the walk names no wiphy" $r 's/\tif \(!n\)\n\t\treturn;\n//'
	neg "a copy of the set is taken for each wiphy" $r 's/(\tnum = rtw_rfctl_chset_snapshot_plan\(rfctl, rfctl->regd_set, &plan\);\n)(\tfor \(i = 0; i < n; i\+\+\)\n)(\t\trtw_regd_flags_write\(wiphys\[i\], rfctl, num\);\n)/$2\t{\n\t$1$3\t}\n/'
	neg "the copy for every wiphy is taken outside regd_mutex" $r 's/(\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);\n)(\tnum = rtw_rfctl_chset_snapshot_plan\(rfctl, rfctl->regd_set, &plan\);\n)/$2$1/'
	neg "the flags of every wiphy are written after regd_mutex is let go" $r 's/(\tfor \(i = 0; i < n; i\+\+\)\n\t\trtw_regd_flags_write\(wiphys\[i\], rfctl, num\);\n)(\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);\n)/$2$1/'
	neg "the setup writes its flags outside regd_mutex" $r 's/\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);\n(\tnum = rtw_rfctl_chset_snapshot\(rfctl, rfctl->regd_set\);\n\trtw_regd_flags_write\(wiphy, rfctl, num\);\n)\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);\n/$1/'
	neg "the setup walks the wiphys of the device" $r 's/(\tu8 num;\n\n)(\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);\n\tnum = rtw_rfctl_chset_snapshot\(rfctl, rfctl->regd_set\);\n)/$1\tstruct wiphy *w[CONFIG_IFACE_NUMBER + 1];\n\n\trtw_regd_wiphys(wiphy_to_dvobj(wiphy), wiphy, w);\n$2/'
	neg "the setup writes the flags of every wiphy of the device" $r 's/\trtw_regd_apply_flags_setup\(wiphy\);\n\}/\trtw_regd_apply_flags(wiphy_to_dvobj(wiphy), wiphy);\n}/'
	neg "the notifier reads the kernel outside regd_mutex" $r 's/\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);\n(\trtw_regd_kernel_read\(wiphy, request->initiator\);\n)/$1\t_enter_critical_mutex_lock(&rfctl->regd_mutex, NULL);\n/'
	neg "the notifier writes the flags under regd_mutex, which the writer takes" $r 's/(\trtw_regd_kernel_read\(wiphy, request->initiator\);\n)(\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);\n)(\trtw_regd_apply_flags\(wiphy_to_dvobj\(wiphy\), wiphy\);\n)/$1$3$2/'
	neg "the copy of the set is named by another function" $r 's/(void rtw_regd_flags_follow\(struct rf_ctl_t \*rfctl\)\n\{\n)/$1\tmemset(rfctl->regd_set, 0, sizeof(rfctl->regd_set));\n/'
	neg "what the kernel allows is named by another function" $r 's/(void rtw_regd_flags_follow\(struct rf_ctl_t \*rfctl\)\n\{\n)/$1\tmemset(rfctl->regd_kernel, 0, sizeof(rfctl->regd_kernel));\n/'
	neg "regd_mutex is not made" $r 's/\t_rtw_mutex_init\(&rfctl->regd_mutex\);\n//'
	neg "regd_mutex is not freed" core/rtw_mlme_ext.c 's/\t_rtw_mutex_free\(&rfctl->regd_mutex\);\n//'
	neg "regd_mutex is freed while the work may still run" core/rtw_mlme_ext.c 's/(\trtw_regd_flags_stop\(rfctl\);\n)(\t_rtw_mutex_free\(&rfctl->regd_mutex\);\n)/$2$1/'
	neg "the notifier takes RTNL, which cfg80211 holds" $r 's/(\n\trtw_regd_apply_flags\(wiphy_to_dvobj\(wiphy\), wiphy\);\n\}\n\n#if \(LINUX_VERSION_CODE < KERNEL_VERSION\(3, 9, 0\)\))/\n\trtnl_lock();$1/'
	neg "the stop does not wait for the work" $r 's/\tcancel_work_sync\(&rfctl->regd_flags_work\);\n//'
	neg "the stop waits for the work but leaves it on" $r 's/\tWRITE_ONCE\(rfctl->regd_flags_off, 1\);\n//'
	neg "the work is turned on again elsewhere" $r 's/(void rtw_regd_flags_follow\(struct rf_ctl_t \*rfctl\)\n\{\n)/$1\tWRITE_ONCE(rfctl->regd_flags_off, 0);\n/'

	c=os_dep/linux/ioctl_cfg80211.c
	neg "the flags are written from os_dep, outside wifi_regd.c" $c 's/(\nvoid rtw_cfg80211_dev_res_unregister\(struct dvobj_priv \*dvobj\)\n\{\n)/$1\trtw_regd_apply_flags(dvobj_to_wiphy(dvobj));\n/'
	pos "RTNL taken in the single-wiphy resource unregister, which is not built" $c 's/(\trtw_wiphy_unregister\(dvobj_to_wiphy\(dvobj\)\);)/\trtnl_lock();\n$1/'

	neg "the unregister of an adapter's netdev, which the device stop calls, holds RTNL" os_dep/linux/os_intfs.c 's/(\n\trtw_wiphy_unregister\(adapter_to_wiphy\(adapter\)\);\n#endif)/\n\trtnl_lock();$1/'
	neg "the teardown keeps RTNL from closing the interfaces into its unregister loop" os_dep/linux/os_intfs.c 's/(\tdvobj->ndevs_closed = 1;\n)\tif \(rtnl_lock_needed\)\n\t\trtnl_unlock\(\);\n/$1/'
	neg "the teardown takes RTNL again before its unregister loop" os_dep/linux/os_intfs.c 's/(\tdvobj->ndevs_closed = 1;\n\tif \(rtnl_lock_needed\)\n\t\trtnl_unlock\(\);\n)/$1\trtnl_lock();\n/'
	pos "RTNL taken only where one wiphy is shared, which is not built" $c 's/(\t\t\tRTW_INFO\(FUNC_NDEV_FMT" unregister ndev\\n")/\t\t\trtnl_lock();\n$1/'

	m=core/rtw_mlme_ext.c
	neg "the handler writes the flags itself, in the command thread" $m 's/\trtw_regd_flags_follow\(rfctl\);\n/\trtw_regd_apply_flags(adapter_to_wiphy(padapter));\n/'
	neg "the handler leaves the flags on the plan before" $m 's/\trtw_regd_flags_follow\(rfctl\);\n//'
	neg "the handler fills the channel set in place" $m 's/\trtw_rfctl_chset_publish\(rfctl, gen\);\n/\trfctl->max_chan_nums = init_channel_set(padapter, rfctl->ChannelPlan, rfctl->channel_set);\n\trtw_rfctl_chset_publish(rfctl, gen);\n/'
	neg "the handler names the plan before the next set could be built" $m 's/(\tgen = rtw_rfctl_chset_build\(padapter, [^\n]*\n\tif \(!gen\)\n\t\treturn H2C_CMD_FAIL;\n\n)(\trfctl->country_ent = [^\n]*\n\trfctl->ChannelPlan = [^\n]*\n\n)/$2$1/'
	neg "the work is not stopped where the RF state is torn down" $m 's/\trtw_regd_flags_stop\(rfctl\);\n//'
	neg "the publish copies the set outside the lock" $m 's/(void rtw_rfctl_chset_publish\(struct rf_ctl_t \*rfctl, struct rtw_chset_gen \*gen\)\n\{\n\t_irqL irqL;\n\n)\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(.*?)\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n/$1$2/s'
	neg "the publish frees the next set under the lock" $m 's/(\trfctl->reg_plan = RTW_REGD_PLAN_UNNAMED;[^\n]*\n)(\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n)\n(\trtw_mfree\(\(u8 \*\)gen, sizeof\(\*gen\)\);\n)/$1$3$2/'
	neg "the beacon of a scan flips a channel to active outside the lock" $m 's/(\t\t\/\* the search and the entry it finds are of one channel set only under its lock \(drv_types\.h\) \*\/\n)\t\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\t\tch_set_idx = rtw_chset_search_ch\(rfctl->channel_set, bss_ch\);\n)/$1$2\t\t_enter_critical_bh(&rfctl->chset_lock, &irqL);\n/'
	neg "the beacon of a scan prints under the lock" $m 's/(\t\t\t\trfctl->channel_set\[ch_set_idx\]\.ScanType = SCAN_ACTIVE;\n)/$1\t\t\t\tRTW_INFO("active\\n");\n/'
	neg "a reader outside the command thread reads the set without the lock" $m 's/(bool rtw_rfctl_chset_has_ch\(struct rf_ctl_t \*rfctl, u32 ch\)\n\{\n\t_irqL irqL;\n\tbool has;\n\n)\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\thas = [^\n]*\n)\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n/$1$2/'
	neg "a statement that starts with a dereference reads the set behind the lock" $m 's/(u8 rtw_rfctl_chset_snapshot\(struct rf_ctl_t \*rfctl, RT_CHANNEL_INFO \*out\)\n.*?\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n)/$1\t*out = rfctl->channel_set[0];\n/s'
	neg "a use of the set behind a comment on its line, outside the lock" $m 's/(bool rtw_rfctl_chset_has_ch\(struct rf_ctl_t \*rfctl, u32 ch\)\n.*?\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n)/$1\t\/* once more *\/ has = rtw_chset_search_ch(rfctl->channel_set, ch) >= 0;\n/s'
	neg "a macro of a source file reads the set" $m 's/(\nbool rtw_rfctl_chset_has_ch\(struct rf_ctl_t \*rfctl, u32 ch\)\n)/\n#define RTW_RFCTL_FIRST_CH(rfctl) ((rfctl)->channel_set[0].ChannelNum)\n$1/'
	neg "the word of the set's plan is read behind the lock" $m 's/(\t\*plan = rfctl->reg_plan;\n)(\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n)/$2$1/'
	neg "the word of the set's plan is written without the lock" $m 's/\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\trfctl->reg_plan = plan;\n)\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n/$1/'
	neg "a step of the scan takes the lock, and its row says it needs none" $m 's/(\t\t\tch_set_idx = rtw_chset_search_ch\(rfctl->channel_set, ch->hw_value\);\n)/\t\t\t_enter_critical_bh(&rfctl->chset_lock, &irqL);\n$1\t\t\t_exit_critical_bh(&rfctl->chset_lock, &irqL);\n/'
	neg "a new function reads the channel set and is in no row" $m 's/(\nbool rtw_rfctl_chset_has_ch\(struct rf_ctl_t \*rfctl, u32 ch\)\n)/\nu8 rtw_rfctl_first_ch(struct rf_ctl_t *rfctl)\n{\n\treturn rfctl->channel_set[0].ChannelNum;\n}\n$1/'
	neg "a function of a row is gone" $m 's/\nu8 rtw_rfctl_chset_snapshot\(struct rf_ctl_t \*rfctl, RT_CHANNEL_INFO \*out\)\n/\nu8 rtw_rfctl_chset_copy(struct rf_ctl_t *rfctl, RT_CHANNEL_INFO *out)\n/'
	neg "a scan steps on a channel the set in force does not have" $m 's/\t\t\tif \(step != RTW_SCAN_STEP_SKIP\)\n\t\t\t\tbreak;\n\t\t\tss->channel_idx\+\+;\n/\t\t\tbreak;\n/'
	neg "a P2P scan steps on a channel the set in force does not have" $m 's/\t\t\tif \(p2p_step != RTW_SCAN_STEP_SKIP\) \{/\t\t\tif (1) {/'
	neg "a P2P scan probes a channel the set scans passively" $m 's/\t\t\t\tscan_type = p2p_step == RTW_SCAN_STEP_PASSIVE \? SCAN_PASSIVE : SCAN_ACTIVE;/\t\t\t\tscan_type = SCAN_ACTIVE;/'
	neg "the choice of an AP's channel copies the set into memory it allocates" $m 's/\tchset = rfctl->choose_chset;\n/\tchset = rtw_malloc(sizeof(RT_CHANNEL_INFO) * MAX_CHANNEL_NUM);\n\tif (!chset)\n\t\treturn _FALSE;\n/'
	neg "two choices of an AP's channel fill the device's copy at once" $m 's/\t_enter_critical_mutex_lock\(&rfctl->choose_chset_mutex, NULL\);\n//'
	neg "the choice of an AP's channel reads the copy after another choice may refill it" $m 's/\t_exit_critical_mutex\(&rfctl->choose_chset_mutex, NULL\);\n//; s/(\tchset_num = rtw_rfctl_chset_snapshot\(rfctl, chset\);\n)/$1\t_exit_critical_mutex(&rfctl->choose_chset_mutex, NULL);\n/'
	neg "the choice of an AP's channel gives up when its wait for the copy is interrupted" $m 's/\t_enter_critical_mutex_lock\(&rfctl->choose_chset_mutex, NULL\);\n/\tif (_enter_critical_mutex(&rfctl->choose_chset_mutex, NULL))\n\t\treturn _FALSE;\n/'
	neg "the choice of an AP's channel returns holding the copy" $m 's/(\tchset_num = rtw_rfctl_chset_snapshot\(rfctl, chset\);\n)/$1\tif (!chset_num)\n\t\treturn _FALSE;\n/'
	neg "the mutex of the AP channel copy is never made" $m 's/\t_rtw_mutex_init\(&rfctl->choose_chset_mutex\);\n//'
	neg "the mutex of the AP channel copy is never freed" $m 's/\t_rtw_mutex_free\(&rfctl->choose_chset_mutex\);\n//'
	neg "the operating channel of an invitation is scanned as it came" $m 's/(\t\tif \(pwdinfo->rx_invitereq_info\.scan_op_ch_only\) \{\n)/$1\t\t\tscan_ch = pwdinfo->rx_invitereq_info.operation_ch[ss->channel_idx];\n/'
	neg "a step of the scan goes by the scan type of its start" $m 's/scan_type = step == RTW_SCAN_STEP_PASSIVE \? SCAN_PASSIVE : SCAN_ACTIVE;/scan_type = (ch->flags & RTW_IEEE80211_CHAN_PASSIVE_SCAN) ? SCAN_PASSIVE : SCAN_ACTIVE;/'
	neg "a step of the scan does not ask the set in force for the scan type" $m 's/\t\t\t\tch_set_idx >= 0 && rfctl->channel_set\[ch_set_idx\]\.ScanType == SCAN_PASSIVE,\n/\t\t\t\tfalse,\n/'

	c=os_dep/linux/ioctl_cfg80211.c
	neg "the work still runs when the wiphy is unregistered" $c 's/\trtw_regd_flags_stop\(dvobj_to_rfctl\(wiphy_to_dvobj\(wiphy\)\)\);\n//'
	neg "the slot of the wiphy is emptied outside RTNL" $c 's/(\tif \(rtnl_lock_needed\)\n\t\trtnl_lock\(\);\n)\t\*slot = NULL;\n(\tif \(rtnl_lock_needed\)\n\t\trtnl_unlock\(\);\n)/$1$2\t*slot = NULL;\n/'
	neg "the wiphy is freed before its slot is emptied" $c 's/(\tu8 rtnl_lock_needed = rtw_rtnl_lock_needed\(dvobj\);\n\n)(\tif \(rtnl_lock_needed\)\n\t\trtnl_lock\(\);\n\t\*slot = NULL;\n\tif \(rtnl_lock_needed\)\n\t\trtnl_unlock\(\);\n)\n\trtw_wiphy_free\(wiphy\);\n/$1\trtw_wiphy_free(wiphy);\n$2/'
	neg "RTNL is taken inside a cfg80211 op that holds it" $c 's/\tu8 rtnl_lock_needed = rtw_rtnl_lock_needed\(dvobj\);/\tu8 rtnl_lock_needed = 1;/'
	neg "the netdev's wiphy is freed without letting go of it under RTNL" $c 's/\trtw_cfg80211_wiphy_put\(adapter_to_dvobj\(adapter\), &adapter->wiphy\);\n(#endif\n\}\n\nint rtw_cfg80211_ndev_res_register)/\trtw_wiphy_free(adapter_to_wiphy(adapter));\n\tadapter->wiphy = NULL;\n$1/'
	neg "a wiphy the wdev could not get is freed without letting go of it under RTNL" $c 's/\tif \(ret != _SUCCESS\)\n\t\trtw_cfg80211_wiphy_put\(adapter_to_dvobj\(adapter\), &adapter->wiphy\);\n/\tif (ret != _SUCCESS) {\n\t\trtw_wiphy_free(wiphy);\n\t\tadapter->wiphy = NULL;\n\t}\n/'
	neg "a remain on channel is not held to the channel set" $c 's/\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), remain_ch\)\) \{/\tif (0) {/'
	neg "a monitor channel is not held to the channel set" $c 's/\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), target_channal\)\)\n\t\treturn -EINVAL;\n//'
	neg "a frame to send on a channel is not held to the channel set" $c 's/\t\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), tx_ch\)\) \{\n\t\t\tret = -EINVAL;\n\t\t\tgoto exit;\n\t\t\}\n//'
	neg "an IBSS is not held to the channel set" $c 's/\tif \(!rtw_rfctl_chset_can_beacon\(adapter_to_rfctl\(padapter\), rtw_freq2ch\(pch->center_freq\), CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE\)\) \{\n\t\tret = -EINVAL;\n\t\tgoto cancel_ps_deny;\n\t\}\n//'
	neg "an IBSS beacons on a channel the set scans passively" $c 's/rtw_rfctl_chset_can_beacon\(adapter_to_rfctl\(padapter\), rtw_freq2ch\(pch->center_freq\), CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE\)/rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), rtw_freq2ch(pch->center_freq))/'
	a=core/rtw_ap.c
	neg "an AP keeps a width the set does not let it beacon on" $a 's/\t\t\|\| !rtw_rfctl_chset_can_beacon\(rfctl, ch, \*bw, \*offset\)\n//'
	neg "an AP starts where the set does not let it beacon" $a 's/\tif \(!rtw_rfctl_chset_can_beacon\(rfctl, ch, \*bw, \*offset\)\) \{\n\t\tRTW_WARN\([^\n]*\n\t\tret = _FAIL;\n\t\tgoto exit;\n\t\}\n//'
	neg "an AP is only warned where the set does not let it beacon" $a 's/(\tif \(!rtw_rfctl_chset_can_beacon\(rfctl, ch, \*bw, \*offset\)\) \{\n\t\tRTW_WARN\([^\n]*\n)\t\tret = _FAIL;\n/$1/'
	m=core/rtw_mlme_ext.c
	neg "the beacon check reads the set without the lock" $m 's/\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\tcan = rtw_chset_chbw_can_beacon\()/$1/'
	neg "the beacon check asks the rule of the set on another set" $m 's/(\tcan = rtw_chset_chbw_can_beacon\(rfctl_to_dvobj\(rfctl\), )rfctl->channel_set,/$1rfctl->choose_chset,/'
	neg "the beacon check passes a channel past the first it refuses" $m 's/(\t\t\t& \(RTW_REGD_CH_DISABLED \| RTW_REGD_CH_NO_IR\)\)\)\n)\t\t\treturn false;\n/$1\t\t\tcontinue;\n/'
	neg "the beacon check lets a passive channel beacon" $m 's/\t\t\t& \(RTW_REGD_CH_DISABLED \| RTW_REGD_CH_NO_IR\)\)\)/\t\t\t& RTW_REGD_CH_DISABLED))/'
	neg "the beacon check passes a width channel the set lacks" $m 's/\t\tif \(idx < 0 \|\| \(rtw_chset_ch_rule/\t\tif ((rtw_chset_ch_rule/'
	neg "the beacon check asks only the control channel" $m 's/rtw_get_op_chs_by_cch_bw\(rtw_get_center_ch\(ch, bw, offset\), bw, &op_chs, &op_ch_num\)/rtw_get_op_chs_by_cch_bw(ch, CHANNEL_WIDTH_20, \&op_chs, \&op_ch_num)/'
	neg "the rule of the set drops radar detection" $m 's/(#ifdef CONFIG_DFS\n)\tdfs = rtw_is_dfs_ch\(ch\);\n(#endif\n#if defined\(CONFIG_DFS_MASTER\)\n\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)\n)/$1$2/'
	neg "the rule of the set ignores the DFS master" $m 's/(\tdfs = rtw_is_dfs_ch\(ch\);\n#endif\n#if defined\(CONFIG_DFS_MASTER\)\n)\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)\n\t\tpassive = dfs = false;\n/$1/'
	neg "the rule of the set clears radar detection with the DFS region unknown" $m 's/(\tdfs = rtw_is_dfs_ch\(ch\);\n#endif\n#if defined\(CONFIG_DFS_MASTER\)\n)\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)\n/$1\tif (1)\n/'
	neg "the rule of the set drops the passive mark of every channel once the DFS region is known" $m 's/\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)\n/\tif (!rtw_odm_dfs_domain_unknown(dvobj))\n/'

	d=core/rtw_cmd.c
	neg "the handler runs the change outside chplan_mutex" $m 's/(\tu8 res;\n\n)\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);\n/$1/'
	neg "a third way into the change" $d 's/\z/\nvoid rtw_chplan_elsewhere(_adapter *adapter, u8 *parm)\n{\n\tset_chplan_locked(adapter, parm);\n}\n/'
	neg "the thread says it runs outside chplan_mutex" $d 's/\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);\n(\tATOMIC_SET\(&\(pcmdpriv->cmdthd_running\), _TRUE\);\n)/$1/'
	neg "the thread says it stops outside chplan_mutex" $d 's/\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);\n(\tATOMIC_SET\(&\(pcmdpriv->cmdthd_running\), _FALSE\);\n)/$1/'
	neg "the flag of the thread is cleared elsewhere" $d 's/\z/\nvoid rtw_cmd_thread_gone(struct cmd_priv *pcmdpriv)\n{\n\tATOMIC_SET(&(pcmdpriv->cmdthd_running), _FALSE);\n}\n/'
	neg "the caller asks whether the thread runs before it takes chplan_mutex" $d 's/(\t\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);\n)(\t\twho = rtw_chplan_who\(rtw_cmd_thread_runs\(adapter\), taken_back\);\n)/$2$1/'
	neg "the caller queues the command after it let go of chplan_mutex" $d 's/(\t\tres = rtw_enqueue_cmd\(pcmdpriv, cmdobj\);\n)(\t\t_exit_critical_mutex\(&rfctl->chplan_mutex, NULL\);\n)/$2$1/'
	neg "the caller makes the change by the handler, which takes the mutex it holds" $d 's/H2C_SUCCESS == set_chplan_locked\(adapter, \(u8 \*\)parm\)\)/H2C_SUCCESS == set_chplan_hdl(adapter, (u8 *)parm))/'
	neg "the caller asks its own adapter whether the thread runs" $d 's/GET_PRIMARY_ADAPTER\(adapter\)->cmdpriv\.cmdthd_running/adapter->cmdpriv.cmdthd_running/'
	neg "the caller waits for its command by hand" $d 's/\t\tnext = rtw_cmd_wait\(adapter, cmdobj, &sctx, &taken_back\);\n/\t\trtw_sctx_wait(&sctx, __func__);\n\t\tnext = sctx.status == RTW_SCTX_DONE_SUCCESS ? RTW_CMD_MADE : RTW_CMD_NOT_MADE;\n/'
	neg "a command nobody runs is reported as not made" $d 's/\t\tif \(next == RTW_CMD_NOT_RUN\) \{/\t\tif (0) {/'
	neg "a request that took its command back queues it again" $d 's/next = rtw_cmd_wait\(adapter, cmdobj, &sctx, &taken_back\);/next = rtw_cmd_wait(adapter, cmdobj, \&sctx, NULL);/'
	neg "the caller makes the change where it gives up" $d 's/if \(who == RTW_CHPLAN_HERE && H2C_SUCCESS == set_chplan_locked/if (H2C_SUCCESS == set_chplan_locked/'
	neg "a monitor's channel is tuned without a second look at the set" core/rtw_mlme_ext.c 's/\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), set_ch_parm->ch\)\)\n\t\treturn H2C_PARAMETERS_ERROR;\n//'
	neg "a join goes to its BSS without a second look at the set" core/rtw_mlme_ext.c 's/\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), pnetwork->Configuration\.DSConfig\)\) \{\n\t\treport_join_res\(padapter, \(-4\), WLAN_STATUS_UNSPECIFIED_FAILURE\);\n\t\treturn H2C_SUCCESS;\n\t\}\n//'
	neg "an IBSS starts without a second look at the set" core/rtw_mlme_ext.c 's/\t\tif \(!\(pnetwork->Configuration\.DSConfig <= 0xff && rtw_rfctl_chset_can_beacon\([^\n]*\) \{\n\t\t\tret = H2C_PARAMETERS_ERROR;\n\t\t\tgoto ibss_post_hdl;\n\t\t\}\n//'
	neg "an IBSS starts on a channel the set scans passively" core/rtw_mlme_ext.c 's/rtw_rfctl_chset_can_beacon\(adapter_to_rfctl\(padapter\), \(u8\)pnetwork->Configuration\.DSConfig, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE\)/rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), pnetwork->Configuration.DSConfig)/'
	neg "an IBSS channel number past 255 is cut to one the set may have" core/rtw_mlme_ext.c 's/if \(!\(pnetwork->Configuration\.DSConfig <= 0xff && rtw_rfctl_chset_can_beacon/if (!(1 \&\& rtw_rfctl_chset_can_beacon/'
	neg "an AP or IBSS stays where the new set no longer lets it beacon" core/rtw_mlme_ext.c 's/\t\t\tin_set = rtw_rfctl_chset_can_beacon\(rfctl, ch, iface->mlmeextpriv\.cur_bwmode, iface->mlmeextpriv\.cur_ch_offset\);\n/\t\t\tin_set = rtw_rfctl_chset_has_ch(rfctl, ch);\n/'
	neg "an AP or IBSS is asked about its primary channel, not about its width" core/rtw_mlme_ext.c 's/(\t\t\tin_set = rtw_rfctl_chset_can_beacon\(rfctl, ch, )iface->mlmeextpriv\.cur_bwmode, iface->mlmeextpriv\.cur_ch_offset\);\n/${1}CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);\n/'
	neg "an AP or IBSS is asked about its width at the offset of a 20 MHz channel" core/rtw_mlme_ext.c 's/(\t\t\tin_set = rtw_rfctl_chset_can_beacon\(rfctl, ch, iface->mlmeextpriv\.cur_bwmode, )iface->mlmeextpriv\.cur_ch_offset\);\n/${1}HAL_PRIME_CHNL_OFFSET_DONT_CARE);\n/'
	neg "a station is held to where an AP may beacon" core/rtw_mlme_ext.c 's/\t\tif \(user == RTW_CH_USER_AP \|\| user == RTW_CH_USER_IBSS\) \{\n/\t\tif (user == RTW_CH_USER_AP || user == RTW_CH_USER_IBSS || user == RTW_CH_USER_STA) {\n/'
	neg "a station stays on its primary channel alone" core/rtw_mlme_ext.c 's/\t\t\tin_set = rtw_sta_width_in_plan\(rtw_rfctl_chset_has_ch\(rfctl, ch\), iface->mlmeextpriv\.cur_bwmode, whole\);\n/\t\t\tin_set = rtw_rfctl_chset_has_ch(rfctl, ch);\n/'
	neg "a join takes the width of the BSS whatever the set has" core/rtw_mlme_ext.c 's/\t\t\tpmlmeext->cur_bwmode = bw;\n//'
	neg "a join narrowed to 20 MHz keeps the offset of the wider link" core/rtw_mlme_ext.c 's/\t\t\tif \(bw == CHANNEL_WIDTH_20\)\n\t\t\t\tpmlmeext->cur_ch_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;\n//'
	neg "a join works its channel out before its width is narrowed" core/rtw_mlme_ext.c 's/(\trtw_adjust_chbw\(padapter, pmlmeext->cur_channel, &pmlmeext->cur_bwmode, &pmlmeext->cur_ch_offset\);\n)/$1\trtw_chk_start_clnt_join(padapter, \&u_ch, \&u_bw, \&u_offset);\n/'
	neg "the 80 MHz width is not asked about" core/rtw_mlme_ext.c 's/(\twhole\[CHANNEL_WIDTH_80\] = bw >= CHANNEL_WIDTH_80)\n\t\t&& rtw_rfctl_chset_sta_chbw\(rfctl, ch, CHANNEL_WIDTH_80, offset\);\n/$1;\n/'
	neg "the 40 MHz width is asked about as the 80 MHz one" core/rtw_mlme_ext.c 's/(&& rtw_rfctl_chset_sta_chbw\(rfctl, ch, )CHANNEL_WIDTH_40(, offset\);\n)/$1CHANNEL_WIDTH_80$2/'
	neg "a station's width is not asked of the channel set" core/rtw_mlme_ext.c 's/\tif \(!rtw_rfctl_chset_is_chbw_valid\(rfctl, ch, bw, offset\)\)\n\t\treturn false;\n(\tif \(IS_DFS_SLAVE_WITH_RD)/$1/'
	neg "a station's width in its non-occupancy time is taken" core/rtw_mlme_ext.c 's/\tif \(IS_DFS_SLAVE_WITH_RD\(rfctl\)\n[^\n]*\n[^\n]*\n\t\treturn false;\n(\treturn true;)/$1/'
	neg "a listen starts without a second look at the set" core/rtw_p2p.c 's/\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(adapter\), remain_ch\)\) \{\n\t\tret = H2C_PARAMETERS_ERROR;\n\t\tgoto exit;\n\t\}\n//'
	neg "a frame is sent without a second look at the set" os_dep/linux/ioctl_cfg80211.c 's/\tif \(!rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(adapter\), mgnt_parm->tx_ch\)\)\n\t\treturn H2C_PARAMETERS_ERROR;\n//'
	neg "a monitor channel the handler refused is reported as set" os_dep/linux/ioctl_cfg80211.c 's/\tif \(rtw_set_chbw_cmd\(padapter, target_channal, target_width, target_offset, RTW_CMDF_WAIT_ACK\) != _SUCCESS\)\n\t\treturn -EINVAL;\n/\trtw_set_chbw_cmd(padapter, target_channal, target_width, target_offset, RTW_CMDF_WAIT_ACK);\n/'
	neg "a listen the handler refused is reported ready" os_dep/linux/ioctl_cfg80211.c 's/\t\trtw_cfg80211_set_is_roch\(padapter, _FALSE\);\n\t\terr = -EFAULT;\n\t\tgoto exit;\n/\t\t;\n/'
	neg "the channel command answers success for a refused channel" core/rtw_cmd.c 's/\t\t\tres = rtw_cmd_wait\(padapter, pcmdobj, &sctx, NULL\) == RTW_CMD_MADE \? _SUCCESS : _FAIL;\n/\t\t\trtw_cmd_wait(padapter, pcmdobj, \&sctx, NULL);\n/'
	neg "a change of the plan leaves its users where they are" core/rtw_mlme_ext.c 's/\trtw_chplan_end_users\(padapter\);\n//'
	neg "the users are ended before the new set is in force" core/rtw_mlme_ext.c 's/(\trtw_rfctl_chset_publish\(rfctl, gen\);\n)/\trtw_chplan_end_users(padapter);\n$1/'
	neg "a listen on a removed channel goes on" core/rtw_mlme_ext.c 's/\t\t\t\tp2p_cancel_roch_cmd\(iface, 0, NULL, RTW_CMDF_DIRECTLY\);\n//'
	neg "an interface on a removed channel stays" core/rtw_mlme_ext.c 's/\t\t\trtw_chplan_iface_leave\(iface, user\);\n//'
	neg "the word of the chip's channel is written outside setch_mutex" core/rtw_mlme_ext.c 's/\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);\n(\tWRITE_ONCE\(rfctl->oper_ch_in_set)/$1/'
	neg "the driver stops the interface behind cfg80211's back" core/rtw_mlme_ext.c 's/\tif \(rtw_cfg80211_stop_iface\(iface\)\)\n\t\treturn;\n//'
	neg "a monitor injects on a channel the plan in force lacks" core/rtw_xmit.c 's/\tif \(unlikely\(!READ_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set\)\)\)\n\t\tgoto fail;\n//'
	neg "a tune does not say whether its channel is in the set" core/rtw_wlan_util.c 's/\tWRITE_ONCE\(adapter_to_rfctl\(padapter\)->oper_ch_in_set,\n\t\t   rtw_rfctl_chset_has_ch\(adapter_to_rfctl\(padapter\), channel\)\);\n//'
	neg "a third writer of the word of the chip's channel" core/rtw_xmit.c 's/\z/\nvoid rtw_oper_ch_any(_adapter *padapter)\n{\n\tWRITE_ONCE(adapter_to_rfctl(padapter)->oper_ch_in_set, 1);\n}\n/'
	neg "the proc file prints the plan outside chplan_mutex" $m 's/(\t\/\* the words of the plan, its TX power regd and its set, of one change[^\n]*\n)\t_enter_critical_mutex_lock\(&rfctl->chplan_mutex, NULL\);\n/$1/'
	neg "a reader tests the country of the plan and then uses it again" $m 's/rtw_rfctl_country_en_11ac\(rfctl\)/(!rfctl->country_ent || COUNTRY_CHPLAN_EN_11AC(rfctl->country_ent))/'
	neg "a scan resets the hidden BSS counters outside the lock" $m 's/(static void rtw_rfctl_chset_hidden_reset\(struct rf_ctl_t \*rfctl\)\n\{\n\t_irqL irqL;\n\tint i;\n\n)\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(.*?)\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n/$1$2/s'
	neg "a scan resets the hidden BSS counters itself" $m 's/\trtw_rfctl_chset_hidden_reset\(adapter_to_rfctl\(adapter\)\);\n/\t{\n\t\tRT_CHANNEL_INFO *chset = adapter_to_chset(adapter);\n\n\t\tfor (i = 0; i < MAX_CHANNEL_NUM; i++)\n\t\t\tchset[i].hidden_bss_cnt = 0;\n\t}\n/'

	neg "the chip info is read again while the adapter runs, and the plan of load time chosen again" $d 's/\z/\nvoid rtw_reread_chip_info(_adapter *padapter)\n{\n\trtw_hal_read_chip_info(padapter);\n}\n/'
	neg "the re-read of the MP test mode is built into every module" $d 's/(#ifdef CONFIG_RF_POWER_TRIM\n)(\t\t\tif \(!IS_HARDWARE_TYPE_8814A\(padapter\)[^\n]*\n[^\n]*\n\t\t\t\trtw_hal_read_chip_info\(padapter\);\n\t\t\t\}\n)(#endif \/\*CONFIG_RF_POWER_TRIM\*\/\n)(.*)\z/$1$3$4\n#ifdef CONFIG_RF_POWER_TRIM\nvoid rtw_reread_chip_info(_adapter *padapter)\n{\n\t\t\t\trtw_hal_read_chip_info(padapter);\n}\n#endif\n/s'
	neg "the plan of load time is chosen again by another caller" hal/hal_intf.c 's/\z/\nvoid rtw_hal_rechoose_plan(_adapter *adapter)\n{\n\thal_com_config_channel_plan(adapter, NULL, 0xff, 0xff, 0xff, _FALSE);\n}\n/'
	neg "a received frame walks the channel set under its lock again" core/rtw_recv.c 's/(\t\tATOMIC_INC\(&pmlmeext->sitesurvey_res\.rx_count\);\n)/$1\t{\n\t\tstruct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);\n\t\t_irqL irqL;\n\t\t_enter_critical_bh(\&rfctl->chset_lock, \&irqL);\n\t\trtw_chset_search_ch(rfctl->channel_set, 1);\n\t\t_exit_critical_bh(\&rfctl->chset_lock, \&irqL);\n\t}\n/'
	neg "the scan's frames are never added to the set" core/rtw_mlme_ext.c 's/\tsitesurvey_rx_count_flush\(padapter\);\n//'
	neg "the plan of load time is recorded again by another caller" hal/hal_intf.c 's/\z/\nvoid rtw_hal_rerecord_plan(_adapter *adapter)\n{\n\thal_com_record_channel_plan(adapter);\n}\n/'
	neg "the chip info is read again through the HAL function by another caller" hal/hal_intf.c 's/\z/\nvoid rtw_hal_reread_adapter_info(_adapter *padapter)\n{\n\tpadapter->hal_func.read_adapter_info(padapter);\n}\n/'
	neg "the MP test mode's object is built into every module" Makefile 's/ifeq \(\$\(CONFIG_MP_INCLUDED\), y\)\n(_OS_INTFS_FILES \+= os_dep\/linux\/ioctl_mp\.o\n)endif\n/$1/'

	neg "the P2P negotiation walks the set without the lock" core/rtw_p2p.c 's/\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\tfor \(i = 0; i < peer_ch_num; i\+\+\) \{\n)/$1/'
	neg "a debug write clears the counts without the lock" core/rtw_debug.c 's/\t\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\t\tfor \(i = 0; i < rfctl->max_chan_nums && rfctl->channel_set\[i\]\.ChannelNum != 0; i\+\+\)\n\t\t\trfctl->channel_set\[i\]\.rx_count = 0;\n)\t\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n/$1/'

	neg "802.11d is turned on with its reader outside the lock" include/autoconf.h 's/\z/\n#define CONFIG_80211D\n/'
	neg "the ACS code is turned on outside its conditionals" include/drv_conf.h 's/\z/\n#define CONFIG_RTW_ACS\n/'
	neg "DFS master is turned on" include/autoconf.h 's/\z/\n#define CONFIG_DFS_SLAVE_WITH_RADAR_DETECT\n/'
	neg "the MP test mode is passed whatever its switch says" Makefile 's/\nifeq \(\$\(CONFIG_MP_INCLUDED\), y\)\n(#MODULE_NAME[^\n]*\n)(ccflags-y \+= -DCONFIG_MP_INCLUDED\n)endif\n/\n$1$2/'
	neg "the MP test mode is on by default" Makefile 's/^CONFIG_MP_INCLUDED = n$/CONFIG_MP_INCLUDED = y/m'
	negt "a reader that one make variable builds is called not-built" 's/\z/not-built os_dep\/linux\/ioctl_linux.c rtw_mp_first_ch CONFIG_MP_INCLUDED\n/' os_dep/linux/ioctl_linux.c 's/\z/\n#ifdef CONFIG_MP_INCLUDED\nu8 rtw_mp_first_ch(struct rf_ctl_t *rfctl)\n{\n\treturn rfctl->channel_set[0].ChannelNum;\n}\n#endif\n/'
	negt "a symbol of a not-built row is defined under a make variable" 's/^fence CONFIG_RTW_MESH defines=0 makefile=none$/fence CONFIG_RTW_MESH defines=1 via=CONFIG_MP_INCLUDED makefile=none/m' include/autoconf.h 's/\z/\n#ifdef CONFIG_MP_INCLUDED\n#define CONFIG_RTW_MESH\n#endif\n/'
	neg "a TDLS setup frame counts the channels of the set without the lock" core/rtw_tdls.c 's/\tsup_ch_idx = rtw_rfctl_sup_ch\(adapter_to_rfctl\(adapter\), sup_ch\);\n/\tsup_ch_idx = 2 + 2 * adapter_to_rfctl(adapter)->max_chan_nums;\n/'
	neg "the TDLS best channel is chosen from the set in place" os_dep/linux/ioctl_linux.c 's/\tnum = rtw_rfctl_chset_snapshot\(rfctl, chset\);\n/\t_rtw_memcpy(chset, rfctl->channel_set, sizeof(rfctl->channel_set));\n\tnum = rfctl->max_chan_nums;\n/'
	neg "the Makefile turns mesh on" Makefile 's/\z/\nccflags-y += -DCONFIG_RTW_MESH\n/'
	neg "the Makefile builds the HalMAC code" Makefile 's/\z/\n8814au-y += hal\/hal_halmac.o\n/'
	neg "a makefile fragment builds the HalMAC code" hal/phydm/phydm.mk 's/\z/\n_HAL_INTFS_FILES += hal\/hal_halmac.o\n/'
	neg "a makefile fragment turns mesh on" hal/phydm/phydm.mk 's/\z/\nccflags-y += -DCONFIG_RTW_MESH\n/'
	neg "a makefile fragment passes the MP test mode past its switch" hal/phydm/phydm.mk 's/\z/\nccflags-y += -DCONFIG_MP_INCLUDED\n/'

	t=include/drv_types.h
	neg "a macro of a header reads the count of the set" $t 's/(#define adapter_to_chset\(adapter\) \(adapter_to_rfctl\(\(adapter\)\)->channel_set\)\n)/$1#define adapter_to_chset_num(adapter) (adapter_to_rfctl((adapter))->max_chan_nums)\n/'
	neg "adapter_to_chset() is another expression" $t 's/#define adapter_to_chset\(adapter\) \(adapter_to_rfctl\(\(adapter\)\)->channel_set\)\n/#define adapter_to_chset(adapter) (\&adapter_to_rfctl((adapter))->channel_set[0])\n/'

	# what the kernel allows, narrowed by the set
	r=os_dep/linux/wifi_regd.c
	neg "the flags are the set's alone: the kernel's domain is dropped" $r 's/rtw_regd_ch_narrow\(kernel->rule, /rtw_regd_ch_narrow(0, /'
	neg "the bandwidth limits cfg80211 computed are dropped" $r 's/flags = kernel->flags \| rtw_regd_ch_flags/flags = rtw_regd_ch_flags/'
	neg "the set widens the kernel" $r 's/rtw_regd_ch_narrow\(kernel->rule, (rtw_chset_ch_rule\(dvobj, ch->hw_value, in_set, passive\))\)/$1/'
	neg "every channel is read as the first one of the kernel's" $r 's/\t\t\tkernel = rtw_regd_kernel_at\(rfctl, idx\);/\t\t\tkernel = rtw_regd_kernel_at(rfctl, 0);/'
	neg "the notifier does not read what the kernel allows" $r 's/\trtw_regd_kernel_read\(wiphy, request->initiator\);\n//'
	neg "the work reads the kernel's domain itself" $r 's/(\n\trtnl_lock\(\);\n)/$1\trtw_regd_kernel_read(wiphy, NL80211_REGDOM_SET_BY_USER);\n/'
	neg "the core's request is taken as the kernel's domain" $r 's/\tbool kernel = initiator == NL80211_REGDOM_SET_BY_USER \|\| initiator == NL80211_REGDOM_SET_BY_COUNTRY_IE;/\tbool kernel = true;/'
	neg "the three flags are taken from cfg80211's word, with the plan of load time in them" $r 's/k->flags = ch->flags & ~rtw_regd_ch_flags_own\(\);/k->flags = ch->flags;/'
	neg "the driver's own flags miss RADAR" $r 's/ \| RTW_REGD_CH_RADAR \| RTW_REGD_CH_NO_HT40\);/ | RTW_REGD_CH_NO_HT40);/'
	neg "a channel the domain has no rule for stays enabled" $r 's/k->rule = err \? rtw_regd_kernel_ch_rule\(false, false, false\) : rule;/k->rule = err ? 0 : rule;/'
	neg "a country IE without the band is read as none" $r 's/kernel && !err, err == -ERANGE\)\) \{/kernel \&\& !err, false)) {/'
	neg "the kernel's word is left from the request before" $r 's/\t\t\t\tk->flags = 0;\n\t\t\t\tk->rule = 0;\n//'
	neg "the domain's NO_IR is not read" $r 's/\tno_ir = NL80211_RRF_NO_IR_ALL;/\tno_ir = 0;/'
	neg "the domain's DFS is not read" $r 's/\(reg_rule->flags & NL80211_RRF_DFS\) != 0\);/false);/'
	neg "the domain is not the kernel's" $r 's/\treg_rule = freq_reg_info\(wiphy, MHZ_TO_KHZ\(ch->center_freq\)\);/\treg_rule = freq_reg_info(wiphy, ch->center_freq);/'
	neg "another file writes what the kernel allows" core/rtw_mlme_ext.c 's/(\n\trtw_regd_flags_init\(rfctl\);\n)/$1\tmemset(rfctl->regd_kernel, 0, sizeof(rfctl->regd_kernel));\n/'
	# the 40 MHz bits: cfg80211's are derived from the plan of load time; the driver derives them from the set in force
	neg "cfg80211's 40 MHz bits are kept, with the plan of load time in them" $r 's/ \| RTW_REGD_CH_NO_HT40\);/);/'
	neg "the 40 MHz bits are not derived again" $r 's/if \(kernel->ht40 && idx < ARRAY_SIZE\(shown\)\) \{/if (0) {/'
	neg "the walk does not go on from each channel's bits" $r 's/\t\t\t\tshown\[idx\] = rule;\n//'
	neg "a channel is its own neighbor below" $r 's/ch->center_freq - 20\),/ch->center_freq),/'
	neg "the bits are derived where the kernel's domain is not in force" $r 's/k->ht40 = 0;/k->ht40 = 1;/'
	neg "the bits are not derived where the kernel's domain is in force" $r 's/k->ht40 = 1;/k->ht40 = 0;/'
	neg "the rule's own 40 MHz word is dropped" $r 's/\t\*rule \|= rtw_regd_kernel_ch_ht40\([^;]*;\n//'
	neg "an automatic width is taken as the rule's maximum" $r 's/\t\treturn reg_rule->freq_range\.end_freq_khz - reg_rule->freq_range\.start_freq_khz;\n//'
	neg "the rule's NO_HT40MINUS is not read" $r 's/return \(reg_rule->flags & NL80211_RRF_NO_HT40MINUS\) != 0;/return false;/'
	neg "the rule's NO_HT40PLUS is not read" $r 's/return \(reg_rule->flags & NL80211_RRF_NO_HT40PLUS\) != 0;/return false;/'
	neg "the 40 MHz bits are not written as flags" $r 's/\tif \(rule & RTW_REGD_CH_NO_HT40PLUS\)\n\t\tflags \|= IEEE80211_CHAN_NO_HT40PLUS;\n//'
	neg "a neighbor past the table is read" $r 's/return base \+ j < n \? shown\[base \+ j\] : RTW_REGD_CH_DISABLED;/return shown[base + j];/'

	rm -rf "$tmp"
	echo "chplan-change-test audit: $((total - fail)) of $total negative tests caught"
	[ "$fail" -eq 0 ]
}

if [ "${1:-}" = "--selftest" ]; then
	selftest
	exit $?
fi

ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
if audit "$ROOT"; then
	echo "chplan-change-test audit: the wiphy's flags are written under RTNL once per channel, the channel set changes in one step under its lock, and every reader of it is in its class"
else
	echo "chplan-change-test audit: FAILED"
	exit 1
fi
