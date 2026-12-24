# SPDX-License-Identifier: GPL-2.0
#
# A change of the channel plan: the wiphy's channel flags are written under
# RTNL, each channel once; the channel set is replaced in one step under its
# lock; a scan follows the plan in force from its next step on. The rules are
# in ../../include/rtw_chplan_rules.h, which this compiles as the module does;
# the places that must use them, and every function that names the channel
# set, are held by audit.sh.
#
#   make check          the rules over every case and over sessions of an
#                       unload and a suspend, under ASan and UBSan; the
#                       fallback channel of a channel switch, and the rule
#                       of the set as each build compiles it; the audit
#                       of the source; the audit's negative tests
#   make mutants        break a rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := chplan_change_test
SCAN := scan_test
# the cut-out functions are the vendor code as it stands: its warnings are not this test's
SCAN_WARN := -Wno-shadow -Wno-unused
EXTRACTS := pick_extract.h survey_extract.h chplancmd_extract.h
FALLBACK := fallback_test
FB_EXTRACTS := chf_extract.h choose_extract.h switchfb_extract.h rule_extract.h

.PHONY: check mutants clean

check: $(OUT) $(SCAN) $(FALLBACK)
	./$(OUT)
	./$(SCAN)
	./$(FALLBACK)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c $(INC)/rtw_chplan_rules.h $(INC)/rtw_cmd_rules.h
	$(CC) $(CFLAGS) -o $@ main.c

# What the scan does with the channel set in force, on the driver's own functions cut
# out of their files whole: the step of a scan, the probe request, the result of a
# plan command that waits.
$(SCAN): scan_test.c scan_shim.h $(EXTRACTS) $(INC)/rtw_chplan_rules.h
	$(CC) $(CFLAGS) $(SCAN_WARN) -o $@ scan_test.c

pick_extract.h: $(CORE)/rtw_mlme_ext.c
	awk '/^static u8 sitesurvey_pick_ch_behavior\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^static u8 sitesurvey_pick_ch_behavior(' $@ && grep -q '^}' $@ || \
		{ echo "$@: sitesurvey_pick_ch_behavior() not found in $<"; rm -f $@; exit 1; }

survey_extract.h: $(CORE)/rtw_mlme_ext.c
	awk '/^void site_survey\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^void site_survey(' $@ && grep -q '^}' $@ || \
		{ echo "$@: site_survey() not found in $<"; rm -f $@; exit 1; }

$(FALLBACK): fallback_test.c fallback_shim.h $(FB_EXTRACTS) $(INC)/rtw_chplan_rules.h
	$(CC) $(CFLAGS) $(SCAN_WARN) -Wno-unused-parameter -o $@ fallback_test.c

# the choice of a channel and the rule of the set, in the order of the file
choose_extract.h: $(CORE)/rtw_mlme_ext.c
	awk '/^(int rtw_chset_search_ch|unsigned int rtw_chset_ch_rule|static bool rtw_chset_chbw_can_beacon|bool rtw_rfctl_chset_can_beacon|bool rtw_choose_shortest_waiting_ch)\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@test "$$(grep -cE '^(int rtw_chset_search_ch|unsigned int rtw_chset_ch_rule|static bool rtw_chset_chbw_can_beacon|bool rtw_rfctl_chset_can_beacon|bool rtw_choose_shortest_waiting_ch)\(' $@)" = 5 || \
		{ echo "$@: not all five functions found in $<"; rm -f $@; exit 1; }

# the rule of the set alone: compiled a second time, as a build with DFS master support has it
rule_extract.h: $(CORE)/rtw_mlme_ext.c
	awk '/^unsigned int rtw_chset_ch_rule\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^unsigned int rtw_chset_ch_rule(' $@ && grep -q '^}' $@ || \
		{ echo "$@: rtw_chset_ch_rule() not found in $<"; rm -f $@; exit 1; }

switchfb_extract.h: $(CORE)/rtw_cmd.c
	awk '/^static u8 rtw_dfs_ch_switch_fallback_ch\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^static u8 rtw_dfs_ch_switch_fallback_ch(' $@ && grep -q '^}' $@ || \
		{ echo "$@: rtw_dfs_ch_switch_fallback_ch() not found in $<"; rm -f $@; exit 1; }

# the RTW_CHF_ flags of the choice
chf_extract.h: $(INC)/rtw_mlme_ext.h
	awk '/^enum \{$$/ { b = $$0; e = 1; next } e { b = b "\n" $$0 } e && /^\};/ { if (b ~ /RTW_CHF_2G = BIT0/) print b; e = 0 }' $< > $@
	@grep -q 'RTW_CHF_NO_IR' $@ || { echo "$@: the RTW_CHF_ flags not found in $<"; rm -f $@; exit 1; }

# The channel an AP interface picks for itself: a part of `make check`. The
# choice and the rule of the set are those of the fallback test above; the
# function that asks them is cut out of core/rtw_ap.c whole.
APPICK := appick_test

.PHONY: appick-check
check: appick-check
appick-check: $(APPICK)
	./$(APPICK)

$(APPICK): appick_test.c appick_shim.h chf_extract.h choose_extract.h apchoose_extract.h apdecide_extract.h $(INC)/rtw_chplan_rules.h
	$(CC) $(CFLAGS) $(SCAN_WARN) -Wno-unused-parameter -o $@ appick_test.c

# the decision of an AP's channel and the question it asks a named channel;
# the decision says by a parameter of its own that its pick found no channel
apdecide_extract.h: $(CORE)/rtw_ap.c
	awk '/^(static u8 rtw_ap_ch_specific_chk|u8 rtw_ap_chbw_decision)\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@test "$$(grep -cE '^(static u8 rtw_ap_ch_specific_chk|u8 rtw_ap_chbw_decision)\(' $@)" = 2 || \
		{ echo "$@: not both functions found in $<"; rm -f $@; exit 1; }
	@grep -q 'bool \*no_pick)$$' $@ || \
		{ echo "FAIL $@: rtw_ap_chbw_decision() has no way to say that its pick found no channel (bool *no_pick) in $<"; rm -f $@; exit 1; }

apchoose_extract.h: $(CORE)/rtw_ap.c
	awk '/^static bool rtw_ap_choose_chbw\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^static bool rtw_ap_choose_chbw(' $@ && grep -q '^}' $@ || \
		{ echo "$@: rtw_ap_choose_chbw() not found in $<"; rm -f $@; exit 1; }

chplancmd_extract.h: $(CORE)/rtw_cmd.c
	awk '/^u8 _rtw_set_chplan_cmd\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^u8 _rtw_set_chplan_cmd(' $@ && grep -q '^}' $@ || \
		{ echo "$@: _rtw_set_chplan_cmd() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(SCAN) $(EXTRACTS) $(FALLBACK) $(FB_EXTRACTS) $(APPICK) apchoose_extract.h apdecide_extract.h *.dSYM mutant.* audit.tmp scan.tmp fence.tmp mk.tmp mkall.tmp
