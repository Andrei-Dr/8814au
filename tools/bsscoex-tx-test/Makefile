# SPDX-License-Identifier: GPL-2.0
#
# User-space test of who sends a 20/40 BSS coexistence report after a scan:
# issue_action_BSSCoexistPacket(), cut whole out of ../../core/rtw_mlme_ext.c,
# with rtw_set_fixed_ie() and rtw_set_ie() out of ../../core/rtw_ieee80211.c,
# the interface states and check_fwstate() out of ../../include/rtw_mlme.h
# and the sequence numbers of ../../include/rtw_seq.h. The report is a
# station's to the AP it is linked with; the test drives the interface's
# state and the counts, calls the sender three times as the end of a scan
# does, and checks every frame the transmit path is handed, byte for byte.
# The place in the driver is also held by
# tools/source-rules-test/bsscoex-tx.rules.
#
#   make check          the cases, with ASan and UBSan
#   make mutants        break the sender's rule in a scratch copy of the
#                       driver's file in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
# the kernel builds with -Wno-pointer-sign and -Wno-address-of-packed-member: the sender
# hands an int length to the element helpers and takes the address of the packed
# header's frame control field
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) -Wno-pointer-sign \
	-Wno-address-of-packed-member $(SAN) -iquote $(INC)
OUT := bsscoex_tx_test
EXTRACT := $(dir $(OUT))extract.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

# each function from its first line to the first closing brace in column 0
$(EXTRACT): $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_ieee80211.c $(INC)/rtw_mlme.h
	@n=$$(grep -c '^void issue_action_BSSCoexistPacket(' $(CORE)/rtw_mlme_ext.c); \
	 [ "$$n" = 1 ] || { echo "rtw_mlme_ext.c: issue_action_BSSCoexistPacket() found $$n times, not once"; exit 1; }
	grep -E '^#define (WIFI_[A-Z_]+_STATE|WIFI_UNDER_LINKING|WIFI_SITE_MONITOR)[[:space:]]' $(INC)/rtw_mlme.h > $@
	awk '/^__inline static sint check_fwstate\(/ { p = 1 } p { print } p && /^}/ { exit }' $(INC)/rtw_mlme.h >> $@
	grep -E '^#define (CHK_MLME_STATE|MLME_IS_(STA|AP|ADHOC|ADHOC_MASTER|MESH|ASOC))\(' $(INC)/rtw_mlme.h >> $@
	awk '/^u8 \*rtw_set_fixed_ie\(/ || /^u8 \*rtw_set_ie$$/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ieee80211.c >> $@
	awk '/^void issue_action_BSSCoexistPacket\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme_ext.c >> $@

$(OUT): main.c $(INC)/rtw_seq.h $(EXTRACT)
	$(CC) $(CFLAGS) -DRTW_EXTRACT='"$(EXTRACT)"' -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.*
