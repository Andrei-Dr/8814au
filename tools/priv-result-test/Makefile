# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the result private ioctl handlers give back. It compiles
# rtw_wx_read32(), rtw_wps_start(), rtw_p2p_setDN(), rtw_p2p_set(),
# rtw_priv_set(), rtw_priv_get(), rtw_test(), rtw_priv_set_str() and the
# vendor IE handlers (rtw_vendor_ie_set(), rtw_vendor_ie_get() and the two
# they read the slots with) cut out of the driver's own source file, not
# copies, with stubs for what they call.
#
#   make check          under ASan and UBSan, built with CONFIG_MP_INCLUDED
#                       and without: an error a handler runs into (a failed
#                       copy, a command it refuses, the answer of the handler
#                       it hands the command on to, an MP command in a build
#                       without MP) is what it returns; every block is freed
#                       with the size it was allocated with; "wps_start"
#                       takes its int from the request, where the wireless
#                       extensions put it, and reads no user memory; a vendor
#                       IE set answers 0 or -EINVAL, checks the element whole
#                       before it touches the slot, and a clear zeroes that
#                       slot alone; a vendor IE get answers its error, and
#                       reads a slot number and writes a reply only within
#                       their blocks; both read each number whole and refuse
#                       one past a u32 rather than wrap it
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run must fail
#
CC ?= cc
OSDEP ?= ../../os_dep/linux
GEN ?= gen

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function \
	-Wno-pointer-sign -Wno-format -Wno-sign-compare \
	-Wno-deprecated-declarations -Wno-unused-but-set-variable
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(GEN)
OUT := priv_result_test
OUT_MP := priv_result_test_mp
HANDLERS := rtw_wx_read32|rtw_wps_start|rtw_p2p_set_intent|rtw_p2p_set_listen_ch|rtw_p2p_set_op_ch|rtw_p2p_profilefound|rtw_p2p_setDN|rtw_p2p_set|rtw_priv_set|rtw_priv_get|rtw_test|rtw_priv_set_str|rtw_vendor_ie_u32|rtw_vendor_ie_get_raw_data|rtw_vendor_ie_get_data|rtw_vendor_ie_get|rtw_vendor_ie_set

.PHONY: check mutants clean

check: $(OUT) $(OUT_MP)
	./$(OUT)
	./$(OUT_MP)

$(GEN)/priv_extract.h: $(OSDEP)/ioctl_linux.c
	@mkdir -p $(GEN)
	@awk '/^#define RTW_(P2P|PRIV)_SET_SIZE\t/ { print } /^(static )?int ($(HANDLERS))\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@[ "$$(grep -cE '^(static )?int ($(HANDLERS))\(' $@)" = 17 ] && [ "$$(grep -cE '^#define RTW_(P2P|PRIV)_SET_SIZE' $@)" = 2 ] || \
		{ echo "priv_extract.h: the seventeen functions, RTW_P2P_SET_SIZE and RTW_PRIV_SET_SIZE are not each defined once in $<"; rm -f $@; exit 1; }

$(OUT): main.c $(GEN)/priv_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

$(OUT_MP): main.c $(GEN)/priv_extract.h
	$(CC) $(CFLAGS) -DCONFIG_MP_INCLUDED -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT_MP) $(GEN) *.dSYM mutant.tmp
