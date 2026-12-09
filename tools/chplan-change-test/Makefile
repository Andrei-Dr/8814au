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
#                       unload and a suspend, under ASan and UBSan; the audit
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

.PHONY: check mutants clean

check: $(OUT) $(SCAN)
	./$(OUT)
	./$(SCAN)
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

chplancmd_extract.h: $(CORE)/rtw_cmd.c
	awk '/^u8 _rtw_set_chplan_cmd\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^u8 _rtw_set_chplan_cmd(' $@ && grep -q '^}' $@ || \
		{ echo "$@: _rtw_set_chplan_cmd() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(SCAN) $(EXTRACTS) *.dSYM mutant.* audit.tmp scan.tmp fence.tmp mk.tmp mkall.tmp
