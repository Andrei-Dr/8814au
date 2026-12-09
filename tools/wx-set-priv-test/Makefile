# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the SIOCSIWPRIV command handler, built as with
# CONFIG_ANDROID. It compiles rtw_wx_set_priv(), the Android command table
# and rtw_android_cmdstr_to_num() cut out of the driver's own source files,
# not copies.
#
#   make check          every command at every request length from 1 byte,
#                       linked and not, under ASan and UBSan; the replies
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux

# the kernel builds with -Wno-pointer-sign; libc marks sprintf deprecated, the kernel does not
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-pointer-sign -Wno-deprecated-declarations
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := wx_set_priv_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c set_priv_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

set_priv_extract.h: $(OSDEP)/ioctl_linux.c $(OSDEP)/rtw_android.c $(INC)/rtw_android.h $(INC)/osdep_service.h
	grep -E '^#define[[:space:]]+WEXT_CSCAN_HEADER(_SIZE)?[[:space:]]' $(OSDEP)/ioctl_linux.c > $@
	grep -E '^#define rtw_min\(' $(INC)/osdep_service.h >> $@
	awk '/^enum ANDROID_WIFI_CMD \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_android.h >> $@
	awk '/^const char \*android_wifi_cmd_str\[/ { p = 1 } p { print } p && /^};/ { exit }' $(OSDEP)/rtw_android.c >> $@
	awk '/^int rtw_android_cmdstr_to_num\(/ { p = 1 } p { print } p && /^}/ { exit }' $(OSDEP)/rtw_android.c >> $@
	awk '/^static int rtw_wx_set_priv\(/ { p = 1 } p { print } p && /^}/ { exit }' $(OSDEP)/ioctl_linux.c >> $@
	@for f in 'enum ANDROID_WIFI_CMD' 'android_wifi_cmd_str\[' 'int rtw_android_cmdstr_to_num' 'static int rtw_wx_set_priv'; do \
		grep -q "^$$f\|^const char \*$$f" $@ || { echo "set_priv_extract.h: $$f not found"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) set_priv_extract.h *.dSYM mutant.tmp
