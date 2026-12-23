#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail (the
# give-up sites the same way, below); remove one rule at a time from a
# scratch copy of the driver source and require `make wiring` to fail on it.
# A mutant that survives means that rule is not tested; a pattern that no
# longer matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file (a source
# entry names the file between them).
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
osdep=${OSDEP:-../../os_dep/linux}
file=rtw_sec_epoch.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line: the test's (main.c:24 prints
# "FAIL <file>:<line>: <check>") or a source rule's (the rules of "make
# wiring", "make giveup-sites" and "make begin-sites" in the Makefile, lines
# 44-261, print "wiring: ", "giveup-sites: ", "begin-sites: ",
# "calloff-sites: " or "lesser-sites: " ahead of what they found)
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^(wiring|giveup-sites|begin-sites|calloff-sites|lesser-sites): '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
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
	mv_judge "$name" "$?" "$tmp/run.log"
}

# The tree the wiring checks read, copied once; each source mutant edits one
# file of a fresh copy of it.
src_tree() {
	rm -rf "$tmp" && mkdir -p "$tmp/root" || exit 2
	(cd ../.. && tar -cf - core os_dep include) | (cd "$tmp/root" && tar -xf -) || exit 2
}

src_wiring() {
	make -s wiring CORE="$tmp/root/core" OSDEP="$tmp/root/os_dep/linux" INC="$tmp/root/include" \
		>"$tmp/run.log" 2>&1
}

