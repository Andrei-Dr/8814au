# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that keeps a queued reset of the security
# state from clearing the settings of a newer connect. It compiles the
# header the module itself is built from (../../include/rtw_sec_epoch.h),
# not a copy.
#
#   make check          fixed cases and random sequences against a model; ASan and UBSan
#   make mutants        remove each rule from a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := sec_epoch_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT)

# The reset of an 802.1X association's security state zeroes the whole state
# around a list of members (rtw_sec_state_reset()). What the state holds of
# the module's options is not an association's: every member marked "from
# registry_priv" in struct security_priv is on that list, and so are the
# software-crypto counters, which the reset of any other association leaves
# alone. No host test reaches that function, so a member that drops off the
# list, or a new option copied into the state without it, fails here.
wiring: $(OSDEP)/mlme_linux.c $(INC)/rtw_security.h
	@n=0; for m in $$(awk '/^struct security_priv \{/ { p = 1 } \
			p && /from registry_priv/ { sub(/;.*/, "", $$2); print $$2 } \
			p && /^\};/ { exit }' $(INC)/rtw_security.h); do \
		n=$$((n + 1)); \
		grep -q "^[[:space:]]*RTW_SEC_KEEP($$m),$$" $(OSDEP)/mlme_linux.c || \
			{ echo "wiring: rtw_sec_state_reset() zeroes $$m, which is the module option's value and no association's"; exit 1; }; \
	done; \
	[ "$$n" -ge 2 ] || { echo "wiring: $$n members of struct security_priv are marked 'from registry_priv' (2 or more expected)"; exit 1; }
	@grep -q '^[[:space:]]*RTW_SEC_KEEP_RANGE(wep_sw_enc_cnt_bc, aes_sw_dec_cnt_uc),$$' $(OSDEP)/mlme_linux.c || \
		{ echo "wiring: rtw_sec_state_reset() zeroes the software-crypto counters of an 802.1X association only"; exit 1; }

$(OUT): main.c $(INC)/rtw_sec_epoch.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
