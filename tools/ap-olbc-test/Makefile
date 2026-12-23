# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how long a legacy BSS seen in a scan keeps an AP's BSS
# from 40 MHz: the newest sighting, its hold and its release, on a clock the
# test drives, the wrap of the clock included, and what the check of the
# scan results makes of it for olbc and olbc_ht (rtw_ap_legacy_bss_update()
# and the walk rtw_ap_check_scan(), cut whole out of ../../core/rtw_ap.c),
# wifi_spec included, and that the walk leaves the BSS's count of non-HT
# stations alone. It compiles the
# header the module itself is built from (../../include/rtw_ap_olbc.h), not
# a copy; the places in the driver that call them are held by
# tools/source-rules-test/ap-olbc.rules.
#
#   make check          the cases, with ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header and
#                       of the driver's file in turn; every such build must
#                       fail the tests
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
# the kernel builds with -Wno-pointer-sign; rtw_ap_check_scan() hands rtw_get_ie() a uint for its sint length
CFLAGS += -Wno-pointer-sign
OUT := ap_olbc_test
EXTRACT := $(dir $(OUT))extract.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

# the two functions, each from its first line to the first closing brace in column 0
$(EXTRACT): $(CORE)/rtw_ap.c
	@for f in rtw_ap_legacy_bss_update rtw_ap_check_scan; do \
		n=$$(grep -c "^static void $$f(" $(CORE)/rtw_ap.c); \
		[ "$$n" = 1 ] || { echo "rtw_ap.c: $$f() found $$n times, not once"; exit 1; }; done
	awk '/^static void rtw_ap_legacy_bss_update\(/ || /^static void rtw_ap_check_scan\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ap.c > $@

$(OUT): main.c $(INC)/rtw_ap_olbc.h $(EXTRACT)
	$(CC) $(CFLAGS) -DRTW_EXTRACT='"$(EXTRACT)"' -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.*
