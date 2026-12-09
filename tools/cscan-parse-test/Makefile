# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the CSCAN section parser of the WEXT scan request. It
# compiles rtw_wx_cscan_parse() and the section letters cut out of the
# driver's own source file, not copies.
#
#   make check          every kind of section, every length byte, SSIDs over
#                       the size and the count a scan holds, under ASan and
#                       UBSan, built once with a signed and once with an
#                       unsigned char
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := cscan_parse_test_signed cscan_parse_test_unsigned

.PHONY: check mutants clean

check: $(OUT)
	./cscan_parse_test_signed
	./cscan_parse_test_unsigned

# char is signed on x86 and unsigned on ARM: the parse must not depend on it
cscan_parse_test_signed: main.c cscan_extract.h
	$(CC) $(CFLAGS) -fsigned-char -o $@ main.c

cscan_parse_test_unsigned: main.c cscan_extract.h
	$(CC) $(CFLAGS) -funsigned-char -o $@ main.c

# The section letters and the parser, cut out of their source file whole.
# The bounds main.c defines are checked against the headers that define them.
cscan_extract.h: $(OSDEP)/ioctl_linux.c $(INC)/rtw_cmd.h $(INC)/wlan_bssdef.h
	@grep -Eq '^#define[[:space:]]+RTW_SSID_SCAN_AMOUNT[[:space:]]+9([[:space:]]|$$)' $(INC)/rtw_cmd.h || \
		{ echo "main.c: RTW_SSID_SCAN_AMOUNT differs from rtw_cmd.h"; exit 1; }
	@awk '/^typedef struct _NDIS_802_11_SSID \{/ { p = 1 } p && /^\tu8  ?Ssid\[32\];$$/ { ok = 1 } p && /^}/ { exit } \
	     END { exit !ok }' $(INC)/wlan_bssdef.h || \
		{ echo "main.c: the Ssid of NDIS_802_11_SSID is not 32 bytes in wlan_bssdef.h"; exit 1; }
	grep -E '^#define[[:space:]]+WEXT_CSCAN_[A-Z_]+_SECTION[[:space:]]' $< > $@
	awk '/^static void rtw_wx_cscan_parse\(/ { p = 1 } p { print } p && /^}/ { exit }' $< >> $@
	@grep -q '^static void rtw_wx_cscan_parse' $@ || \
		{ echo "cscan_extract.h: rtw_wx_cscan_parse() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) cscan_extract.h *.dSYM mutant.tmp
