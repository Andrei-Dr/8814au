# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a peer's HT operation element may leave in the
# copy the driver keeps of it: the module's own HT_info_handler(), cut out of
# core/rtw_wlan_util.c whole (not copied), with the element's layout cut out
# of the driver's headers, run against elements.
#
#   make check     every case in a process of its own, under ASan and UBSan:
#                  an element is stored whole, one shorter than the copy
#                  leaves nothing of the element stored before, and one that
#                  does not fit is not stored and changes nothing
#   make mutants   take each of those rules out of a scratch copy of the
#                  source in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
# the cut-out function keeps locals the test leaves unused
CUT_WARN := -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(CUT_WARN) $(SAN) -iquote .
OUT := ht_op_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	./$(OUT)

$(OUT): main.c extract_types.h extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# the element's layout and the header an element is handed over with, as the
# driver's headers have them
extract_types.h: $(INC)/wifi.h $(INC)/wlan_bssdef.h
	LC_ALL=C awk '/^struct HT_info_element \{/ { p = 1 } p { print } p && /^\}/ { exit }' $(INC)/wifi.h > $@
	LC_ALL=C awk '/^typedef struct _NDIS_802_11_VARIABLE_IEs \{/ { p = 1 } p { print } p && /^\}/ { exit }' $(INC)/wlan_bssdef.h >> $@
	@[ "$$(grep -c '^struct HT_info_element {' $@)" = 1 ] && [ "$$(grep -c '^} NDIS_802_11_VARIABLE_IEs, \*PNDIS_802_11_VARIABLE_IEs;' $@)" = 1 ] || \
		{ echo "extract_types.h: the element's layout or the element header not found once in the driver's headers"; exit 1; }
	@grep -Eq '^#define _FALSE[[:space:]]+0$$' $(INC)/osdep_service.h || { echo "main.c: _FALSE is not 0 in include/osdep_service.h"; exit 1; }

extract.h: $(CORE)/rtw_wlan_util.c
	LC_ALL=C awk '/^void HT_info_handler\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_wlan_util.c > $@
	@[ "$$(grep -c '^void HT_info_handler(' $@)" = 1 ] || { echo "extract.h: HT_info_handler() not found once in $(CORE)/rtw_wlan_util.c"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT).dSYM extract_types.h extract.h mutant.tmp
