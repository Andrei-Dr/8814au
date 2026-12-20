# SPDX-License-Identifier: GPL-2.0
#
# A channel switch that has no channel of the plan in force to go to: what it
# does with the frames the chip still holds for the links it ended. The tail
# of the switch, the drop it runs and the choice of a channel are cut out of
# core/rtw_cmd.c and core/rtw_mlme_ext.c whole (see the extract rules below),
# not copied; the power down/up pair they call, the chip's TX pause, the MAC
# IDs through the disconnect and the _netdev_open this build compiles are
# modeled on the driver (drop_shim.h), which is why the whole thing is in the
# default build: CONFIG_POWER_SAVING=n.
#
#   make check          the cases of the tail: the pause and the decision
#                       before the first disconnect, the cycle after the loop
#                       and before the wake, no wake on a failed up, the
#                       recovery through the compiled open, the parameter,
#                       every interface that keeps the chip off the cycle,
#                       the debug request and its one-shot -- under ASan and
#                       UBSan
#   make mutants        break the cut-out code one way at a time in a scratch
#                       copy; every one must fail the test
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
# the cut-out functions are the vendor code as it stands: its warnings are not this test's
DROP_WARN := -Wno-shadow -Wno-unused -Wno-unused-parameter
OUT := csa_tx_drop_test
EXTRACTS := chf_extract.h choose_extract.h switch_extract.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): drop_test.c drop_shim.h $(EXTRACTS) $(INC)/rtw_chplan_rules.h
	$(CC) $(CFLAGS) $(DROP_WARN) -o $@ drop_test.c

# the tail of the switch, its drop, its predicate, its shared disconnect,
# its debug request, its decision and the fallback of the choice, in the
# order of the file
switch_extract.h: $(CORE)/rtw_cmd.c
	awk '/^(static _adapter \*rtw_csa_tx_drop_other|static int rtw_csa_tx_drop_run|static void rtw_dfs_end_links|u8 rtw_csa_tx_drop_request|static u8 rtw_dfs_ch_switch_fallback_ch|void rtw_dfs_ch_switch_hdl)\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@test "$$(grep -cE '^(static _adapter \*rtw_csa_tx_drop_other|static int rtw_csa_tx_drop_run|static void rtw_dfs_end_links|u8 rtw_csa_tx_drop_request|static u8 rtw_dfs_ch_switch_fallback_ch|void rtw_dfs_ch_switch_hdl)\(' $@)" = 6 || \
		{ echo "$@: not all six functions found in $<"; rm -f $@; exit 1; }

# the choice of a channel and the rule of the set, in the order of the file
choose_extract.h: $(CORE)/rtw_mlme_ext.c
	awk '/^(int rtw_chset_search_ch|unsigned int rtw_chset_ch_rule|static bool rtw_chset_chbw_can_beacon|bool rtw_rfctl_chset_can_beacon|bool rtw_choose_shortest_waiting_ch)\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@test "$$(grep -cE '^(int rtw_chset_search_ch|unsigned int rtw_chset_ch_rule|static bool rtw_chset_chbw_can_beacon|bool rtw_rfctl_chset_can_beacon|bool rtw_choose_shortest_waiting_ch)\(' $@)" = 5 || \
		{ echo "$@: not all five functions found in $<"; rm -f $@; exit 1; }

# the RTW_CHF_ flags of the choice
chf_extract.h: $(INC)/rtw_mlme_ext.h
	awk '/^enum \{$$/ { b = $$0; e = 1; next } e { b = b "\n" $$0 } e && /^\};/ { if (b ~ /RTW_CHF_2G = BIT0/) print b; e = 0 }' $< > $@
	@grep -q 'RTW_CHF_NO_IR' $@ || { echo "$@: the RTW_CHF_ flags not found in $<"; rm -f $@; exit 1; }

mutants:
	@sh mutants.sh

clean:
	rm -rf $(OUT) $(EXTRACTS) *.dSYM mutant.*
