# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule by which an abort ends a station's join: the
# join issued before it ends and its end is reported once, whatever order the
# join's steps and the abort's timer run in. It compiles the header the
# module itself is built from (../../include/rtw_join_abort.h), not a copy.
#
#   make check          fixed cases and random histories against a model;
#                       ASan and UBSan; and the source checks of the places
#                       that use the rule
#   make mutants        change each rule in a scratch copy of the header, and
#                       of the driver source, in turn; every such copy must
#                       fail the tests
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := join_abort_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT)

# The places that use the rule are kernel-only:
# - every arm of the link timer looks at the mark after it arms and arms the
#   timer at once when it is set (set_link_timer());
# - the abort marks through the header and does not clear the mark when its
#   wait ends, and nothing else writes the mark but the header's functions;
# - a join that is issued clears it before its command is queued;
# - the timer ends an aborted join only while it is under way (linking and
#   not associated), reports the end only when the header says so, and does
#   nothing else for an aborted join;
# - the start of the join, of its authentication and of its association look
#   at the mark after they move the join's state, and send nothing when it
#   is set;
# - an SAE status queued to the command thread moves no aborted join;
# - the call-off marks a request whose join it takes back before it was
#   issued, reading to_join under the lock before it clears it;
# - the abort's wait goes by rtw_join_wait_over() with that mark, in its
#   loop and in its last look, and by nothing else;
# - each request the MLME takes on clears the mark before its scan or its
#   join, and nothing else writes the mark but the header's functions.
wiring: $(INC)/rtw_mlme_ext.h $(CORE)/rtw_mlme.c $(CORE)/rtw_cmd.c $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_ioctl_set.c $(OSDEP)/ioctl_cfg80211.c
	@grep -q '^#include <rtw_join_abort.h>$$' $(INC)/rtw_mlme_ext.h || \
		{ echo "wiring: rtw_mlme_ext.h does not include rtw_join_abort.h"; exit 1; }
	@awk '/^#define set_link_timer\(mlmeext, ms\)/ { p = 1 } \
	     p && /_set_timer\(&\(mlmeext\)->link_timer, \(ms\)\);/ { a = 1 } \
	     p && a && /if \(rtw_join_aborted\(\(mlmeext\)->join_abort\)\)/ { c = 1 } \
	     p && c && /_set_timer\(&\(mlmeext\)->link_timer, 1\);/ { ok = 1 } \
	     p && /while \(0\)/ { exit } \
	     END { exit !ok }' $(INC)/rtw_mlme_ext.h || \
		{ echo "wiring: set_link_timer() does not arm the timer at once after its own arm when the join is aborted"; exit 1; }
	@awk '/^static u32 _rtw_wait_join_done\(/ { p = 1 } \
	     p && /rtw_join_abort_begin\(&pmlmeext->join_abort\);/ { b = 1 } \
	     p && /set_link_timer\(pmlmeext, 1\);/ { if (b) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: _rtw_wait_join_done() does not mark the abort (rtw_join_abort_begin()) before it arms the timer"; exit 1; }
	@! grep -n 'join_abort[[:space:]]*=[^=]\|join_abort++\|join_abort--' $(CORE)/*.c $(OSDEP)/*.c || \
		{ echo "wiring: the join's abort mark is written outside rtw_join_abort.h (the wait cleared it at its end)"; exit 1; }
	@awk '/^u8 rtw_joinbss_cmd\(/ { p = 1 } \
	     p && /^\trtw_join_abort_issued\(&pmlmeext->join_abort\);$$/ { i = 1 } \
	     p && /rtw_enqueue_cmd\(pcmdpriv, pcmd\);/ { ok = i; exit } \
	     END { exit !ok }' $(CORE)/rtw_cmd.c || \
		{ echo "wiring: rtw_joinbss_cmd() queues a join without clearing an earlier join's abort first"; exit 1; }
	@awk '/^void link_timer_hdl\(/ { p = 1 } \
	     p && !f && /pmlmeext->join_abort/ { f = 1; a = ($$0 ~ /^\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{$$/) } \
	     p && a && /^\t\tif \(\(pmlmeinfo->state & WIFI_FW_LINKING_STATE\) && !\(pmlmeinfo->state & WIFI_FW_ASSOC_SUCCESS\)\) \{$$/ { u = 1 } \
	     p && u && /^\t\t\tif \(rtw_join_abort_report\(&pmlmeext->join_abort\)\)$$/ { r = NR } \
	     p && r && NR == r + 1 && /report_join_res\(padapter, -4,/ { rep = 1 } \
	     p && rep && /^\t\tgoto exit;$$/ { g = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(a && u && rep && g) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: link_timer_hdl() does not end an aborted join first, only while it is under way, reporting it once (rtw_join_abort_report()), and leave it there"; exit 1; }
	@for fn in start_clnt_join start_clnt_auth start_clnt_assoc; do \
		awk -v fn="$$fn" 'index($$0, "void " fn "(") == 1 { p = 1 } \
		     p && /pmlmeinfo->state (\|)?= .*WIFI_FW_(AUTH_NULL \| WIFI_FW_STATION_STATE|AUTH_STATE|AUTH_SUCCESS \| WIFI_FW_ASSOC_STATE)/ { m = 1 } \
		     p && m && /if \(rtw_join_aborted\(pmlmeext->join_abort\)\)/ { c = 1 } \
		     p && c && /set_link_timer\(pmlmeext, 1\);/ { ok = 1 } \
		     p && /issue_auth\(|issue_assocreq\(|issue_reassocreq\(/ { if (!ok) bad = 1 } \
		     p && /^}/ { exit } \
		     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme_ext.c || \
			{ echo "wiring: $$fn() does not look at the abort after it moves the join's state and before it sends"; exit 1; }; \
	done
	@for fn in rtw_cfg80211_sae_start_assoc rtw_cfg80211_sae_end_join; do \
		awk -v fn="$$fn" 'index($$0, "static void " fn "(") == 1 { p = 1 } \
		     p && /rtw_join_aborted\(padapter->mlmeextpriv\.join_abort\)/ { c = 1 } \
		     p && /start_clnt_assoc\(padapter\);|report_join_res\(padapter,/ { ok = c; exit } \
		     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c || \
			{ echo "wiring: $$fn() moves a join that is aborted"; exit 1; }; \
	done
	@awk '/^bool rtw_join_call_off\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
	     p && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 0 } \
	     p && /^\trtw_join_called_off\(&pmlmepriv->join_called_off, pmlmepriv->to_join\);$$/ { if (h && !c) m = 1 } \
	     p && /pmlmepriv->to_join = _FALSE;/ { c = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(m && c) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_call_off() does not mark a join it takes back before it was issued, under the lock and before it clears to_join"; exit 1; }
	@awk '/^static bool rtw_join_pending\(/ { p = 1 } \
	     p && /requested = rtw_cfg80211_is_connect_requested\(adapter\);/ { r = 1 } \
	     p && /return !rtw_join_wait_over\(check_fwstate\(pmlmepriv, _FW_UNDER_LINKING\),/ { w = NR } \
	     p && w && NR == w + 1 && /^\t\trequested, pmlmepriv->join_called_off\);$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(r && ok) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_pending() does not go by rtw_join_wait_over() with the join, the request and the call-off mark"; exit 1; }
	@awk '/^static u32 _rtw_wait_join_done\(/ { p = 1 } \
	     p && /^\t\t&& rtw_join_pending\(adapter\)$$/ { l = 1 } \
	     p && /^\t\tif \(rtw_join_pending\(adapter\)\) \{$$/ { e = 1 } \
	     p && /_FW_UNDER_LINKING|rtw_cfg80211_is_connect_requested|join_called_off/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(l && e && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: _rtw_wait_join_done() does not wait, and look last, by rtw_join_pending() alone"; exit 1; }
	@for fn in rtw_set_802_11_bssid rtw_set_802_11_ssid rtw_set_802_11_connect; do \
		awk -v fn="$$fn" 'index($$0, "u8 " fn "(") == 1 { p = 1 } \
		     p && /^\trtw_join_taken_on\(&pmlmepriv->join_called_off\);$$/ { t = 1 } \
		     p && /pmlmepriv->to_join = _TRUE;|status = rtw_do_join\(padapter\);/ { n++; if (!t) bad = 1 } \
		     p && /^}/ { exit } \
		     END { exit !(t && n == 2 && !bad) }' $(CORE)/rtw_ioctl_set.c || \
			{ echo "wiring: $$fn() takes a request on without clearing the call-off mark first"; exit 1; }; \
	done
	@! grep -n 'join_called_off[[:space:]]*=[^=]' $(CORE)/*.c $(OSDEP)/*.c || \
		{ echo "wiring: the call-off mark is written outside rtw_join_abort.h"; exit 1; }

$(OUT): main.c $(INC)/rtw_join_abort.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
