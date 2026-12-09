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
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := stadel_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	./$(OUT)

$(OUT): main.c stadel_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

stadel_extract.h: $(INC)/rtw_event.h $(CORE)/rtw_mlme.c
	LC_ALL=C awk '/^struct stadel_event \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_event.h > $@
	LC_ALL=C awk 'index($$0, "void rtw_stadel_event_callback(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	@test "$$(grep -c '^struct stadel_event {' $@)" -eq 1 || { echo "stadel_extract.h: no struct stadel_event"; exit 1; }
	@test "$$(grep -c '^void rtw_stadel_event_callback(_adapter \*adapter, u8 \*pbuf)$$' $@)" -eq 1 || { echo "stadel_extract.h: no rtw_stadel_event_callback() body"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) stadel_extract.h *.dSYM mutant.tmp
