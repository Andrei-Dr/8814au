# SPDX-License-Identifier: GPL-2.0
#
# ethtool -S power_save says whether power save can run on an interface: the
# build has LPS, the module was loaded with power save, power save is asked
# for and the interface is a station. The rule is in
# ../../include/rtw_ps_state.h, which this compiles as the module does, once
# as a build with LPS and once as one without; the row that must use it, with
# those four inputs, is read from ../../include/rtw_ethtool_stats.h as text.
#
#   make check          the rule over every combination of its inputs, in
#                       both builds, under ASan and UBSan; then the row
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := ps_state_test
ROW := RTW_STAT(power_save, gauge, interface, flag, policy, rtw_ps_can_run(RTW_PS_LPS_BUILT, adapter_to_pwrctl(self)->bLeisurePs, rtw_cfg80211_pwr_mgmt(self), MLME_IS_STA(self)))

.PHONY: check clean

check: $(OUT).lps $(OUT).nolps
	./$(OUT).lps
	./$(OUT).nolps
	@grep -qF '$(ROW)' $(INC)/rtw_ethtool_stats.h || { echo "FAIL rtw_ethtool_stats.h: no power_save row that reads rtw_ps_can_run() of the build, the module's power save, the request and the station role"; exit 1; }
	@echo "ps-state-test: the power_save row reads the rule with its four inputs"

$(OUT).lps: main.c $(INC)/rtw_ps_state.h
	$(CC) $(CFLAGS) -DCONFIG_LPS -o $@ main.c

$(OUT).nolps: main.c $(INC)/rtw_ps_state.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT).lps $(OUT).nolps *.dSYM
