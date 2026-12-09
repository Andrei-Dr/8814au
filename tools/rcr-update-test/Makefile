# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how the driver changes the receive configuration
# register (REG_RCR). It compiles the functions of the module that read and
# write the register, cut out of hal/hal_com.c whole, against a register that
# fails a read the way USB does (the read returns 0) and a firmware that sets
# its power-save bits in it.
#
#   make check          fixed cases + ITERS random operations against a model,
#                       under ASan and UBSan; the audit of the writers of the
#                       register (audit.sh) and its negative tests
#   make mutants        break the module's functions one way at a time in a
#                       scratch copy; every one must fail
#
CC ?= cc
ITERS ?= 20000
SEED ?= 0
INC ?= ../../include
HAL ?= ../../hal

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := rcr_update_test
SRC := $(HAL)/hal_com.c

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c shim.h extract.h $(INC)/hal_com_reg.h
	$(CC) $(CFLAGS) -o $@ main.c

# The module's functions, cut out whole. The three that the module exports
# are made static here.
extract.h: $(SRC)
	@awk '/^static inline u8 hw_var_rcr_config\(/ || /^static inline u8 hw_var_rcr_get\(/ { p = 1 } \
	     /^inline u8 rtw_hal_rcr_(check|add|clear)\(/ { printf "static "; p = 1 } \
	     p { print } p && /^}/ { p = 0; n++; print "" } \
	     END { exit !(n == 5) }' $(SRC) > $@ || \
		{ rm -f $@; echo "hal_com.c: the five functions of the RCR are not where this test cuts them"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.tmp audit.tmp
