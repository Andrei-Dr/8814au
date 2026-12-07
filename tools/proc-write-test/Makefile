# SPDX-License-Identifier: GPL-2.0
#
# User-space test of rtw_proc_write_str() (include/rtw_proc_write.h), the
# copy of a write to a proc file into the handler's string buffer. It
# compiles the driver's header as it is.
#
#   make check          every count around the buffer size (0, 1, size - 2,
#                       size - 1, size, size + 1) for the buffer sizes the
#                       handlers declare, a NULL user pointer and a failing
#                       copy, on heap blocks of exact size under ASan and
#                       UBSan: a byte past either block ends the run; a
#                       pointer or a wide array as the buffer must not
#                       compile
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := proc_write_test

.PHONY: check reject clean

check: $(OUT) reject
	./$(OUT)

$(OUT): main.c shim.h $(INC)/rtw_proc_write.h
	$(CC) $(CFLAGS) -o $@ main.c

# The control must compile and each misuse must not.
reject: reject.c shim.h $(INC)/rtw_proc_write.h
	@$(CC) $(CFLAGS) -fsyntax-only -DREJECT=0 reject.c || \
		{ echo "reject: the control (a byte array) does not compile"; exit 1; }
	@for r in 1 2; do \
		if $(CC) $(CFLAGS) -fsyntax-only -DREJECT=$$r reject.c 2>/dev/null; then \
			echo "reject: REJECT=$$r compiles; the buffer bound is not taken from an array"; \
			exit 1; \
		fi; \
	done
	@echo "reject: a pointer and a wide array do not compile"

clean:
	rm -rf $(OUT) $(OUT).dSYM
