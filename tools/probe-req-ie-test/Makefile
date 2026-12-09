# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the IEs user space asks an interface to add to its probe
# requests (WPS, P2P, WFD). It compiles rtw_probe_req_ie_slot(),
# rtw_mlme_set_probe_req_ie() and rtw_mlme_copy_probe_req_ies(), with the
# enum that names the IEs, cut out of the driver's own source, not copies.
#
#   make check          what a set, a drop and a copy leave (ASan, UBSan);
#                       then setters and readers on several threads at once
#                       under ThreadSanitizer: every copy is one whole set
#                       of each IE, nothing is read or freed unlocked, and
#                       nothing is allocated or freed under the lock
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
BASE := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) -iquote . -pthread
ASAN := -fsanitize=address,undefined -fno-sanitize-recover=all
TSAN := -fsanitize=thread
OUT := probe_req_ie_test_asan probe_req_ie_test_tsan

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	./probe_req_ie_test_asan
	TSAN_OPTIONS=halt_on_error=1:exitcode=66 ./probe_req_ie_test_tsan

probe_req_ie_test_asan: main.c probe_req_ie_extract.h
	$(CC) $(BASE) $(ASAN) -o $@ main.c

probe_req_ie_test_tsan: main.c probe_req_ie_extract.h
	$(CC) $(BASE) $(TSAN) -o $@ main.c

probe_req_ie_extract.h: $(INC)/rtw_mlme.h $(CORE)/rtw_mlme.c
	LC_ALL=C awk '/^enum rtw_probe_req_ie \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_mlme.h > $@
	LC_ALL=C awk '/^static u8 \*\*rtw_probe_req_ie_slot\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	LC_ALL=C awk '/^int rtw_mlme_set_probe_req_ie\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	LC_ALL=C awk '/^u32 rtw_mlme_copy_probe_req_ies\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@
	@for f in 'enum rtw_probe_req_ie {' 'static u8 \*\*rtw_probe_req_ie_slot(' 'int rtw_mlme_set_probe_req_ie(' 'u32 rtw_mlme_copy_probe_req_ies('; do \
		grep -q "^$$f" $@ || { echo "probe_req_ie_extract.h: $$f not found"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) probe_req_ie_extract.h *.dSYM mutant.tmp
