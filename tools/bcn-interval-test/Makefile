# SPDX-License-Identifier: GPL-2.0
#
# A BSS's beacon interval is the 2-byte field a beacon or probe response
# carries, stored as received (collect_bss_info()). The join keeps it
# (join_cmd_hdl(): get_beacon_interval()), and the station's TSF is set
# modulo it (hw_var_set_correct_tsf(): rtw_modular64()). An interval of 0
# is no timing to join by.
#
#   make check          every interval 0..65535 through get_beacon_interval()
#                       and the join's rule rtw_bcn_interval_joinable(): 0 is
#                       refused, every other value joins as before;
#                       rtw_modular64() and rtw_division64() answer 0 for a
#                       divisor of 0 and never divide by zero, and give the
#                       exact answer for divisors of up to 64 bits (do_div()
#                       takes only 32), under ASan and UBSan
#   make mutants        break the functions one way at a time in a scratch
#                       copy; every such build must fail the tests
#
# The functions are cut out of their source files whole, not copied.
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := bcn_interval_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c bcn_host.h bcn_cut.h
	$(CC) $(CFLAGS) -o $@ main.c

# get_beacon_interval() with the getter it reads through, the join's rule,
# and the two 64-bit helpers. Each name must be found once, except the rule:
# where the header has none, every interval joins (the driver before the rule).
bcn_cut.h: $(CORE)/rtw_wlan_util.c $(CORE)/rtw_mlme.c $(INC)/rtw_mlme_ext.h $(OSDEP)/osdep_service.c
	@rm -f $@
	@awk '/^u8 \*rtw_get_beacon_interval_from_ie\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	@awk '/^u16 get_beacon_interval\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_wlan_util.c >> $@
	@awk '/^static inline bool rtw_bcn_interval_joinable\(/ { p = 1 } p { print } p && /^}/ { exit }' $(INC)/rtw_mlme_ext.h >> $@
	@grep -q -E '^static inline bool rtw_bcn_interval_joinable\(' $@ || \
		printf 'static inline bool rtw_bcn_interval_joinable(u16 bcn_interval)\n{\n\t(void)bcn_interval;\n\treturn true;\n}\n#define BCN_RULE_ABSENT 1\n' >> $@
	@awk '/^u64 rtw_modular64\(/ { p = 1 } p { print } p && /^}/ { exit }' $(OSDEP)/osdep_service.c >> $@
	@awk '/^u64 rtw_division64\(/ { p = 1 } p { print } p && /^}/ { exit }' $(OSDEP)/osdep_service.c >> $@
	@n=$$(grep -c -E '^u8 \*rtw_get_beacon_interval_from_ie\(|^u16 get_beacon_interval\(|^static inline bool rtw_bcn_interval_joinable\(|^u64 rtw_(modular|division)64\(' $@); \
		[ "$$n" = 5 ] || { echo "bcn_cut.h: $$n of the 5 functions found"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) bcn_cut.h *.dSYM mutant.*
