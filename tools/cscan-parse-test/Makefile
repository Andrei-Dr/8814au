# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the two parsers of a CSCAN SSID list: the one of the
# WEXT scan request and the one of the Android PNO setup command. It
# compiles rtw_wx_cscan_parse(), rtw_parse_ssid_list_tlv() and their section
# letters cut out of the driver's own source files, not copies.
#
#   make check          every kind of section, every length byte, SSIDs over
#                       the size and the count a scan holds, under ASan and
#                       UBSan, built once with a signed and once with an
#                       unsigned char; and in the source: the SSID of an
#                       IW_SCAN_THIS_ESSID request is printed bounded;
#                       the PNO list the same way, against a table of four
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := cscan_parse_test_signed cscan_parse_test_unsigned pno_tlv_test_signed pno_tlv_test_unsigned

.PHONY: check sources mutants clean

check: $(OUT) sources
	./cscan_parse_test_signed
	./cscan_parse_test_unsigned
	./pno_tlv_test_signed
	./pno_tlv_test_unsigned

# char is signed on x86 and unsigned on ARM: the parse must not depend on it
cscan_parse_test_signed: main.c cscan_extract.h
	$(CC) $(CFLAGS) -fsigned-char -o $@ main.c

cscan_parse_test_unsigned: main.c cscan_extract.h
	$(CC) $(CFLAGS) -funsigned-char -o $@ main.c

pno_tlv_test_signed: pno.c pno_extract.h
	$(CC) $(CFLAGS) -Wno-sign-compare -fsigned-char -o $@ pno.c

pno_tlv_test_unsigned: pno.c pno_extract.h
	$(CC) $(CFLAGS) -Wno-sign-compare -funsigned-char -o $@ pno.c

# The PNO list parser and its section letter, cut out of their source file
# (the kernel builds without -Wsign-compare).
pno_extract.h: $(CORE)/rtw_wlan_util.c $(INC)/wifi.h $(INC)/rtw_pwrctrl.h
	@grep -Eq '^#define[[:space:]]+WLAN_SSID_MAXLEN[[:space:]]+32([[:space:]]|$$)' $(INC)/wifi.h || \
		{ echo "pno.c: WLAN_SSID_MAXLEN differs from wifi.h"; exit 1; }
	@awk '/^typedef struct pno_ssid \{/ { p = 1 } p && /^\tu8[[:space:]]+SSID\[32\];$$/ { ok = 1 } p && /^}/ { exit } \
	     END { exit !ok }' $(INC)/rtw_pwrctrl.h || \
		{ echo "pno.c: the SSID of pno_ssid_t is not 32 bytes in rtw_pwrctrl.h"; exit 1; }
	grep -E '^#define[[:space:]]+CSCAN_TLV_TYPE_SSID_IE[[:space:]]' $< > $@
	awk '/^int rtw_parse_ssid_list_tlv\(/ { p = 1 } p { print } p && /^}/ { exit }' $< >> $@
	@grep -q '^int rtw_parse_ssid_list_tlv' $@ || \
		{ echo "pno_extract.h: rtw_parse_ssid_list_tlv() not found in $<"; rm -f $@; exit 1; }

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

# The SSID of an IW_SCAN_THIS_ESSID request is 32 bytes that nothing ends: a
# print of it is bounded by its clamped length.
sources:
	@awk '/^static int rtw_wx_set_scan\(/ { p = 1 } \
	     p && /req->essid/ && /RTW_(INFO|DBG|WARN|ERR|PRINT)/ { n++; if ($$0 !~ /%\.\*s/ || $$0 !~ /len, req->essid/) bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad) }' $(OSDEP)/ioctl_linux.c || \
		{ echo "sources: rtw_wx_set_scan() prints the requested SSID without a bound"; exit 1; }
	@echo "sources: the requested SSID is printed bounded"

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) cscan_extract.h pno_extract.h *.dSYM mutant.tmp
