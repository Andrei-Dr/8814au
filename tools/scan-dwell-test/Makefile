# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the dwell per channel a cfg80211 scan request names, as
# the survey takes it (include/rtw_scan_dwell.h). It compiles the header the
# module itself is built from (../../include), not a copy.
#
#   make check          fixed cases and every u16 dwell against a model,
#                       under ASan and UBSan; the survey a radio measurement
#                       request starts, on the driver's own function
#   make mutants        break the header one way at a time in a scratch
#                       copy; every such build must fail the test
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := scan_dwell_test
RM := rm_test
# the cut-out function is the vendor code as it stands: its warnings are not this test's
RM_WARN := -Wno-shadow -Wno-unused
HDRS := $(INC)/rtw_scan_dwell.h

.PHONY: check mutants clean

check: $(OUT) $(RM)
	./$(OUT)
	./$(RM)

$(OUT): main.c $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c

# The survey of a radio measurement request, on rm_sitesurvey() and the
# rtw_sitesurvey_cmd() it asks, cut out of their files whole: the duration a
# peer names sets no timer.
$(RM): rm_test.c rm_shim.h rm_extract.h cmd_extract.h
	$(CC) $(CFLAGS) $(RM_WARN) -o $@ rm_test.c

rm_extract.h: $(CORE)/rtw_rm.c
	awk '/^int rm_sitesurvey\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^int rm_sitesurvey(' $@ && grep -q '^}' $@ || \
		{ echo "$@: rm_sitesurvey() not found in $<"; rm -f $@; exit 1; }

cmd_extract.h: $(CORE)/rtw_cmd.c
	awk '/^u8 rtw_sitesurvey_cmd\(/ { p = 1; n++ } p { print } p && /^}/ { p = 0 } END { exit n == 1 ? 0 : 1 }' $< > $@ || \
		{ echo "$ rtw_sitesurvey_cmd() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(RM) rm_extract.h cmd_extract.h *.dSYM mutant.*
