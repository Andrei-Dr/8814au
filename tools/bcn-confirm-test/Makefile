# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that holds a channel switch announced by a
# frame nobody with a key stands behind (a beacon of the joined network, or
# an action frame on a link without management frame protection) pending
# until one full beacon interval has passed and no further beacon of the AP
# is due before it, and cancels it on a beacon without it. It compiles the
# header the module itself is built from (../../include/rtw_bcn_confirm.h),
# not a copy. Where the driver feeds it is held by source rules
# (../source-rules-test/beacon-link.rules).
#
#   make check          fixed cases and random histories against a model;
#                       ASan and UBSan
#   make hz-refusal     a kernel tick slower than RTW_CSA_CLOCK_STEP_MS is
#                       refused at compile time (part of check)
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := bcn_confirm_test

.PHONY: check hz-refusal mutants clean

check: $(OUT) hz-refusal
	./$(OUT)

# the header under __KERNEL__ with a stand-in <linux/param.h>: HZ 24 must not
# compile, HZ 100 must
hz-refusal:
	@rm -rf hz.tmp && mkdir -p hz.tmp/linux
	@printf '#include <stdint.h>\ntypedef uint8_t u8;\ntypedef uint16_t u16;\ntypedef uint32_t u32;\n#include "rtw_bcn_confirm.h"\n' > hz.tmp/probe.c
	@echo '#define HZ 24' > hz.tmp/linux/param.h
	@if $(CC) -fsyntax-only -D__KERNEL__ -I hz.tmp -iquote $(INC) hz.tmp/probe.c 2>/dev/null; then \
		echo "FAIL hz-refusal: the header compiles at HZ 24"; exit 1; fi
	@echo '#define HZ 100' > hz.tmp/linux/param.h
	@$(CC) -fsyntax-only -D__KERNEL__ -I hz.tmp -iquote $(INC) hz.tmp/probe.c || { \
		echo "FAIL hz-refusal: the header is refused at HZ 100"; exit 1; }
	@rm -rf hz.tmp
	@echo "hz-refusal: HZ 24 refused, HZ 100 taken"

$(OUT): main.c $(INC)/rtw_bcn_confirm.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.* hz.tmp
