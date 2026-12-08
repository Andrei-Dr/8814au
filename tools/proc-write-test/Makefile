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
#                       compile; and in the two files of proc write
#                       handlers no copy_from_user() is left outside the
#                       helper but the RX self-test's copy into its skb, and
#                       no "count > sizeof(" bound (a write of the buffer's
#                       exact size has no room for the terminator)
#                       and rtw_wowlan_parser_pattern_cmd(), cut out of its
#                       source file, on patterns up to and past
#                       MAX_WKFM_PATTERN_SIZE bytes, with the content and
#                       mask in heap blocks of their exact size
#                       and rtw_efuse_cmd_from_user(), cut out of its source
#                       file, on command strings up to and past the reply
#                       block of the efuse private ioctls, a heap block of
#                       its exact size; the two efuse handlers have no copy
#                       from user space left outside it, and the ioctls they
#                       are called through declare a reply of that size;
#                       the most bytes a read command prints fill the block
#                       and no more, and each of the four read commands that
#                       print a caller's count of bytes has that bound
#
CC ?= cc
INC ?= ../../include
DRV ?= ../..
HANDLERS := $(DRV)/core/rtw_debug.c $(DRV)/os_dep/linux/rtw_proc.c

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := proc_write_test
WOW := wow_pattern_test
EFUSE := efuse_cmd_test
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux

.PHONY: check reject sources clean

check: $(OUT) $(WOW) $(EFUSE) reject sources
	./$(OUT)
	./$(WOW)
	./$(EFUSE)

$(OUT): main.c shim.h $(INC)/rtw_proc_write.h
	$(CC) $(CFLAGS) -o $@ main.c

$(WOW): wow_test.c wow_extract.h $(INC)/rtw_pwrctrl.h
	@grep -q '^#define MAX_WKFM_SIZE[[:space:]]*16[[:space:]]' $(INC)/rtw_pwrctrl.h && \
	grep -q '^#define MAX_WKFM_PATTERN_SIZE[[:space:]]*128$$' $(INC)/rtw_pwrctrl.h || \
		{ echo "$(WOW): the sizes in $(INC)/rtw_pwrctrl.h are not the test's"; exit 1; }
	$(CC) $(CFLAGS) -Wno-pointer-sign -Wno-unused-variable -o $@ wow_test.c

# The parser, cut out of its source file whole.
wow_extract.h: $(CORE)/rtw_wlan_util.c
	awk '/^bool rtw_wowlan_parser_pattern_cmd\(/ { p = 1; sub(/^bool/, "static bool") } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q 'rtw_wowlan_parser_pattern_cmd(' $@ && grep -q '^}' $@ || \
		{ echo "wow_extract.h: the parser not found in $<"; rm -f $@; exit 1; }

$(EFUSE): efuse_cmd_test.c efuse_cmd_extract.h shim.h $(INC)/rtw_proc_write.h
	$(CC) $(CFLAGS) -o $@ efuse_cmd_test.c

# The bound and the copy, cut out of their source file whole. The handlers
# that use them must have no copy of their own left, and the private ioctls
# they are called through (SIOCIWFIRSTPRIV + 0x0F, and + 0x1B outside MP
# builds) must declare the reply size the bound is.
efuse_cmd_extract.h: $(OSDEP)/ioctl_linux.c
	awk '/^#define RTW_EFUSE_(EXTRA_SIZE|REPLY_BYTES)/ { print } /^static int rtw_efuse_cmd_from_user\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^#define RTW_EFUSE_EXTRA_SIZE[[:space:]]*IW_PRIV_SIZE_MASK$$' $@ && grep -q '^static int rtw_efuse_cmd_from_user(' $@ && grep -q '^}' $@ || \
		{ echo "efuse_cmd_extract.h: the copy not found in $<"; rm -f $@; exit 1; }
	@if grep -n 'copy_from_user(extra' $<; then \
		echo "efuse_cmd_extract.h: a copy into the reply block outside rtw_efuse_cmd_from_user()"; rm -f $@; exit 1; fi
	@n=$$(grep -c 'rtw_efuse_cmd_from_user(extra, wrqu)' $<); [ "$$n" = 2 ] || \
		{ echo "efuse_cmd_extract.h: $$n efuse handlers copy through rtw_efuse_cmd_from_user(), not 2"; rm -f $@; exit 1; }
	@n=$$(grep -c 'if (cnts > RTW_EFUSE_REPLY_BYTES(' $<); [ "$$n" = 4 ] || \
		{ echo "efuse_cmd_extract.h: $$n of the 4 efuse read commands that print a caller's count of bytes bound it by the reply block"; rm -f $@; exit 1; }
	@grep -q '{ SIOCIWFIRSTPRIV + 0x0F, IW_PRIV_TYPE_CHAR | 1024, IW_PRIV_TYPE_CHAR | IW_PRIV_SIZE_MASK , ""}' $< && \
	grep -q '{SIOCIWFIRSTPRIV + 0x1B, IW_PRIV_TYPE_CHAR | 128, IW_PRIV_TYPE_CHAR | IW_PRIV_SIZE_MASK, "efuse_get"}' $< || \
		{ echo "efuse_cmd_extract.h: the reply size of the efuse ioctls in $< is not IW_PRIV_SIZE_MASK"; rm -f $@; exit 1; }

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

# The one copy left in the handler files is the RX self-test's, which copies
# into an skb under its own bound and parses nothing as a string.
sources:
	@for f in $(HANDLERS); do test -f $$f || { echo "sources: $$f missing"; exit 1; }; done
	@n=$$(cat $(HANDLERS) | grep -c 'copy_from_user('); \
	k=$$(cat $(HANDLERS) | grep -c 'copy_from_user(skb->data, buffer, count)'); \
	if [ "$$n" != 1 ] || [ "$$k" != 1 ]; then \
		echo "sources: a copy_from_user() outside rtw_proc_write_str():"; \
		grep -n 'copy_from_user(' $(HANDLERS) | grep -v 'copy_from_user(skb->data'; \
		exit 1; \
	fi
	@if grep -n 'count > sizeof(' $(HANDLERS); then \
		echo "sources: a bound above lets a write fill its buffer with no terminator"; \
		exit 1; \
	fi
	@echo "sources: every proc write handler copies through rtw_proc_write_str()"

clean:
	rm -rf $(OUT) $(OUT).dSYM $(WOW) $(WOW).dSYM wow_extract.h $(EFUSE) $(EFUSE).dSYM efuse_cmd_extract.h
