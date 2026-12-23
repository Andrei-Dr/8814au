# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the IEs user space hands an interface (hostapd,
# wpa_supplicant) for its beacons, probe requests and responses, and
# association requests and responses. It compiles rtw_mlme_set_ie(),
# rtw_mlme_get_ie(), rtw_mlme_put_ie() and rtw_mlme_copy_ies(), with the ids
# and the block they keep, cut out of the driver's own source, not copies.
#
#   make check          what a set, a drop, a copy and a hold leave (ASan,
#                       UBSan); then setters, copiers and holders on several
#                       threads at once under ThreadSanitizer: every copy and
#                       every held IE is one whole set, nothing is read or
#                       swapped unlocked, nothing is allocated or freed under
#                       the lock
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
# ThreadSanitizer knows the address ranges a process may use. A kernel that
# randomizes mappings by more bits than the runtime expects puts the binary or
# a library outside them, and the run stops before main() ("unexpected memory
# mapping", or a segmentation fault): in most runs, not in all. Where setarch
# can turn the randomization off for one process (Linux, where it is allowed)
# the run starts that way; what the sanitizer checks is the same.
NOASLR := $(shell setarch "$$(uname -m)" -R true 2>/dev/null && echo "setarch $$(uname -m) -R")
OUT := mlme_ie_test_asan mlme_ie_test_tsan
FNS := 'int rtw_mlme_set_ie(' 'struct rtw_mlme_ie \*rtw_mlme_get_ie(' 'void rtw_mlme_put_ie(' 'u32 rtw_mlme_copy_ies_room(' 'u32 rtw_mlme_copy_ies('

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	./mlme_ie_test_asan
	@[ -n "$(NOASLR)" ] || [ "$$(uname -s)" != Linux ] || \
		echo "note: setarch -R does not work here, so the next run starts with address randomization on; if it stops before main(), that is why (NOASLR in this Makefile)"
	TSAN_OPTIONS=halt_on_error=1:exitcode=66 $(NOASLR) ./mlme_ie_test_tsan

mlme_ie_test_asan: main.c mlme_ie_extract.h
	$(CC) $(BASE) $(ASAN) -o $@ main.c

mlme_ie_test_tsan: main.c mlme_ie_extract.h
	$(CC) $(BASE) $(TSAN) -o $@ main.c

mlme_ie_extract.h: $(INC)/rtw_mlme.h $(CORE)/rtw_mlme.c
	LC_ALL=C awk '/^enum rtw_mlme_ie_id \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_mlme.h > $@
	LC_ALL=C awk '/^#define RTW_MLME_IE_ALL / { print; exit }' $(INC)/rtw_mlme.h >> $@
	LC_ALL=C awk '/^struct rtw_mlme_ie \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_mlme.h >> $@
	echo 'struct mlme_priv { _lock ie_lock; struct rtw_mlme_ie *ie[RTW_MLME_IE_NUM]; };' >> $@
	echo 'void rtw_mlme_put_ie(struct rtw_mlme_ie *blk);' >> $@
	for f in $(FNS); do \
		F="$$f" LC_ALL=C awk 'BEGIN { f = ENVIRON["F"]; gsub(/\\/, "", f) } index($$0, f) == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme.c >> $@; done
	@for f in 'enum rtw_mlme_ie_id {' '#define RTW_MLME_IE_ALL ' 'struct rtw_mlme_ie {' $(FNS); do \
		test "$$(grep -c "^$$f" $@)" -ge 1 || { echo "mlme_ie_extract.h: $$f not found"; exit 1; }; done
	@test "$$(grep -c '^void rtw_mlme_put_ie(struct rtw_mlme_ie \*blk)$$' $@)" -eq 1 || { echo "mlme_ie_extract.h: no rtw_mlme_put_ie() body"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) mlme_ie_extract.h *.dSYM mutant.tmp
