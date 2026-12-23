# SPDX-License-Identifier: GPL-2.0
#
# What an access point parks for stations in power save: the frames wait on
# the station's sleep queue, out of the one pool of transmit frames every
# station shares, until the station wakes, polls or sends a trigger frame.
# The code that parks and releases them is cut out of core/rtw_xmit.c whole
# (everything between the "#if defined(CONFIG_AP_MODE) || defined(CONFIG_TDLS)"
# that opens it and its #endif) and the PS-Poll branch out of core/rtw_recv.c,
# not copied; the pool, the station table, the two bitmaps and the beacon are
# modeled (shim.h).
#
#   make check          frames parked under the bound leave in order on wake,
#                       on PS-Poll and on a trigger frame, with the TIM bit;
#                       one station's queue never passes its bound and the
#                       oldest frame goes back to the pool; all queues
#                       together leave the reserve of the pool; a station in
#                       power save still parks while traffic to stations that
#                       are awake holds the pool; nothing is dropped for a
#                       station that is awake; an SA Query request owed to a
#                       dozing station goes out at its wake, a trigger or a
#                       PS-Poll with nothing parked, ahead of their answers
#                       -- under ASan and UBSan
#   make mutants        break the cut-out code one way at a time in a scratch
#                       copy; every one must fail the test
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN)
# the cut-out functions are the vendor code as it stands: its warnings are not this test's
VENDOR_WARN := -Wno-shadow -Wno-unused -Wno-unused-parameter -Wno-sign-compare
OUT := ap_sleepq_test
EXTRACTS := xmit_extract.h pspoll_extract.h ps_extract.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h $(EXTRACTS) pins
	$(CC) $(CFLAGS) $(VENDOR_WARN) -o $@ main.c

# the sizes the model takes from the driver's headers
.PHONY: pins
pins:
	@grep -qE '^#define NR_XMITFRAME[[:space:]]+256$$' $(INC)/xmit_osdep.h && \
	 grep -qE '^#define NUM_STA MACID_NUM_SW_LIMIT$$' $(INC)/sta_info.h && \
	 grep -qE '^#define MACID_NUM_SW_LIMIT 32$$' $(INC)/drv_conf.h || \
		{ echo "pins: the pool or the station table changed size; shim.h must follow"; exit 1; }

# the sleep-queue code, in the order of the file
xmit_extract.h: $(CORE)/rtw_xmit.c
	awk '/^#if defined\(CONFIG_AP_MODE\) [|][|] defined\(CONFIG_TDLS\)$$/ { p = 1 } p { print } p && /^#endif \/\* defined\(CONFIG_AP_MODE\) [|][|] defined\(CONFIG_TDLS\) \*\/$$/ { exit }' $< > $@
	@test "$$(grep -cE '^(sint xmitframe_enqueue_for_sleeping_sta|static void dequeue_xmitframes_to_sleeping_queue|void stop_sta_xmit|void wakeup_sta_to_xmit|void xmit_delivery_enabled_frames)\(' $@)" = 5 && \
	 test "$$(tail -1 $@ | grep -c '^#endif')" = 1 || \
		{ echo "$@: the sleep-queue code not found whole in $<"; rm -f $@; exit 1; }

# the PS-Poll branch of the control-frame handler: the body of its if
pspoll_extract.h: $(CORE)/rtw_recv.c
	awk '/^\tif \(get_frame_sub_type\(pframe\) == WIFI_PSPOLL\) \{$$/ { p = 1; next } /^\t\} else if \(get_frame_sub_type\(pframe\) == WIFI_NDPA\) \{$$/ { p = 0 } p { print }' $< > $@
	@test "$$(grep -c 'psta->sleepq_len--;' $@)" = 1 && test "$$(grep -c 'GetAid(pframe)' $@)" = 1 || \
		{ echo "$@: the PS-Poll branch not found in $<"; rm -f $@; exit 1; }

# a station's power-management bit and its trigger frames (process_pwrbit_data(), process_wmmps_data())
ps_extract.h: $(CORE)/rtw_recv.c
	awk '/^void process_pwrbit_data\(/ || /^void process_wmmps_data\(/ { p = 1 } p { print } p && /^}$$/ { p = 0; print "" }' $< > $@
	@test "$$(grep -cE '^void (process_pwrbit_data|process_wmmps_data)\(' $@)" = 2 || \
		{ echo "$@: the power-save receive functions not found in $<"; rm -f $@; exit 1; }

mutants:
	@sh mutants.sh

clean:
	rm -rf $(OUT) $(EXTRACTS) *.dSYM mutant.*