smutant() {
	name=$1 src=$2 subst=$3
	src_tree
	perl -0pi -e "$subst" "$tmp/root/$src"
	if cmp -s "../../$src" "$tmp/root/$src"; then
		mv_abort "$name" "STALE: the pattern does not match $src"
		return
	fi
	src_wiring
	mv_judge "$name" "$?" "$tmp/run.log"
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
	's/(int owed = e->reset_owed;\n\n\te->reset_owed = 0;\n\te->writes_open = 1;\n\te->writes_live = 0;\n)\te->gen\+\+;\n/$1/'
mutant "a connect does not run the reset that is owed" \
	's/return owed;/return 0;/'
mutant "a connect clears with nothing owed" \
	's/return owed;/return 1;/'
mutant "a reset the connect ran is still owed" \
	's/(int owed = e->reset_owed;\n\n)\te->reset_owed = 0;\n/$1/'
mutant "a connect's settings do not wait for their join" \
	's/\te->writes_open = 1;\n//'
mutant "a setting written one request at a time never begins a connect" \
	's/\tif \(e->writes_open\) \{\n.*?\n\t\treturn 0;\n\t\}\n(\towed = rtw_sec_connect_begin\(e\);)/\treturn 0;\n$1/s'
mutant "every setting written begins a connect and runs what is owed" \
	's/\tif \(e->writes_open\) \{\n.*?\n\t\treturn 0;\n\t\}\n(\towed = rtw_sec_connect_begin\(e\);)/$1/s'
mutant "a setting after the join was asked for does not move the number" \
	's/\t\tif \(e->ask_gen == e->gen\)\n\t\t\te->gen\+\+;\n//'
mutant "every later setting of a connect moves the number" \
	's/\t\tif \(e->ask_gen == e->gen\)\n(\t\t\te->gen\+\+;\n)/$1/'
mutant "a later setting moves the number only with no join asked for" \
	's/\t\tif \(e->ask_gen == e->gen\)\n(\t\t\te->gen\+\+;\n)/\t\tif (e->ask_gen != e->gen)\n$1/'
mutant "a setting on a live link runs what is owed" \
	's/return owed && !live;/return owed;/'
mutant "a setting on a live link leaves what is owed to run later" \
	's/(\towed = rtw_sec_connect_begin\(e\);)/\tif (live)\n\t\treturn 0;\n$1/'
mutant "a setting on a live link is never that link's" \
	's/\te->writes_live = !!live;\n//'
mutant "every setting is the live link's" \
	's/e->writes_live = !!live;/e->writes_live = 1;/'
mutant "a live link's own settings outlive it" \
	's/\tif \(e->writes_live\) \{\n.*?\n\t\}\n//s'
mutant "a live link's own settings wait for a join after it ended" \
	's/(\tif \(e->writes_live\) \{\n\t\t\/\*[^\n]*\n)\t\te->writes_open = 0;\n/$1/'
mutant "a live link that ended still marks the settings its own" \
	's/(\t\te->writes_open = 0;\n)\t\te->writes_live = 0;\n/$1/'
mutant "a join request that ends the link leaves the settings that link's" \
	's/(rtw_sec_link_left\(struct rtw_sec_epoch \*e\)\n\{\n)\te->writes_live = 0;\n/$1/'
mutant "a connect's writes are a live link's" \
	's/(\te->writes_open = 1;\n)\te->writes_live = 0;\n/$1/'
mutant "a join asked for leaves the settings the live link's" \
	's/(!e->writes_open;\n\n\te->reset_owed = 0;\n)\te->writes_live = 0;\n/$1/'
mutant "a join issued leaves the settings the live link's" \
	's/(\te->writes_open = 0;\n)\te->writes_live = 0;\n(\te->gen\+\+;)/$1$2/'
mutant "a connect that gave up leaves the settings the live link's" \
	's/(\t\treturn 0;\n\te->writes_open = 0;\n)\te->writes_live = 0;\n/$1/'
mutant "a join asked for does not move the number" \
	's/(!e->writes_open;\n\n\te->reset_owed = 0;\n\te->writes_live = 0;\n)\te->gen\+\+;\n/$1/'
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
	's/(\te->writes_open = 0;\n\te->writes_live = 0;\n)\te->gen\+\+;\n/$1/'
mutant "a join issued leaves the reset owed" \
	's/(rtw_sec_join_issued\(struct rtw_sec_epoch \*e\)\n\{\n)\te->reset_owed = 0;\n/$1/'
mutant "a join issued leaves the connect's writes open" \
	's/(rtw_sec_join_issued\(struct rtw_sec_epoch \*e\)\n\{\n\te->reset_owed = 0;\n)\te->writes_open = 0;\n/$1/'
mutant "the issue step issues a join on lesser settings" \
	's/\tif \(rtw_sec_join_lesser\(e, prot\)\)\n\t\treturn 0;\n(\trtw_sec_join_issued\(e\);\n\treturn 1;)/$1/'
mutant "a join refused at the issue step moves the state" \
	's/(\tif \(rtw_sec_join_lesser\(e, prot\)\)\n)\t\treturn 0;\n/$1\t\treturn rtw_sec_join_issued(e), 0;\n/'
mutant "the issue step does not issue" \
	's/(\t\treturn 0;\n)\trtw_sec_join_issued\(e\);\n(\treturn 1;)/$1$2/'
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
	's/(\te->writes_live = 0;\n\te->reset_owed = 0;\n)\treturn 1;/$1\treturn 0;/'
mutant "a connect that gave up leaves a reset owed" \
	's/(\te->writes_live = 0;\n)\te->reset_owed = 0;\n(\treturn 1;)/$1$2/'
mutant "giving up clears with no connect writing" \
	's/\tif \(!e->writes_open\)\n\t\treturn 0;\n\te->writes_open = 0;/\te->writes_open = 0;/'
mutant "a join without a BSS ends a newer connect too" \
	's/\tif \(e->ask_gen != e->gen\)\n\t\treturn 0;\n//'
mutant "a join without a BSS never ends its connect" \
	's/return rtw_sec_connect_abandoned\(e\);/return 0;/'
mutant "a join asked for is not remembered" \
	's/\te->ask_gen = e->gen;\n//'
mutant "the user's request does not say what the join is asked for on" \
	's/\tif \(by_user\)\n\t\te->ask_prot = !!prot;\n\telse\n(\t\te->ask_prot \|= !!prot;\n)/$1/'
mutant "the user's request only raises what the join is asked for on" \
	's/\t\te->ask_prot = !!prot;/\t\te->ask_prot |= !!prot;/'
mutant "a join the driver asks for lowers what it is asked for on" \
	's/\t\te->ask_prot \|= !!prot;/\t\te->ask_prot = !!prot;/'
mutant "a join the driver asks for never raises what it is asked for on" \
	's/\telse\n\t\te->ask_prot \|= !!prot;\n//'
mutant "settings less than asked for are never refused" \
	's/return e->ask_prot && !prot;/return 0;/'
mutant "open settings are refused whatever was asked for" \
	's/return e->ask_prot && !prot;/return !prot;/'
mutant "settings are refused whenever the join was asked protected" \
	's/return e->ask_prot && !prot;/return e->ask_prot;/'

# The places that give a request's settings up (make giveup-sites) are
# checked in a scratch copy of ioctl_cfg80211.c the same way. The ones that
# keep the count of 6 prove each site is checked where it is, not counted.
site_mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$osdep/ioctl_cfg80211.c" "$tmp"/
	perl -0pi -e "$subst" "$tmp/ioctl_cfg80211.c"
	if cmp -s "$osdep/ioctl_cfg80211.c" "$tmp/ioctl_cfg80211.c"; then
		mv_abort "$name" "STALE: the pattern does not match ioctl_cfg80211.c"
		return
	fi
	make -s OSDEP="$tmp" giveup-sites >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

# The begin sites (make begin-sites): one rule at a time out of a scratch
# copy of the handler's file; the check must fail.
site() {
	name=$1 sfile=$2 subst=$3
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$osdep/ioctl_linux.c" "$osdep/ioctl_cfg80211.c" "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$sfile"
	if cmp -s "$osdep/$sfile" "$tmp/$sfile"; then
		mv_abort "$name" "STALE: the pattern does not match $sfile"
		return
	fi
	make -s OSDEP="$tmp" begin-sites >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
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

# The driver source. The unchanged copy must pass first: a harness that
# fails by itself would report every mutant killed.
src_tree
if ! src_wiring; then
	echo "the wiring checks fail on an unchanged copy of the tree (see $tmp/run.log)"
	exit 2
fi

# calloff-sites: the join a request waits for is called off under the lock
# the scan's end reads to_join under, wherever its settings are given up or
# replaced.
smutant "the join is called off before the lock is taken" core/rtw_mlme.c \
	's/(bool rtw_join_call_off\([\s\S]*?)(\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n)([\s\S]*?)(\tpmlmepriv->to_join = _FALSE;\n)/$1$4$2$3/'
smutant "the join is called off after the lock is dropped" core/rtw_mlme.c \
	's/(bool rtw_join_call_off\([\s\S]*?)\tpmlmepriv->to_join = _FALSE;\n([\s\S]*?\t_exit_critical_bh\(&pmlmepriv->lock, &irqL\);\n)/$1$2\tpmlmepriv->to_join = _FALSE;\n/'
smutant "calling the join off leaves it armed" core/rtw_mlme.c \
	's/(bool rtw_join_call_off\([\s\S]*?)\tpmlmepriv->to_join = _FALSE;\n/$1/'
smutant "the scan's end reads to_join without the lock" core/rtw_mlme.c \
	's/(_cancel_timer_ex\(&pmlmepriv->scan_to_timer\);\n\n)\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n/$1/'
smutant "settings given up leave their join armed" os_dep/linux/mlme_linux.c \
	's/(void rtw_sec_assoc_abandoned\([\s\S]*?)\trtw_join_call_off\(adapter, false\);\n/$1/'
smutant "settings given up call their join off only after the reset" os_dep/linux/mlme_linux.c \
	's/(void rtw_sec_assoc_abandoned\([\s\S]*?)\trtw_join_call_off\(adapter, false\);\n\n([\s\S]*?\t_exit_critical_bh\(&adapter->security_key_mutex, &irqL\);\n)/$1$2\trtw_join_call_off(adapter, false);\n/'
smutant "a connect leaves the earlier request's join armed" os_dep/linux/ioctl_cfg80211.c \
	's/\trtw_join_call_off\(padapter, false\);\n(\tcalled_off = true;\n)/$1/'
smutant "a connect calls the earlier join off after the old link's aborts" os_dep/linux/ioctl_cfg80211.c \
	's/\trtw_join_call_off\(padapter, false\);\n\tcalled_off = true;\n([\s\S]*?\t\t_rtw_disconnect\(wiphy, ndev\);\n)/$1\trtw_join_call_off(padapter, false);\n\tcalled_off = true;\n/'
smutant "a connect calls the earlier join off after its scan abort" os_dep/linux/ioctl_cfg80211.c \
	's/\trtw_join_call_off\(padapter, false\);\n\tcalled_off = true;\n([\s\S]*?\trtw_mi_scan_abort\(padapter, _TRUE\);\n)/$1\trtw_join_call_off(padapter, false);\n\tcalled_off = true;\n/'
smutant "a failed connect takes the old exit (only a held-back link end, never a roam)" os_dep/linux/ioctl_cfg80211.c \
	's/\tif \(ret < 0 && called_off\) \{\n\t\tbool roam_ended = rtw_join_call_off\(padapter, true\);\n/\tif (ret < 0 && link_ended && rtw_to_roam(padapter) <= 0) {\n\t\tbool roam_ended = false;\n/'
smutant "a failed connect leaves a driver roam going" os_dep/linux/ioctl_cfg80211.c \
	's/roam_ended = rtw_join_call_off\(padapter, true\);/roam_ended = rtw_join_call_off(padapter, false);/'
smutant "a failed connect reports no lost link for the roam it ended" os_dep/linux/ioctl_cfg80211.c \
	's/if \(link_ended \|\| roam_ended\)/if (link_ended)/'
smutant "a failed connect keeps the earlier request's connect_req" os_dep/linux/ioctl_cfg80211.c \
	's/(\tif \(ret < 0 && called_off\) \{[\s\S]*?)\t\trtw_wdev_free_connect_req\(pwdev_priv\);\n/$1/'
smutant "the disconnect ends the roam without the lock" os_dep/linux/ioctl_cfg80211.c \
	's/(static int cfg80211_rtw_disconnect\([\s\S]*?)\trtw_join_call_off\(padapter, true\);/$1\trtw_set_to_roam(padapter, 0);/'
smutant "the disconnect leaves a driver roam going" os_dep/linux/ioctl_cfg80211.c \
	's/(static int cfg80211_rtw_disconnect\([\s\S]*?)\trtw_join_call_off\(padapter, true\);/$1\trtw_join_call_off(padapter, false);/'
smutant "the disconnect clears to_join outside the lock as well" os_dep/linux/ioctl_cfg80211.c \
	's/(static int cfg80211_rtw_disconnect\([\s\S]*?)(\trtw_join_call_off\(padapter, true\);)/$1\tpadapter->mlmepriv.to_join = _FALSE;\n$2/'
smutant "leaving an IBSS ends the roam without the lock" os_dep/linux/ioctl_cfg80211.c \
	's/(static int cfg80211_rtw_leave_ibss\([\s\S]*?)\trtw_join_call_off\(padapter, true\);/$1\trtw_set_to_roam(padapter, 0);/'

# lesser-sites (and the giveup-sites count): no join on settings less than
# the join was asked for on.
smutant "the scan's end joins on settings less than asked for" core/rtw_mlme.c \
	's/\t+if \(rtw_sec_join_lesser_now\(adapter\)\)\n\t+s_ret = _FAIL;\n\t+else\n//'
smutant "the scan's end joins an IBSS on settings less than asked for" core/rtw_mlme.c \
	's/if \(check_fwstate\(pmlmepriv, _FW_LINKED\) == _FALSE && rtw_sec_join_lesser_now\(adapter\)\) \{\n[\s\S]*?\} else if (\(check_fwstate\(pmlmepriv, _FW_LINKED\) == _FALSE\) \{)/if $1/'
smutant "an ad hoc join refused for lesser settings starts an IBSS of its own" core/rtw_mlme.c \
	's/(\t+\} else if \(check_fwstate\(pmlmepriv, _FW_LINKED\) == _FALSE\) \{\n)/\t\t\t\trtw_create_ibss_cmd(adapter, 0);\n$1/'
smutant "an ad hoc join refused for lesser settings leaves its connect waiting" core/rtw_mlme.c \
	's/(_FW_LINKED\) == _FALSE && rtw_sec_join_lesser_now\(adapter\)\) \{\n[\s\S]*?)\t+rtw_sec_join_no_bss\(adapter\);\n/$1/'
smutant "the scan's end leaves the connect of a refused IBSS start waiting" core/rtw_mlme.c \
	's/(\t+RTW_ERR\("rtw_create_ibss_cmd FAIL\\n"\);\n)\t+rtw_sec_join_no_bss\(adapter\);\n(\t+init_fwstate\(pmlmepriv, fw_state\);\n)/$1$2/'
smutant "the scan's end ends the connect of an IBSS start that was made (count kept)" core/rtw_mlme.c \
	's/(\t+RTW_ERR\("rtw_create_ibss_cmd FAIL\\n"\);\n)\t+rtw_sec_join_no_bss\(adapter\);\n(\t+init_fwstate\(pmlmepriv, fw_state\);\n\t+\}\n)/$1$2\t\t\t\t\trtw_sec_join_no_bss(adapter);\n/'
smutant "rtw_do_join leaves the connect of a refused IBSS start waiting" core/rtw_ioctl_set.c \
	's/(\tif \(rtw_create_ibss_cmd\(padapter, 0\) != _SUCCESS\) \{\n)\t+rtw_sec_join_no_bss\(padapter\);\n/$1/'
smutant "rtw_do_join ends the connect of an IBSS start that was made (count kept)" core/rtw_ioctl_set.c \
	's/(\tif \(rtw_create_ibss_cmd\(padapter, 0\) != _SUCCESS\) \{\n)\t+rtw_sec_join_no_bss\(padapter\);\n((?:.*\n){4}\t+\}\n)/$1$2\t\t\t\trtw_sec_join_no_bss(padapter);\n/'
smutant "the user's ask records what was in place before its reset" os_dep/linux/mlme_linux.c \
	's/(\tif \(rtw_sec_join_asked\(&adapter->sec_epoch, 1\)\)\n)(\t\trtw_sec_state_reset\(adapter\);\n)([^\n]*\n)(\trtw_sec_join_prot_asked\(&adapter->sec_epoch, 1, rtw_sec_prot\(adapter\)\);\n)/$4$1$2/'
smutant "the user's ask records nothing" os_dep/linux/mlme_linux.c \
	's/\trtw_sec_join_prot_asked\(&adapter->sec_epoch, 1, rtw_sec_prot\(adapter\)\);\n//'
smutant "the driver's ask records nothing" os_dep/linux/mlme_linux.c \
	's/\t\trtw_sec_join_prot_asked\(&adapter->sec_epoch, 0, rtw_sec_prot\(adapter\)\);\n//'
smutant "what a join is asked for on is read back without the mutex" os_dep/linux/mlme_linux.c \
	's/(bool rtw_sec_join_lesser_now\([\s\S]*?)\t_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);\n/$1/'
smutant "protected settings are taken for open ones" os_dep/linux/mlme_linux.c \
	's/ndisencryptstatus != Ndis802_11EncryptionDisabled;/ndisencryptstatus == Ndis802_11EncryptionDisabled;/'

C=ioctl_cfg80211.c
site "cfg80211 default key: no begin" $C \
	's/\t\tif \(!padapter->mlmeextpriv\.bstart_bss\)\n\t\t\trtw_sec_next_setting\(padapter\);\n//'
site "cfg80211 default key: a begin for a BSS that is up" $C \
	's/\t\tif \(!padapter->mlmeextpriv\.bstart_bss\)\n(\t\t\trtw_sec_next_setting\(padapter\);\n)/$1/'
site "cfg80211 default key: begun after the key is written" $C \
	's/\t\tif \(!padapter->mlmeextpriv\.bstart_bss\)\n\t\t\trtw_sec_next_setting\(padapter\);\n//; s/(\t\tpsecuritypriv->dot11DefKeylen\[wep_key_idx\] = wep_key_len;\n)/$1\t\tif (!padapter->mlmeextpriv.bstart_bss)\n\t\t\trtw_sec_next_setting(padapter);\n/'
site "cfg80211 default key: a start of its own" $C \
	's/\t\t\trtw_sec_next_setting\(padapter\);\n/\t\t\trtw_sec_next_assoc(padapter);\n/'
site "start_ap: a start of its own over the keys" $C \
	's/(\t \* is one more setting of and must not clear\.\n\t \*\/\n)\trtw_sec_next_setting\(adapter\);/$1\trtw_sec_next_assoc(adapter);/'
site "start_ap: no begin" $C \
	's/(\t \* is one more setting of and must not clear\.\n\t \*\/\n)\trtw_sec_next_setting\(adapter\);\n//'
site "start_ap: a refused start leaves its settings waiting" $C \
	's/(ret = rtw_add_beacon\(adapter, settings->beacon\.head, [^\n]*\n[^\n]*\n[^\n]*\n\tif \(ret\)\n)\t\trtw_sec_assoc_abandoned\(adapter\);\n/$1\t\t;\n/'
site "add_beacon: a start of its own over the keys" $C \
	's/(as in the start_ap variant below \*\/\n)\trtw_sec_next_setting\(adapter\);/$1\trtw_sec_next_assoc(adapter);/'
site "add_beacon: no begin" $C \
	's/(as in the start_ap variant below \*\/\n)\trtw_sec_next_setting\(adapter\);\n//'

rm -rf "$tmp"
mv_summary
