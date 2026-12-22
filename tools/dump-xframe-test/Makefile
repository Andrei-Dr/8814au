# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what rtw_dump_xframe() does with a frame it cannot send
# because it came in more than one fragment, and of what
# rtw_hal_mgnt_xmit() does with a management frame that needed protection
# and could not get it. It compiles those functions, and the one
# rtw_dump_xframe() calls for the log, cut out of the driver's own source
# files, not a copy, against counted stand-ins for what they call.
#
#   make check          the test, under ASan and UBSan
#   make mutants        proof that the test can fail: every change mutants.sh
#                       makes to the driver must fail the run
#
CC ?= cc
USB ?= ../../hal/rtl8814a/usb
HAL ?= ../../hal
# where the cut functions go: mutants.sh builds from a scratch copy of the driver into a directory of its own
GEN ?= gen

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(GEN)
OUT := dump_xframe_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(GEN)/dump_extract.h $(GEN)/mgmt_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# rtw_dump_xframe() and the function that logs a dropped frame, cut out whole
$(GEN)/dump_extract.h: $(USB)/rtl8814au_xmit.c
	@mkdir -p $(GEN)
	awk '/^static (void|s32) (rtw_dump_xframe_frag_drop|rtw_dump_xframe)\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^static s32 rtw_dump_xframe(' $@ || \
		{ echo "dump_extract.h: rtw_dump_xframe() not found in $<"; rm -f $@; exit 1; }

# rtw_hal_mgnt_xmit(), cut out whole: the refused management frame and its rate-limited log
$(GEN)/mgmt_extract.h: $(HAL)/hal_intf.c
	@mkdir -p $(GEN)
	awk '/^s32\trtw_hal_mgnt_xmit\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q 'rtw_hal_mgnt_xmit(_adapter \*padapter' $@ || \
		{ echo "mgmt_extract.h: rtw_hal_mgnt_xmit() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) gen *.dSYM mutant.*
