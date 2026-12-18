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
# - the response to the join's association request looks at the mark again
#   after it cancels the link timer (which may have taken the abort's), puts
#   the abort's timer back and takes none of the response when it is set;
# - an SAE status queued to the command thread moves no aborted join;
# - assoc_timer is armed only through rtw_join_timer_set(), which marks the
#   answer owed, and canceled only through rtw_join_timer_cancel() (which
#   clears it when no arm came since, and makes such an arm again) and
#   rtw_join_timer_stop(), all under pmlmepriv->lock; a successful join
#   cancels up to the arms it saw; the timer's run clears it after its stale
#   check and before it answers; nothing else writes it;
# - the abort's wait goes by rtw_join_wait_over() with the join and the owed
#   answer, read under the lock, in its loop and in its last look, and by
#   nothing else (not the connect request).
wiring: $(INC)/rtw_mlme_ext.h $(CORE)/rtw_mlme.c $(CORE)/rtw_cmd.c $(CORE)/rtw_mlme_ext.c $(OSDEP)/ioctl_cfg80211.c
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
	@awk '/^unsigned int OnAssocRsp\(/ { p = 1 } \
	     p && /^\t_cancel_timer_ex\(&pmlmeext->link_timer\);$$/ { c = NR } \
	     p && c && /^\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{$$/ { ch = NR } \
	     p && ch && /^\t\tset_link_timer\(pmlmeext, 1\);$$/ { a = 1 } \
	     p && a && /^\t\treturn _SUCCESS;$$/ { r = 1 } \
	     p && /report_join_res\(padapter,/ { ok = (a && r); exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: OnAssocRsp() does not look at the abort again after it cancels the link timer, arm the abort's timer and take none of the response"; exit 1; }
	@for fn in rtw_cfg80211_sae_start_assoc rtw_cfg80211_sae_end_join; do \
		awk -v fn="$$fn" 'index($$0, "static void " fn "(") == 1 { p = 1 } \
		     p && /rtw_join_aborted\(padapter->mlmeextpriv\.join_abort\)/ { c = 1 } \
		     p && /start_clnt_assoc\(padapter\);|report_join_res\(padapter,/ { ok = c; exit } \
		     END { exit !ok }' $(OSDEP)/ioctl_cfg80211.c || \
			{ echo "wiring: $$fn() moves a join that is aborted"; exit 1; }; \
	done
	@awk '/^void rtw_join_timer_set\(/ { p = 1 } \
	     p && /^\trtw_join_answer_armed\(&pmlmepriv->join_answer_owed\);$$/ { a = 1 } \
	     p && /^\tpmlmepriv->assoc_timer_seq\+\+;$$/ { s = a } \
	     p && /^\tpmlmepriv->assoc_timer_ms = ms;$$/ { m = s } \
	     p && /^\t_set_timer\(&pmlmepriv->assoc_timer, ms\);$$/ { ok = m } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_timer_set() does not mark the answer owed, count the arm and keep its delay before it arms"; exit 1; }
	@for fn in rtw_join_timer_set_locking rtw_join_timer_seq; do \
		awk -v fn="$$fn" 'index($$0, fn "(_adapter *adapter") && /^(void|u32) / { p = 1 } \
		     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
		     p && h && /rtw_join_timer_set\(adapter, ms\);|seq = pmlmepriv->assoc_timer_seq;/ { b = 1 } \
		     p && b && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { ok = 1 } \
		     p && /^}/ { exit } \
		     END { exit !ok }' $(CORE)/rtw_mlme.c || \
			{ echo "wiring: $$fn() does not hold pmlmepriv->lock"; exit 1; }; \
	done
	@awk '/^void rtw_join_timer_cancel\(/ { p = 1 } \
	     p && /^\t_cancel_timer_ex\(&pmlmepriv->assoc_timer\);$$/ { c = !h } \
	     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1; l = c } \
	     p && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 0 } \
	     p && h && /^\tpmlmepriv->assoc_timer_canceling = _FALSE;$$/ { f = l } \
	     p && h && /^\tif \(pmlmepriv->assoc_timer_seq == seq\)$$/ { q = NR } \
	     p && h && q && NR == q + 1 && /^\t\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);$$/ { g = 1 } \
	     p && h && g && /^\telse$$/ { e = NR } \
	     p && h && e && NR == e + 1 && /^\t\t_set_timer\(&pmlmepriv->assoc_timer, pmlmepriv->assoc_timer_ms\);$$/ { r = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(f && g && r) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_timer_cancel() does not cancel with no lock held, then under the lock end the cancel, clear the owed answer only with no arm since, and make an arm since again"; exit 1; }
	@awk '/^void rtw_join_timer_stop\(/ { p = 1 } \
	     p && /^\t_cancel_timer_ex\(&pmlmepriv->assoc_timer\);$$/ { c = 1 } \
	     p && c && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
	     p && h && /^\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);$$/ { ok = 1 } \
	     p && /_set_timer\(/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_timer_stop() does not cancel for good and clear the owed answer under the lock"; exit 1; }
	@awk 'FNR == 1 { inh = 0 } \
	     /^(void|u32) rtw_join_timer_(set|cancel|stop)\(/ { inh = 1 } \
	     inh && /^}/ { inh = 0; next } \
	     !inh && /assoc_timer[,)]/ && /_set_timer\(|_cancel_timer_ex\(|_cancel_timer\(/ { print FILENAME ":" FNR ": " $$0; bad = 1 } \
	     END { exit bad }' $(CORE)/*.c $(OSDEP)/*.c || \
		{ echo "wiring: assoc_timer is armed or canceled outside rtw_join_timer_set(), rtw_join_timer_cancel() and rtw_join_timer_stop()"; exit 1; }
	@awk '/^void rtw_join_timeout_handler\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
	     p && /if \(pmlmepriv->assoc_timer_canceling\) \{/ { s = 1 } \
	     p && /^\t\treturn;$$/ { r = s } \
	     p && h && r && /^\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);$$/ { g = 1 } \
	     p && !/^[ \t]*(\/\*|\*)/ && /rtw_indicate_disconnect\(|rtw_do_join\(|rtw_run_in_thread_cmd\(/ { if (!g) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(g && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_timeout_handler() does not clear the owed answer under the lock, after its stale check and before it answers"; exit 1; }
	@awk '/^void rtw_join_timeout_handler\(/ { p = 1 } \
	     p && /^#if 0$$/ { z = 1 } p && z { if (/^#endif/) z = 0; next } \
	     p && !g && /^\t+return;$$/ { n++ } \
	     p && /^\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);$$/ { g = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(g && n == 1) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_timeout_handler() returns before it clears the owed answer other than on its stale check (a run with the driver stopped leaves it owed)"; exit 1; }
	@awk '/^void rtw_joinbss_event_prehandle\(/ { p = 1 } \
	     p && /^\t\t\tpmlmepriv->assoc_timer_canceling = _TRUE;$$/ { c = NR } \
	     p && c && NR == c + 1 && /^\t\t\tcancel_seq = pmlmepriv->assoc_timer_seq;$$/ { s = 1 } \
	     p && /^\t\trtw_join_timer_cancel\(adapter, cancel_seq\);$$/ { k = s } \
	     p && /^}/ { exit } \
	     END { exit !k }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_joinbss_event_prehandle() does not cancel the timer of a successful join up to the arms it saw (rtw_join_timer_cancel())"; exit 1; }
	@awk '/^static bool rtw_join_pending\(/ { p = 1 } \
	     p && /_enter_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 1 } \
	     p && /_exit_critical_bh\(&pmlmepriv->lock, &irqL\);/ { h = 0 } \
	     p && h && /pending = !rtw_join_wait_over\(check_fwstate\(pmlmepriv, _FW_UNDER_LINKING\),$$/ { w = NR } \
	     p && h && w && NR == w + 1 && /^\t\tpmlmepriv->join_answer_owed\);$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: rtw_join_pending() does not go by rtw_join_wait_over() with the join and the owed answer, under the lock"; exit 1; }
	@awk '/^static u32 _rtw_wait_join_done\(/ { p = 1 } \
	     p && /^\t\t&& rtw_join_pending\(adapter\)$$/ { l = 1 } \
	     p && /^\t\tif \(rtw_join_pending\(adapter\)\) \{$$/ { e = 1 } \
	     p && /_FW_UNDER_LINKING|connect_req|join_answer_owed/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(l && e && !bad) }' $(CORE)/rtw_mlme.c || \
		{ echo "wiring: _rtw_wait_join_done() does not wait, and look last, by rtw_join_pending() alone"; exit 1; }
	@! grep -n 'join_answer_owed[[:space:]]*=[^=]' $(CORE)/*.c $(OSDEP)/*.c || \
		{ echo "wiring: the owed answer is written outside rtw_join_abort.h"; exit 1; }

$(OUT): main.c $(INC)/rtw_join_abort.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
