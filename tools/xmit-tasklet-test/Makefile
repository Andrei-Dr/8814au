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
#
# And what lets a waker start the tasklet without a look at the queues
# (rtw_mi_linking_done_xmit(), a channel switch, a reset): the xmit tasklet
# is set up in one place, to run rtl8814au_xmit_tasklet(), and that function
# tests the queues once, under the xmit lock, and gives the lock back before
# it leaves or sends (the run checks that too).
tasklet-sites: $(CORE)/rtw_xmit.c $(USB)/rtl8814au_xmit.c $(USB)/usb_ops_linux.c $(INC)/rtw_xmit.h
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
	@n=$$(cat $(CORE)/*.c $(USB)/*.c | grep -Ec 'tasklet_(init|setup)\(&[a-z_>.-]*xmit_tasklet'); \
	 awk '/tasklet_init\(&pxmitpriv->xmit_tasklet,$$/ { getline; ok += ($$0 ~ /^[ \t]+rtl8814au_xmit_tasklet,$$/) } \
	      END { exit ok != 1 }' $(USB)/rtl8814au_xmit.c && [ "$$n" = 1 ] || \
		{ echo "tasklet-sites: the xmit tasklet is not set up in exactly one place, to run rtl8814au_xmit_tasklet()"; exit 1; }
	@awk '/^void rtl8814au_xmit_tasklet\(/ { p = 1 } p && /^}/ { exit } \
	      p && /rtw_txframes_pending\(/ { n++; if (st != 1) bad = 1 } \
	      p && /^\t_enter_critical_bh\(&pxmitpriv->lock, &irqL\);$$/ { if (st) bad = 1; st = 1; next } \
	      p && /^\t_exit_critical_bh\(&pxmitpriv->lock, &irqL\);$$/ { if (st != 1 || !n) bad = 1; st = 2; next } \
	      p && st == 1 && /return|rtl8814au_xmitframe_complete|critical/ { bad = 1 } \
	      END { exit !(n == 1 && st == 2 && !bad) }' $(USB)/usb_ops_linux.c || \
		{ echo "tasklet-sites: rtl8814au_xmit_tasklet() does not test the queues once, inside one hold of the xmit lock given back before it goes on"; exit 1; }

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
	rm -rf $(OUT) gen *.dSYM mutant.*
