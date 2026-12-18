# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the USB xmit tasklet. It compiles
# rtl8814au_xmit_tasklet() cut out of the driver's own source file, not a
# copy, against counted stand-ins for the functions it calls.
#
#   make check          the source check (tasklet-sites), then the tasklet
#                       with and without data frames queued, under ASan and
#                       UBSan
#   make mutants        proof that the test can fail: every change mutants.sh
#                       makes to the driver must fail the run
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
USB ?= ../../hal/rtl8814a/usb
# where the cut function goes: mutants.sh builds from a scratch copy of the driver into a directory of its own
GEN ?= gen

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(GEN)
OUT := xmit_tasklet_test

.PHONY: check tasklet-sites mutants clean

check: tasklet-sites $(OUT)
	./$(OUT)

# Source check: what lets the tasklet leave when rtw_txframes_pending() finds
# nothing. The data loop gets its frames from rtw_dequeue_xframe() over the
# hwxmits, there are four of them, they are the four queues of the access
# categories, and rtw_txframes_pending() tests exactly those four.
tasklet-sites: $(CORE)/rtw_xmit.c $(USB)/rtl8814au_xmit.c $(INC)/rtw_xmit.h
	@grep -Eq '^#define[[:space:]]+HWXMIT_ENTRY[[:space:]]+4[[:space:]]*$$' $(INC)/rtw_xmit.h || \
		{ echo "tasklet-sites: HWXMIT_ENTRY is not 4"; exit 1; }
	@awk '/^s32 rtw_txframes_pending\(/ { p = 1 } p && /^}/ { exit } \
	      p && /_rtw_queue_empty\(&pxmitpriv->(be|bk|vi|vo)_pending\) == _FALSE/ { n++ } \
	      p && /->[a-z_]*_pending/ && !/_rtw_queue_empty\(&pxmitpriv->(be|bk|vi|vo)_pending\) == _FALSE/ { bad = 1 } \
	      END { exit !(n == 4 && !bad) }' $(CORE)/rtw_xmit.c && \
	 awk '/pxmitpriv->hwxmit_entry == 4\) \{/ { p = 1 } p && /^\t\} else \{/ { exit } \
	      p && /hwxmits\[[0-3]\] \.sta_queue = &pxmitpriv->(be|bk|vi|vo)_pending;/ { n++ } \
	      END { exit n != 4 }' $(CORE)/rtw_xmit.c || \
		{ echo "tasklet-sites: rtw_txframes_pending() does not test exactly the four queues the hwxmits are made of"; exit 1; }
	@awk '/^(static[ \t]+)?s32[ \t]+rtl8814au_xmitframe_complete[ \t]*\(/ { f++ } \
	      f == 1 { b = b " " $$0 } f == 1 && /^}/ { exit } \
	      END { n = gsub(/rtw_dequeue_xframe[ \t]*\(/, "&", b); \
		    ok = b ~ /rtw_dequeue_xframe[ \t]*\([ \t]*pxmitpriv[ \t]*,[ \t]*pxmitpriv->hwxmits[ \t]*,[ \t]*pxmitpriv->hwxmit_entry[ \t]*\)/; \
		    exit !(f >= 1 && n == 1 && ok) }' $(USB)/rtl8814au_xmit.c || \
		{ echo "tasklet-sites: rtl8814au_xmitframe_complete() does not take its frames from one call of rtw_dequeue_xframe() over the hwxmits"; exit 1; }

$(OUT): main.c $(GEN)/tasklet_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# the tasklet, cut out of its source file whole
$(GEN)/tasklet_extract.h: $(USB)/usb_ops_linux.c
	@mkdir -p $(GEN)
	awk '/^void rtl8814au_xmit_tasklet\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^void rtl8814au_xmit_tasklet(' $@ || \
		{ echo "tasklet_extract.h: rtl8814au_xmit_tasklet() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) gen *.dSYM mutant.tmp
