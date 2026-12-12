# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule by which rtw_adaptivity_en picks the EDCCA mode
# in force: 0 normal, 1 ETSI adaptivity, 2 auto (ETSI adaptivity while the
# channel plan in force is ETSI, normal otherwise), any other value normal at
# load and ignored when written at runtime; and of the setting a tick takes
# from the module parameter.
# It compiles the header the module itself is built from
# (../../include/rtw_edcca_mode.h), not a copy.
#
#   make check          every setting and plan pair against a model, a walk
#                       of the setting through the tick, the
#                       table of the pairs the driver names, the plan
#                       value the header fixes against the enum the driver
#                       is built from, and the BB table row the header's
#                       restore value comes from; ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header, and
#                       the enum in a scratch copy of rtw_rf.h and the BB row
#                       in a scratch copy of the table, in turn; every such
#                       copy must fail
#
CC ?= cc
INC ?= ../../include
REGD ?= $(INC)/rtw_rf.h
BBTAB ?= ../../hal/phydm/rtl8814a/halhwimg8814a_bb.c

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := edcca_mode_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT)

# The header fixes the plan regulation auto compares against, for want of a
# driver include; the driver builds against the enum in include/rtw_rf.h. The
# two must say the same, or auto follows a plan that no plan table names.
# And the value leaving ETSI adaptivity restores: the header fixes the bits
# of R_0x8a0 the 8814A BB table brings the radio up with; if the table stops
# writing that row, the power-on value is no longer the one it fixes.
wiring: $(REGD) $(BBTAB)
	@awk '/TXPWR_LMT_ETSI = 3,/{ ok = 1 } END { exit !ok }' $(REGD) || \
		{ echo "wiring: TXPWR_LMT_ETSI in $(REGD) is no longer 3 (include/rtw_edcca_mode.h fixes it)"; exit 1; }
	@! grep -qE '^#[ \t]*(define|ifndef|ifdef)[ \t]+TXPWR_LMT_' $(INC)/rtw_edcca_mode.h || \
		{ echo "wiring: include/rtw_edcca_mode.h names an enumerator of $(REGD) to the preprocessor: its own macro name, so that include order cannot change the build"; exit 1; }
	@awk '/0x8A0, 0x00000013,/{ ok = 1 } END { exit !ok }' $(BBTAB) || \
		{ echo "wiring: the BB table $(BBTAB) no longer brings R_0x8a0 up as 0x00000013 (include/rtw_edcca_mode.h fixes its [1:0] as the power-on value)"; exit 1; }

$(OUT): main.c $(INC)/rtw_edcca_mode.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
