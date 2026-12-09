#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail (the
# give-up sites the same way, below). A mutant that survives means that
# rule is not tested; a pattern that no longer matches the source is an
# error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
osdep=${OSDEP:-../../os_dep/linux}
file=rtw_sec_epoch.h
tmp=mutant.tmp
fail=0 total=0

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if "$tmp/t" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

mutant "a queued reset is not owed" \
	's/e->reset_owed = 1;/e->reset_owed = 0;/'
mutant "a reset clears whatever number it was queued under" \
	's/if \(stamp != e->gen\)\n\t\treturn 0;\n//'
mutant "a reset clears only under another number" \
	's/if \(stamp != e->gen\)/if (stamp == e->gen)/'
mutant "a reset that ran is still owed" \
	's/(stamp != e->gen\)\n\t\treturn 0;\n)\te->reset_owed = 0;\n/$1/'
mutant "a stale reset takes what a newer one owes" \
	's/if \(stamp != e->gen\)\n\t\treturn 0;/if (stamp != e->gen) {\n\t\te->reset_owed = 0;\n\t\treturn 0;\n\t}/'
mutant "a reset queued inside a connect's writes clears them" \
	's/return e->writes_open \? e->gen - 1 : e->gen;/return e->gen;/'
mutant "every queued reset is void" \
	's/return e->writes_open \? e->gen - 1 : e->gen;/return e->gen - 1;/'
mutant "a connect does not move the number" \
	's/(int owed = e->reset_owed;\n\n\te->reset_owed = 0;\n\te->writes_open = 1;\n)\te->gen\+\+;\n/$1/'
mutant "a connect does not run the reset that is owed" \
	's/return owed;/return 0;/'
mutant "a connect clears with nothing owed" \
	's/return owed;/return 1;/'
mutant "a reset the connect ran is still owed" \
	's/(int owed = e->reset_owed;\n\n)\te->reset_owed = 0;\n/$1/'
mutant "a connect's settings do not wait for their join" \
	's/\te->writes_open = 1;\n//'
mutant "a setting written one request at a time never begins a connect" \
	's/if \(e->writes_open\)\n\t\treturn 0;\n\treturn rtw_sec_connect_begin\(e\);/return 0;/'
mutant "every setting written begins a connect and runs what is owed" \
	's/if \(e->writes_open\)\n\t\treturn 0;\n(\treturn rtw_sec_connect_begin\(e\);)/$1/'
mutant "a join asked for does not move the number" \
	's/(!e->writes_open;\n\n\te->reset_owed = 0;\n)\te->gen\+\+;\n/$1/'
mutant "a join asked for leaves the reset owed" \
	's/(!e->writes_open;\n\n)\te->reset_owed = 0;\n/$1/'
mutant "a join the user asks for never clears" \
	's/int clear = by_user && e->reset_owed && !e->writes_open;/int clear = 0;/'
mutant "a join the driver asks for clears" \
	's/int clear = by_user && /int clear = /'
mutant "a join the user asks for clears with nothing owed" \
	's/int clear = by_user && e->reset_owed && /int clear = by_user && /'
mutant "a join the user asks for clears a connect's settings" \
	's/ && !e->writes_open;/;/'
mutant "a join issued does not move the number" \
	's/(\te->writes_open = 0;\n)\te->gen\+\+;\n/$1/'
mutant "a join issued leaves the reset owed" \
	's/(rtw_sec_join_issued\(struct rtw_sec_epoch \*e\)\n\{\n)\te->reset_owed = 0;\n/$1/'
mutant "a join issued leaves the connect's writes open" \
	's/\te->writes_open = 0;\n//'
mutant "a join issued is not remembered" \
	's/\te->join_gen = e->gen;\n//'
mutant "a failed join clears whatever is in place" \
	's/if \(e->join_gen != e->gen\)\n\t\treturn 0;\n//'
