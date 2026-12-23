# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a station-delete event does when its turn in the
# command queue comes (rtw_stadel_event_callback()), with the function and the
# event's layout cut out of the driver's own source, not copies. What it
# calls is recorded: the test holds which of the link's teardowns an event
# runs, by mode, by the state the link is in by then, and by the station it
# names.
#
#   make check          the events of a live link and of an IBSS peer, and the
#                       stale ones (an AP's left behind a new join, a peer's
#                       for a peer already deleted); ASan and UBSan
#
# With it, the end of a link the driver asks for itself (assoc_end.c: the
# disconnect step, rtw_disassoc_cmd(), free_assoc_resources_hdl() and
# is_client_associated_to_ap(), cut out
# the same way): the old link's deauthentication leaves while the AP's station
# entry is there to protect it, also when the disconnect command never ran.
#
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := stadel_test
END := assoc_end_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT) $(END)
	./$(OUT)
	./$(END)

$(OUT): main.c stadel_extract.h $(INC)/rtw_sta_session.h
	$(CC) $(CFLAGS) -o $@ main.c

stadel_extract.h: $(INC)/rtw_event.h $(CORE)/rtw_mlme.c
	LC_ALL=C awk '/^struct stadel_event \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_event.h > $@
	LC_ALL=C awk 'index($$0, "void rtw_stadel_event_callback(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	@test "$$(grep -c '^struct stadel_event {' $@)" -eq 1 || { echo "stadel_extract.h: no struct stadel_event"; exit 1; }
	LC_ALL=C awk 'index($$0, "void rtw_sta_timeout_event_callback(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	@test "$$(grep -c '^void rtw_stadel_event_callback(_adapter \*adapter, u8 \*pbuf)$$' $@)" -eq 1 || { echo "stadel_extract.h: no rtw_stadel_event_callback() body"; exit 1; }
	@test "$$(grep -c '^void rtw_sta_timeout_event_callback(_adapter \*adapter, u8 \*pbuf)$$' $@)" -eq 1 || { echo "stadel_extract.h: no rtw_sta_timeout_event_callback() body"; exit 1; }

$(END): assoc_end.c assoc_end_extract.h
	$(CC) $(CFLAGS) -o $@ assoc_end.c

assoc_end_extract.h: $(CORE)/rtw_cmd.c $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_wlan_util.c
	LC_ALL=C awk 'index($$0, "u8 rtw_disassoc_cmd(") == 1 && !/;$$/ { p = 1 } index($$0, "void free_assoc_resources_hdl(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { p = 0 }' $(CORE)/rtw_cmd.c > $@
	LC_ALL=C awk 'index($$0, "u8 disconnect_hdl(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme_ext.c >> $@
	LC_ALL=C awk 'index($$0, "int is_client_associated_to_ap(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_wlan_util.c >> $@
	@test "$$(grep -c '^int is_client_associated_to_ap(_adapter \*padapter)$$' $@)" -eq 1 || { echo "assoc_end_extract.h: no is_client_associated_to_ap() body"; exit 1; }
	@test "$$(grep -c '^u8 rtw_disassoc_cmd(_adapter \*padapter, u32 deauth_timeout_ms, int flags)' $@)" -eq 1 || { echo "assoc_end_extract.h: no rtw_disassoc_cmd() body"; exit 1; }
	@test "$$(grep -c '^void free_assoc_resources_hdl(_adapter \*padapter, u8 lock_scanned_queue)$$' $@)" -eq 1 || { echo "assoc_end_extract.h: no free_assoc_resources_hdl() body"; exit 1; }
	@test "$$(grep -c '^u8 disconnect_hdl(_adapter \*padapter, unsigned char \*pbuf)$$' $@)" -eq 1 || { echo "assoc_end_extract.h: no disconnect_hdl() body"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(END) stadel_extract.h assoc_end_extract.h *.dSYM mutant.tmp
