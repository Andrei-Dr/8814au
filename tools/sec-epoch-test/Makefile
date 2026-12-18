# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that keeps a queued reset of the security
# state from clearing the settings of a newer connect. It compiles the
# header the module itself is built from (../../include/rtw_sec_epoch.h),
# not a copy.
#
#   make check          fixed cases and random sequences against a model; ASan and UBSan
#   make mutants        remove each rule from a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := sec_epoch_test

.PHONY: check wiring giveup-sites begin-sites calloff-sites lesser-sites mutants clean

check: wiring $(OUT)
	./$(OUT)

# The security state of an interface is cleared whole in two places: when an
# 802.1X association ends (rtw_sec_state_reset()) and when an AP stops
# (stop_ap_mode()). What the state holds of the module's options is no
# association's and no BSS's: every member marked "from registry_priv" in
# struct security_priv is on the one list both places zero around
# (RTW_SEC_KEEP_ALWAYS, with and without the counters), and so are the
# software-crypto counters, which count since the interface came up. No host
# test reaches those functions, so a member that drops off the list, a new
# option copied into the state without it, or a clear that does not use the
# list fails here.
wiring: $(OSDEP)/mlme_linux.c $(CORE)/rtw_ap.c $(INC)/rtw_security.h giveup-sites begin-sites calloff-sites lesser-sites
	@n=0; for m in $$(awk '/^struct security_priv \{/ { p = 1 } \
			p && /from registry_priv/ { sub(/;.*/, "", $$2); print $$2 } \
			p && /^\};/ { exit }' $(INC)/rtw_security.h); do \
		n=$$((n + 1)); \
		[ "$$(awk '/^#define RTW_SEC_KEEP_ALWAYS/ { p = 1; next } p { print } p && !/\\$$/ { p = 0 }' $(INC)/rtw_security.h | \
			grep -c "^[[:space:]]*RTW_SEC_KEEP($$m)")" = 2 ] || \
			{ echo "wiring: a clear of the security state zeroes $$m, which is the module option's value and no association's"; exit 1; }; \
	done; \
	[ "$$n" -ge 2 ] || { echo "wiring: $$n members of struct security_priv are marked 'from registry_priv' (2 or more expected)"; exit 1; }
	@[ "$$(grep -c '^[[:space:]]*RTW_SEC_KEEP_RANGE(wep_sw_enc_cnt_bc, aes_sw_dec_cnt_uc)$$' $(INC)/rtw_security.h)" = 1 ] || \
		{ echo "wiring: a clear of the security state zeroes the software-crypto counters"; exit 1; }
	@for f in $(OSDEP)/mlme_linux.c $(CORE)/rtw_ap.c; do \
		grep -q '^[[:space:]]*RTW_SEC_KEEP_ALWAYS' $$f || \
			{ echo "wiring: $$f clears the security state without the list of what is no association's (RTW_SEC_KEEP_ALWAYS)"; exit 1; }; \
	done
	@! grep -n '^[^/]*_rtw_memset(.*securitypriv, 0, sizeof' $(CORE)/*.c $(OSDEP)/*.c || \
		{ echo "wiring: the security state is zeroed whole, the module's options and the counters with it"; exit 1; }

# A request that began to write the next association's settings and returns
# an error leaves no join to wait for (rtw_sec_connect_abandoned()), and a
# join that finds no BSS ends its connect (rtw_sec_join_dropped()). The
# places that say so are kernel-only: the connect's error exit, taken only
# when this call began the writes; the user's disconnect, after the join is
# aborted; the IBSS join's two error exits (a static WEP key that is
# refused, a join that cannot be started); the two AP starts; the one
# place a join asked for is given up for want of a BSS, before its
# disconnect is reported, so that the reset queued there is due; and the
# IBSS an ad hoc join starts when it finds no network, refused (on settings
# less than the join was asked for on), at the scan's end and in
# rtw_do_join(), which ends that join as one with no BSS. Each site is
# named by its function, so a site that moves keeps no count.
giveup-sites: $(OSDEP)/ioctl_cfg80211.c $(CORE)/rtw_mlme.c $(CORE)/rtw_ioctl_set.c
	@n=$$(grep -c 'rtw_sec_assoc_abandoned(' $(OSDEP)/ioctl_cfg80211.c); \
	[ "$$n" = 6 ] || { echo "giveup-sites: $$n of 6 places in ioctl_cfg80211.c give their settings up when no join follows"; exit 1; }
	@awk 'BEGIN { want["cfg80211_rtw_join_ibss"] = 2; want["cfg80211_rtw_connect"] = 1; \
		     want["cfg80211_rtw_disconnect"] = 1; want["cfg80211_rtw_add_beacon"] = 1; \
		     want["cfg80211_rtw_start_ap"] = 1 } \
	     /^[A-Za-z_].*\(/ && !/;[[:space:]]*$$/ { if (match($$0, /[A-Za-z0-9_]+\(/)) f = substr($$0, RSTART, RLENGTH - 1) } \
	     /^}/ { f = "" } \
	     /rtw_sec_assoc_abandoned\(/ { c[f == "" ? "-" : f]++ } \
	     END { for (k in c) if (c[k] != want[k]) bad = 1; \
		   for (k in want) if (c[k] != want[k]) bad = 1; \
		   exit bad }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "giveup-sites: the requests in ioctl_cfg80211.c that give their settings up are not the IBSS join (2), the connect, the disconnect and the two AP starts (1 each)"; exit 1; }
	@awk '/^static int cfg80211_rtw_join_ibss\(/ { p = 1 } \
	     p && /^\trtw_sec_next_assoc\(padapter\);$$/ { b = 1 } \
	     p && /^\tret = rtw_cfg80211_ibss_wep_keys\(padapter, params\);$$/ { k1 = b ? NR : -1; next } \
	     p && k1 > 0 && NR == k1 + 1 { k2 = ($$0 ~ /^\tif \(ret\) \{$$/) ? NR : -1; next } \
	     p && k2 > 0 && NR == k2 + 1 { kw = ($$0 ~ /^\t\trtw_sec_assoc_abandoned\(padapter\);$$/) } \
	     p && /^\tif \(rtw_set_802_11_ssid\(padapter, &ndis_ssid\) == _FALSE\) \{$$/ { s = b ? 1 : -1; next } \
	     p && s == 1 && /rtw_sec_assoc_abandoned\(padapter\);/ { sw = 1 } \
	     p && s == 1 && /goto cancel_ps_deny;/ { s = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(kw && sw) }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "giveup-sites: cfg80211_rtw_join_ibss() does not give up the settings it began to write when a static WEP key is refused and when its join cannot be started"; exit 1; }
	@awk '/^static int cfg80211_rtw_connect\(/ { p = 1 } \
	     p && /^\trtw_sec_next_assoc\(padapter\);$$/ { b = 1; next } \
	     p && b == 1 { b = ($$0 ~ /^\tsec_begun = true;$$/) ? 2 : -1 } \
	     p && /^\tif \(ret < 0 && sec_begun\)$$/ { c = 1; next } \
	     p && c == 1 { c = ($$0 ~ /^\t\trtw_sec_assoc_abandoned\(padapter\);$$/) ? 2 : -1 } \
	     p && /^}/ { exit } \
	     END { exit !(b == 2 && c == 2) }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "giveup-sites: cfg80211_rtw_connect() does not give up the settings it began to write, and only those, on an error return"; exit 1; }
	@awk '/^static int cfg80211_rtw_disconnect\(/ { p = 1 } \
	     p && /_rtw_disconnect\(wiphy, ndev\);/ { d = 1 } \
	     p && /rtw_sec_assoc_abandoned\(padapter\);/ { if (d) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "giveup-sites: cfg80211_rtw_disconnect() does not end a connect's wait for its join after the join is aborted"; exit 1; }
	@awk '/^void rtw_surveydone_event_callback\(/ { p = 1 } \
	     p && /rtw_create_ibss_cmd\(adapter, 0\) != _SUCCESS\) \{$$/ { c = NR } \
	     p && /rtw_sec_join_no_bss\(adapter\);/ { n++; j = NR } \
	     p && j && NR == j + 1 { if ($$0 ~ /^\t*rtw_indicate_disconnect\(adapter, 0, _FALSE\);$$/) d++; \
				     else if ($$0 ~ /^\t*pmlmepriv->to_join = _FALSE;$$/) a++; \
				     else if (c && j <= c + 2 && $$0 ~ /^\t*init_fwstate\(pmlmepriv, fw_state\);$$/) i++; j = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 3 && d == 1 && a == 1 && i == 1) }' $(CORE)/rtw_mlme.c || \
		{ echo "giveup-sites: rtw_surveydone_event_callback() does not end the connect of a join without a BSS before it reports the disconnect, of an ad hoc join it does not make before it disarms it, and of an IBSS start that is refused before it goes back to its mode"; exit 1; }
	@awk '/^u8 rtw_do_join\(/ { p = 1 } \
	     p && /^\t*if \(rtw_create_ibss_cmd\(padapter, 0\) != _SUCCESS\) \{$$/ { c = NR; next } \
	     p && c && NR == c + 1 { ok = ($$0 ~ /^\t*rtw_sec_join_no_bss\(padapter\);$$/); c = 0 } \
	     p && /rtw_sec_join_no_bss\(/ { n++ } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 1) }' $(CORE)/rtw_ioctl_set.c || \
		{ echo "giveup-sites: rtw_do_join() does not end the connect of an ad hoc join whose IBSS start is refused"; exit 1; }

# Every request that starts a BSS writes that BSS's security settings, and
# says so before the first of them, or the reset still queued for the
# station link the interface had before runs after them and the BSS starts
# without its settings. Both hostapd interfaces hand them over one request
# at a time, the static WEP keys first and the beacon after them (hostapd
# sets its keys before it starts the beacon: hostapd_setup_bss()), so each
# of those requests is a setting of the same start
# (rtw_sec_next_setting()): a beacon that began a new start by itself would
# run the owed reset over the keys just written, and the WEP BSS would
# beacon privacy with no cipher. That holds for cfg80211 (a default key,
# then start_ap or add_beacon) and for the legacy interface
# (CONFIG_RTW_LEGACY_IOCTL). A key or a beacon for a BSS that is up is that
# BSS's and begins nothing; a first beacon that is refused gives its
# settings up. No host test reaches these handlers.
begin-sites: $(OSDEP)/ioctl_linux.c $(OSDEP)/ioctl_cfg80211.c
	@awk '/^static int rtw_set_beacon\(/ { p = 1 } \
	     p && /^\tif \(!padapter->mlmeextpriv\.bstart_bss\)$$/ { g = NR } \
	     p && g && NR == g + 1 && /^\t\trtw_sec_next_setting\(padapter\);$$/ { b = 1 } \
	     p && /rtw_sec_next_assoc\(/ { bad = 1 } \
	     p && /rtw_check_beacon_data\(/ { if (b) ok = 1; else bad = 1 } \
	     p && /rtw_sec_assoc_abandoned\(padapter\);/ { if (ok) ab = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && ab && !bad) }' $(OSDEP)/ioctl_linux.c || \
		{ echo "begin-sites: rtw_set_beacon() does not write a new BSS's security settings as one more setting of its start (rtw_sec_next_setting() before them, given up when the first beacon is refused)"; exit 1; }
	@awk '/^static int rtw_set_encryption\(/ { p = 1 } \
	     p && /rtw_sec_next_setting\(padapter\);/ { b = 1 } \
	     p && /psecuritypriv->dot11AuthAlgrthm = / { if (!b) bad = 1; n++ } \
	     p && /^}/ { exit } \
	     END { exit !(b && n >= 2 && !bad) }' $(OSDEP)/ioctl_linux.c || \
		{ echo "begin-sites: rtw_set_encryption() writes an AP's default key settings without rtw_sec_next_setting() before them"; exit 1; }
	@awk '/^static int rtw_cfg80211_ap_set_encryption\(/ { p = 1 } \
	     p && /^\t\tif \(!padapter->mlmeextpriv\.bstart_bss\)$$/ { g = NR } \
	     p && g && NR == g + 1 && /^\t\t\trtw_sec_next_setting\(padapter\);$$/ { b = 1 } \
	     p && /rtw_sec_next_assoc\(/ { bad = 1 } \
	     p && (/psecuritypriv->dot11AuthAlgrthm = / || /_rtw_memcpy\(&\(psecuritypriv->dot11DefKey\[/) { if (!b) bad = 1; n++ } \
	     p && /^}/ { exit } \
	     END { exit !(b && n == 2 && !bad) }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "begin-sites: rtw_cfg80211_ap_set_encryption() writes a default key of a BSS that is not up without rtw_sec_next_setting() before it"; exit 1; }
	@for f in cfg80211_rtw_add_beacon cfg80211_rtw_start_ap; do \
	awk -v f="$$f" '$$0 ~ "^static int " f "\\(" { p = 1 } \
	     p && /^\trtw_sec_next_setting\(adapter\);$$/ { b = 1 } \
	     p && /rtw_sec_next_assoc\(/ { bad = 1 } \
	     p && /^\trtw_cfg80211_set_auth_type\(|= rtw_add_beacon\(/ { if (!b) bad = 1; n++ } \
	     p && /^\t\trtw_sec_assoc_abandoned\(adapter\);$$/ { if (n) ab = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(b && n && ab && !bad) }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "begin-sites: $$f() does not write a new BSS's security settings as one more setting of its start (rtw_sec_next_setting() before them, given up when the BSS does not start)"; exit 1; }; \
	done

# The join a request waits for is called off where its settings are given up
# and where a next request takes their place, under the lock the scan's end
# reads to_join under (rtw_join_call_off()): a scan that outlived its abort
# joined on the settings in place when it ended, the next request's half
# written or, after a failed connect cleared them, none at all. The helper
# clears to_join under pmlmepriv->lock; rtw_sec_assoc_abandoned() calls it
# before it resets the state; a connect calls it before the scan and join
# aborts of the old link's disconnect and of its own and, on an error
# return, ends a driver roam and drops the earlier request's connect_req;
# the disconnect and the IBSS leave clear to_join
# through it, not unlocked; and the scan's end reads to_join with the lock
# held. No host test reaches these kernel paths.
calloff-sites: $(CORE)/rtw_mlme.c $(OSDEP)/mlme_linux.c $(OSDEP)/ioctl_cfg80211.c
	@awk '/^bool rtw_join_call_off\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
	     p && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 0 } \
	     p && /pmlmepriv->to_join = _FALSE;/ { if (h) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "calloff-sites: rtw_join_call_off() does not clear to_join under pmlmepriv->lock"; exit 1; }
	@awk '/^void rtw_surveydone_event_callback\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
	     p && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 0 } \
	     p && /if \(pmlmepriv->to_join == _TRUE\)/ { n++; if (!h) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "calloff-sites: rtw_surveydone_event_callback() reads to_join without pmlmepriv->lock"; exit 1; }
	@awk '/^void rtw_sec_assoc_abandoned\(/ { p = 1 } \
	     p && /^\trtw_join_call_off\(adapter, false\);$$/ { c = 1 } \
	     p && /security_key_mutex/ { ok = c; exit } \
	     END { exit !ok }' $(OSDEP)/mlme_linux.c || \
		{ echo "calloff-sites: rtw_sec_assoc_abandoned() resets the settings without calling off the join that waited for them"; exit 1; }
	@awk '/^static int cfg80211_rtw_connect\(/ { p = 1 } \
	     p && /^\trtw_join_call_off\(padapter, false\);$$/ { c = 1 } \
	     p && /^\t\t_rtw_disconnect\(wiphy, ndev\);$$/ { n++; d = c } \
	     p && /^\trtw_mi_scan_abort\(padapter, _TRUE\);$$/ { a = c && n == 1 && d } \
	     p && /^\tif \(ret < 0 && called_off\) \{$$/ { e = 1 } \
	     p && e && /roam_ended = rtw_join_call_off\(padapter, true\);/ { r = 1 } \
	     p && e && /if \(link_ended \|\| roam_ended\)/ { l = 1 } \
	     p && e && /rtw_wdev_free_connect_req\(pwdev_priv\);/ { f = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(a && r && l && f) }' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "calloff-sites: cfg80211_rtw_connect() does not call off the earlier request's join before the old link's disconnect and its own aborts, or on an error return does not end a roam and drop that request"; exit 1; }
	@for fn in cfg80211_rtw_disconnect cfg80211_rtw_leave_ibss; do \
		awk -v fn="$$fn" 'index($$0, "static int " fn "(") == 1 { p = 1 } \
		     p && /^\trtw_join_call_off\(padapter, true\);$$/ { ok = 1 } \
		     p && /^}/ { exit } \
		     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c || \
			{ echo "calloff-sites: $$fn() does not call the join off under the lock (rtw_join_call_off())"; exit 1; }; \
	done
	@! grep -n 'rtw_set_to_roam(padapter, 0);\|to_join = ' $(OSDEP)/ioctl_cfg80211.c || \
		{ echo "calloff-sites: ioctl_cfg80211.c clears to_join or a roam outside rtw_join_call_off()"; exit 1; }

# A join is asked for on the settings in place, and made when its scan ends.
# With the legacy ioctls a request that turns encryption off (or a reset) can
# come in between, and the join went out open, to an open BSS of the same
# name. What the join is asked for on is recorded where it is asked for: by
# the user after the reset that request may run, by the driver as a raise
# only, both under security_key_mutex; and the scan's end makes no join, ad
# hoc or infrastructure, on settings less than that (rtw_sec_join_lesser()).
# The ad hoc one makes no IBSS of its own on them either. No host test
# reaches these kernel paths.
lesser-sites: $(CORE)/rtw_mlme.c $(OSDEP)/mlme_linux.c
	@awk '/^void rtw_surveydone_event_callback\(/ { p = 1 } \
	     p && /rtw_sec_join_lesser_now\(adapter\)/ { l++ } \
	     p && /^\t+if \(check_fwstate\(pmlmepriv, _FW_LINKED\) == _FALSE && rtw_sec_join_lesser_now\(adapter\)\) \{$$/ { ah = 1 } \
	     p && ah == 1 && /^\t+\} else if \(check_fwstate\(pmlmepriv, _FW_LINKED\) == _FALSE\) \{$$/ { ah = 2 } \
	     p && /rtw_select_and_join_from_scanned_queue\(pmlmepriv\)/ { s++; \
		if ($$0 ~ /== _SUCCESS\)$$/) sa = (ah == 2); \
		else if ($$0 ~ /^\t+s_ret = / && q3 ~ /^\t+if \(rtw_sec_join_lesser_now\(adapter\)\)$$/ && \
			 q2 ~ /^\t+s_ret = _FAIL;$$/ && q1 ~ /^\t+else$$/) si = 1 } \
	     p && /rtw_create_ibss_cmd\(/ { if (ah != 2) bad = 1 } \
	     p { q3 = q2; q2 = q1; q1 = $$0 } \
	     p && /^}/ { exit } \
	     END { exit !(l == 2 && s == 2 && sa && si && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "lesser-sites: rtw_surveydone_event_callback() makes a join (ad hoc or infrastructure) or starts an IBSS on settings less than the join was asked for on"; exit 1; }
	@awk '/^static int rtw_sec_prot\(/ { f = "p" } /^void rtw_sec_join_by_user\(/ { f = "u" } \
	     /^void rtw_sec_join_begin\(/ { f = "d" } /^bool rtw_sec_join_lesser_now\(/ { f = "l" } \
	     f && /_enter_critical_bh\(&adapter->security_key_mutex, &irqL\);/ { h = 1 } \
	     f && /_exit_critical_bh\(&adapter->security_key_mutex, &irqL\);/ { h = 0 } \
	     f == "p" && /^\treturn adapter->securitypriv\.ndisencryptstatus != Ndis802_11EncryptionDisabled;$$/ { pr = 1 } \
	     f == "u" && /^\t\trtw_sec_state_reset\(adapter\);$$/ { r = 1 } \
	     f == "u" && /rtw_sec_join_prot_asked\(&adapter->sec_epoch, 1, rtw_sec_prot\(adapter\)\);/ { u = h && r } \
	     f == "d" && /rtw_sec_join_asked\(&adapter->sec_epoch, 0\);/ { a = 1 } \
	     f == "d" && /rtw_sec_join_prot_asked\(&adapter->sec_epoch, 0, rtw_sec_prot\(adapter\)\);/ { d = h && a } \
	     f == "l" && /rtw_sec_join_lesser\(&adapter->sec_epoch, rtw_sec_prot\(adapter\)\);/ { l = h } \
	     f && /^}/ { f = "" } \
	     END { exit !(pr && u && d && l) }' $(OSDEP)/mlme_linux.c || \
		{ echo "lesser-sites: mlme_linux.c does not record what a join is asked for on (the user's after its reset, the driver's as a raise) or does not read it back, under security_key_mutex"; exit 1; }

$(OUT): main.c $(INC)/rtw_sec_epoch.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
