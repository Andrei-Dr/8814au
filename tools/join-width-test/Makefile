# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that keeps a station tuned 20 MHz wide while it
# waits for the first beacon of the AP it joins, and widens it when that
# beacon is in. It compiles the header the module itself is built from
# (../../include/rtw_join_width.h), not a copy.
#
#   make check          fixed cases, every state against every event, and
#                       random join histories against a model; ASan and UBSan;
#                       and the source checks of the places that use the rule
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := join_width_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT)

# The places that use the rule are kernel-only. The join tunes 20 MHz without
# its calibration when the rule says so, and the link's width with it
# otherwise. The beacon a join waits for starts the authentication only
# through the rule's answer: for a narrow join it hands the widening to the
# command thread. The widening asks the rule, tunes with the calibration, and
# asks again before it starts the authentication.
wiring: $(CORE)/rtw_mlme_ext.c
	@awk '/^u8 join_cmd_hdl\(/ { p = 1 } \
	     p && /narrow = rtw_join_starts_narrow\(/ { a = 1; an = NR } \
	     p && an && NR == an + 1 { f = ($$0 ~ /&& !rtw_join_skips_beacon\(padapter\)$$/) } \
	     p && /WRITE_ONCE\(pmlmeext->join_width, rtw_join_begin\(narrow\)\);/ { if (a) b = 1 } \
	     p && /^\tif \(narrow\)$$/ { if (b) c = NR } \
	     p && c && NR == c + 1 { n = ($$0 ~ /^\t\tset_channel_bwmode\(padapter, pmlmeext->cur_channel, HAL_PRIME_CHNL_OFFSET_DONT_CARE, CHANNEL_WIDTH_20\);$$/) } \
	     p && c && NR == c + 3 { w = ($$0 ~ /^\t\trtw_join_tune\(padapter, u_ch, u_offset, u_bw\);$$/) } \
	     p && /HW_VAR_DO_IQK/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n && w && f && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: join_cmd_hdl() does not tune by rtw_join_starts_narrow(): 20 MHz without the calibration and only for a join that waits for a beacon, or the link's width with it"; exit 1; }
	@awk '/^static bool rtw_join_skips_beacon\(/ { p = 1 } \
	     p && /^#ifdef CONFIG_RTW_80211R$$/ { i = NR } \
	     p && i && NR == i + 1 && /^\treturn rtw_ft_roam\(padapter\);$$/ { ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: a fast-transition roam, which authenticates without waiting for a beacon, is not kept out of the narrow wait"; exit 1; }
	@awk '/^unsigned int OnBeacon\(/ { p = 1 } \
	     p && /switch \(rtw_join_on_beacon\(&join_width\)\) \{/ { s = 1 } \
	     p && /rtw_run_in_thread_cmd\(padapter, rtw_join_widen_hdl, padapter\)/ { if (s) q = 1 } \
	     p && /^\t\t\tdefault:$$/ { if (q) d = NR } \
	     p && /start_clnt_auth\(padapter\);/ { n++; if (d && NR == d + 1) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 1) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: OnBeacon() starts the authentication of a join other than through rtw_join_on_beacon()"; exit 1; }
	@awk '/^static void rtw_join_widen_hdl\(void \*ctx\)$$/ { p = 1 } \
	     p && /if \(!rtw_join_widen_due\(state, rtw_join_waits_for_beacon\(padapter\)\)\)/ { a = 1 } \
	     p && /rtw_mi_get_ch_setting_union_no_self\(padapter, NULL, NULL, NULL\) != 0$$/ { if (a) u = NR } \
	     p && u && NR == u + 1 && /&& rtw_chk_start_clnt_join\(padapter, &ch, &bw, &offset\) == _FAIL\) \{$$/ { v = 1 } \
	     p && /rtw_join_tune\(padapter, ch, offset, bw\);/ { if (a && v) b = 1; else bad = 1 } \
	     p && /if \(rtw_join_widened\(&state, rtw_join_waits_for_beacon\(padapter\)\)\)$$/ { if (b) c = 1 } \
	     p && /start_clnt_auth\(padapter\);/ { if (c) d = 1; else bad = 1 } \
	     p && /WRITE_ONCE\(pmlmeext->join_width, state\);/ { if (d) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: rtw_join_widen_hdl() does not widen and authenticate by the rule (due, the union when another interface holds the channel, tune, widened, authenticate, and only then the state)"; exit 1; }

$(OUT): main.c $(INC)/rtw_join_width.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