mutant "a failed join clears only newer settings" \
	's/if \(e->join_gen != e->gen\)/if (e->join_gen == e->gen)/'
mutant "a failed join that cleared leaves the reset owed" \
	's/(e->join_gen != e->gen\)\n\t\treturn 0;\n)\te->reset_owed = 0;\n/$1/'
mutant "a connect that gave up leaves its settings waiting" \
	's/(static inline int rtw_sec_connect_abandoned\(struct rtw_sec_epoch \*e\)\n\{\n\tif \(!e->writes_open\)\n\t\treturn 0;\n)\te->writes_open = 0;\n/$1/'
mutant "a connect that gave up clears nothing" \
	's/(\te->writes_open = 0;\n\te->reset_owed = 0;\n)\treturn 1;/$1\treturn 0;/'
mutant "a connect that gave up leaves a reset owed" \
	's/\te->writes_open = 0;\n\te->reset_owed = 0;\n\treturn 1;/\te->writes_open = 0;\n\treturn 1;/'
mutant "giving up clears with no connect writing" \
	's/\tif \(!e->writes_open\)\n\t\treturn 0;\n\te->writes_open = 0;/\te->writes_open = 0;/'
mutant "a join without a BSS ends a newer connect too" \
	's/\tif \(e->ask_gen != e->gen\)\n\t\treturn 0;\n//'
mutant "a join without a BSS never ends its connect" \
	's/return rtw_sec_connect_abandoned\(e\);/return 0;/'
mutant "a join asked for is not remembered" \
	's/\te->ask_gen = e->gen;\n//'

# The places that give a request's settings up (make giveup-sites) are
# checked in a scratch copy of ioctl_cfg80211.c the same way. The ones that
# keep the count of 6 prove each site is checked where it is, not counted.
site_mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$osdep/ioctl_cfg80211.c" "$tmp"/
	perl -0pi -e "$subst" "$tmp/ioctl_cfg80211.c"
	if cmp -s "$osdep/ioctl_cfg80211.c" "$tmp/ioctl_cfg80211.c"; then
		echo "STALE    $name: the pattern does not match ioctl_cfg80211.c"
		fail=$((fail + 1))
		return
	fi
	if make -s OSDEP="$tmp" giveup-sites >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

site_mutant "an IBSS join keeps the settings it wrote when a static WEP key is refused" \
	's/(\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);\n\tif \(ret\) \{\n)\t\trtw_sec_assoc_abandoned\(padapter\);\n/$1/'
site_mutant "an IBSS join gives its settings up before its static WEP keys go in (count kept)" \
	's/(\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);\n\tif \(ret\) \{\n)\t\trtw_sec_assoc_abandoned\(padapter\);\n/\trtw_sec_assoc_abandoned(padapter);\n$1/'
site_mutant "the give-up of a refused static WEP key moves to the connect (count kept)" \
	's/(\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);\n\tif \(ret\) \{\n)\t\trtw_sec_assoc_abandoned\(padapter\);\n(.*\tif \(ret < 0 && sec_begun\)\n\t\trtw_sec_assoc_abandoned\(padapter\);\n)/$1$2\t\trtw_sec_assoc_abandoned(padapter);\n/s'
site_mutant "an IBSS join keeps the settings it wrote when its join cannot be started" \
	's/(_FALSE\) \{\n\t\t\/\* no join will follow the settings written above: rtw_sec_epoch.h \*\/\n)\t\trtw_sec_assoc_abandoned\(padapter\);\n/$1/'
site_mutant "an IBSS join gives its settings up after the join it started too (count kept)" \
	's/(_FALSE\) \{\n\t\t\/\* no join will follow the settings written above: rtw_sec_epoch.h \*\/\n)\t\trtw_sec_assoc_abandoned\(padapter\);\n(\t\tret = -1;\n\t\tgoto cancel_ps_deny;\n\t\}\n)/$1$2\trtw_sec_assoc_abandoned(padapter);\n/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
