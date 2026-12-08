# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the failure paths of the adapter's software init. It
# compiles rtw_init_drv_sw() and rtw_drv_add_vir_if() cut out of the driver's
# own source file, not copies, against stand-ins for the steps they call.
#
#   make check          each step of the init fails in turn, for the primary
#                       adapter and for a virtual one added to a primary that
#                       is set up (CONFIG_CONCURRENT_MODE): the steps before
#                       the failed one are taken back and no others, nothing
#                       that a virtual adapter still has as a copy of the
#                       primary's is freed or stopped, and the device object
#                       does not list the adapter that was freed; under ASan
#                       and UBSan, which see a second free and a use of the
#                       freed adapter; and in the source, the signal timer is
#                       armed by _rtw_init_recv_priv() only when it succeeds,
#                       which is what the stand-in does
#
CC ?= cc
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := drv_sw_init_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c init_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# The two functions, cut out of their source file whole.
init_extract.h: $(OSDEP)/os_intfs.c $(CORE)/rtw_recv.c
	awk '/^u8 rtw_init_drv_sw\(_adapter \*padapter\)$$/ { p = 1; sub(/^u8/, "static u8") } \
	     /^_adapter \*rtw_drv_add_vir_if\(_adapter \*primary_padapter,$$/ { p = 1; sub(/^_adapter/, "static _adapter") } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^static u8 rtw_init_drv_sw(' $@ && grep -q '^static _adapter \*rtw_drv_add_vir_if(' $@ && \
	 [ "$$(grep -c '^}' $@)" = 2 ] || \
		{ echo "init_extract.h: the functions not found in $<"; rm -f $@; exit 1; }
	@awk '/^sint _rtw_init_recv_priv\(/ { p = 1 } \
	     p && /^\tif \(res != _FAIL\)$$/ { c = 1; next } \
	     p && /rtw_set_signal_stat_timer\(precvpriv\);/ { n++; if (c != 1 || $$0 !~ /^\t\trtw_set_signal_stat_timer\(precvpriv\);$$/) bad = 1 } \
	     p { c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad) }' $(CORE)/rtw_recv.c || \
		{ echo "init_extract.h: _rtw_init_recv_priv() in $(CORE)/rtw_recv.c arms the signal timer when it fails too"; rm -f $@; exit 1; }

clean:
	rm -rf $(OUT) init_extract.h *.dSYM
