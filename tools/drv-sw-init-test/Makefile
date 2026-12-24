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
#                       which is what the stand-in does; and the steps
#                       that allocate
#                       (_rtw_init_cmd_priv(), _rtw_init_evt_priv(), _rtw_init_recv_priv() with
#                       usb_init_recv_priv(), _rtw_init_xmit_priv(),
#                       _rtw_init_sta_priv(), rtw_init_bcmc_stainfo(),
#                       rtw_init_pwrctrl_priv() with its workqueue, cut
#                       out with the buffer functions they call) run with
#                       every allocation failing in turn, on an adapter of
#                       their own and on a virtual interface's copy of a
#                       primary: a step that fails keeps nothing it
#                       allocated and frees nothing else (step_unwind.c);
#                       and rtw_alloc_stainfo() and rtw_init_bcmc_stainfo(),
#                       cut out with the pool's entry functions, on a table
#                       that runs empty, with its lock counted: the broadcast
#                       station always finds an entry (sta_pool.c)
#   make mutants        take one line of that taking back out of a scratch
#                       copy of the sources in turn; every such run must fail
#
CC ?= cc
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core
HAL ?= ../../hal

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := drv_sw_init_test
STEPS := step_unwind_test
POOL := sta_pool_test
# where the cut-out steps are made (mutants.sh: a scratch directory of its own)
STEPS_H ?= steps_extract.h
# the cut-out steps are the vendor's code as it stands: its warnings are not this test's
STEPS_WARN := -Wall -Wno-unused -Wno-sign-compare

.PHONY: check mutants clean

check: $(OUT) $(STEPS) $(POOL)
	./$(OUT)
	./$(STEPS)
	./$(POOL)

$(POOL): sta_pool.c pool_extract.h
	$(CC) -std=gnu11 -O1 -g -fno-omit-frame-pointer $(STEPS_WARN) $(SAN) -iquote . -iquote ../../include -o $@ sta_pool.c

# The station table's allocation, cut out whole.
pool_extract.h: $(CORE)/rtw_sta_mgt.c
	awk '/^static void rtw_stainfo_start_use\(/ || /^static struct sta_info \*rtw_sta_entry_get\(/ || /^static void rtw_sta_entry_put\(/ || \
	     /^static bool rtw_sta_owed_to\(/ || /^static bool rtw_sta_owed_walk\(/ || \
	     /^static struct sta_info \*rtw_alloc_stainfo_entry\(/ || /^struct\tsta_info \*rtw_alloc_stainfo\(/ || \
	     /^u32 rtw_init_bcmc_stainfo\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $^ > $@
	@[ "$$(grep -c '^}' $@)" = 8 ] || \
		{ echo "pool_extract.h: not all eight functions found in the source"; rm -f $@; exit 1; }

$(STEPS): step_unwind.c $(STEPS_H)
	$(CC) -std=gnu11 -O1 -g -fno-omit-frame-pointer $(STEPS_WARN) $(SAN) -iquote . -iquote $(dir $(STEPS_H)) -o $@ step_unwind.c

# The steps and the buffer functions they call, cut out whole; the buffer
# functions first, as their callers come after them.
$(STEPS_H): $(OSDEP)/xmit_linux.c $(OSDEP)/recv_linux.c $(HAL)/hal_hci/hal_usb.c $(CORE)/rtw_cmd.c $(CORE)/rtw_recv.c $(CORE)/rtw_xmit.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_pwrctrl.c
	awk '/^int rtw_os_xmit_resource_alloc\(/ || /^void rtw_os_xmit_resource_free\(/ || \
	     /^int rtw_os_recvbuf_resource_alloc\(/ || /^int rtw_os_recvbuf_resource_free\(/ || \
	     /^int\tusb_init_recv_priv\(/ || /^sint\t_rtw_init_cmd_priv\(/ || /^sint _rtw_init_evt_priv\(/ || \
	     /^sint _rtw_init_recv_priv\(/ || /^s32\t_rtw_init_xmit_priv\(/ || \
	     /^u32\t_rtw_init_sta_priv\(/ || /^u32 rtw_init_bcmc_stainfo\(/ || \
	     /^u8 rtw_init_pwrctrl_priv\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $^ > $@
	@[ "$$(grep -c '^}' $@)" = 12 ] || \
		{ echo "$ not all twelve functions found in the sources"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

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
	rm -rf $(OUT) $(STEPS) $(POOL) init_extract.h steps_extract.h pool_extract.h *.dSYM mutant.*
