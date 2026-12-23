# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the result private ioctl handlers give back. It compiles
# rtw_wx_read32(), rtw_wps_start(), rtw_p2p_setDN(), rtw_p2p_set(),
# rtw_priv_set(), rtw_priv_get(), rtw_test(), rtw_priv_set_str() and the
# vendor IE handlers (rtw_vendor_ie_set(), rtw_vendor_ie_get() and the two
# they read the slots with) cut out of the driver's own source file, and the
# vendor IE slot functions, rtw_build_vendor_ie() and the end of a frame's
# room it takes (rtw_mgnt_frame_end()) cut out of
# core/rtw_mlme.c and core/rtw_mlme_ext.c, not copies, with stubs for what
# they call (the driver's spinlock is a mutex).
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
#                       one past a u32 rather than wrap it; a frame gets the
#                       slots its bit names that fit whole in what is left
#                       of its xmit buffer, and nothing past it. Then once
#                       more under
#                       ThreadSanitizer, where a slot set and cleared on one
#                       thread while frames are built and the slot is read
#                       back on two others must give whole states only, and
#                       a slot access outside its lock fails the run
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run must fail
#
CC ?= cc
OSDEP ?= ../../os_dep/linux
GEN ?= gen
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
TSAN := -fsanitize=thread
# ThreadSanitizer knows the address ranges a process may use. A kernel that
# randomizes mappings by more bits than the runtime expects puts the binary or
# a library outside them, and the run stops before main() ("unexpected memory
# mapping", or a segmentation fault): in most runs, not in all. Where setarch
# can turn the randomization off for one process (Linux, where it is allowed)
# the run starts that way; what the sanitizer checks is the same.
NOASLR := $(shell setarch "$$(uname -m)" -R true 2>/dev/null && echo "setarch $$(uname -m) -R")
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function \
	-Wno-pointer-sign -Wno-format -Wno-sign-compare \
	-Wno-deprecated-declarations -Wno-unused-but-set-variable
BASE := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) -iquote $(GEN) -pthread
CFLAGS := $(BASE) $(SAN)
OUT := priv_result_test
OUT_MP := priv_result_test_mp
OUT_TSAN := priv_result_test_tsan
HANDLERS := rtw_wx_read32|rtw_wps_start|rtw_p2p_set_intent|rtw_p2p_set_listen_ch|rtw_p2p_set_op_ch|rtw_p2p_profilefound|rtw_p2p_setDN|rtw_p2p_set|rtw_priv_set|rtw_priv_get|rtw_test|rtw_priv_set_str|rtw_vendor_ie_u32|rtw_vendor_ie_get_raw_data|rtw_vendor_ie_get_data|rtw_vendor_ie_get|rtw_vendor_ie_set
# the vendor IE slots' own functions (core/rtw_mlme.c) and the frame builders' one (core/rtw_mlme_ext.c),
# with the end of a frame's room that one takes (MGNT_END)
VIE_FNS := rtw_vendor_ie_publish|rtw_vendor_ie_copy|rtw_vendor_ie_append|rtw_build_vendor_ie
VIE_COUNT := 4
MGNT_END := static inline u8 \*rtw_mgnt_frame_end

.PHONY: check mutants clean

check: $(OUT) $(OUT_MP) $(OUT_TSAN)
	./$(OUT)
	./$(OUT_MP)
	@[ -n "$(NOASLR)" ] || [ "$$(uname -s)" != Linux ] || \
		echo "note: setarch -R does not work here, so the next run starts with address randomization on; if it stops before main(), that is why (NOASLR in this Makefile)"
	TSAN_OPTIONS=halt_on_error=1:exitcode=66 $(NOASLR) ./$(OUT_TSAN)

$(GEN)/vendor_ie_extract.h: $(CORE)/rtw_mlme.c $(CORE)/rtw_mlme_ext.c
	@mkdir -p $(GEN)
	@awk '/^(void|u32) ($(VIE_FNS))\(/ || /^$(MGNT_END)\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $^ > $@
	@[ "$$(grep -cE '^(void|u32) ($(VIE_FNS))\(' $@)" = $(VIE_COUNT) ] && [ "$$(grep -cE '^$(MGNT_END)\(' $@)" = 1 ] || \
		{ echo "vendor_ie_extract.h: $(VIE_FNS) and rtw_mgnt_frame_end are not each defined once in $^"; rm -f $@; exit 1; }

$(GEN)/priv_extract.h: $(OSDEP)/ioctl_linux.c
	@mkdir -p $(GEN)
	@awk '/^#define RTW_(P2P|PRIV)_SET_SIZE\t/ { print } /^(static )?int ($(HANDLERS))\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@[ "$$(grep -cE '^(static )?int ($(HANDLERS))\(' $@)" = 17 ] && [ "$$(grep -cE '^#define RTW_(P2P|PRIV)_SET_SIZE' $@)" = 2 ] || \
		{ echo "priv_extract.h: the seventeen functions, RTW_P2P_SET_SIZE and RTW_PRIV_SET_SIZE are not each defined once in $<"; rm -f $@; exit 1; }

$(OUT): main.c $(GEN)/priv_extract.h $(GEN)/vendor_ie_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

$(OUT_MP): main.c $(GEN)/priv_extract.h $(GEN)/vendor_ie_extract.h
	$(CC) $(CFLAGS) -DCONFIG_MP_INCLUDED -o $@ main.c

$(OUT_TSAN): main.c $(GEN)/priv_extract.h $(GEN)/vendor_ie_extract.h
	$(CC) $(BASE) $(TSAN) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT_MP) $(OUT_TSAN) $(GEN) *.dSYM mutant.tmp
