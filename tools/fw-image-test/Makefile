# SPDX-License-Identifier: GPL-2.0
#
# Host test of the firmware images the module embeds. It compiles the
# driver's own hal/rtl8814a/hal8814a_fw.c whole, over a stand-in drv_types.h,
# twice: as the default build has it and with CONFIG_WOWLAN.
#
#   make check          the NIC image is in both builds with the bytes
#                       recorded in main.c; the WoWLAN image is in the
#                       CONFIG_WOWLAN build with its recorded bytes and in no
#                       other (ASan, UBSan)
#   make mutants        break the image file one way at a time in a scratch
#                       copy; every such run of make check must fail with a
#                       FAIL line
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal

WARN := -Wall -Wextra -Werror -Wshadow
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
# the chip comes from the command line, as from the module's Makefile
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -DCONFIG_RTL8814A -iquote . -iquote $(HAL)/rtl8814a
FW := $(HAL)/rtl8814a/hal8814a_fw.c $(HAL)/rtl8814a/hal8814a_fw.h
OUT := fw_image_test

.PHONY: check mutants clean conf
.DELETE_ON_ERROR:

check: conf $(OUT).default $(OUT).wowlan
	@rc=0; for b in default wowlan; do ./$(OUT).$$b || rc=1; done; exit $$rc

# drv_types.h stands in for the module's build: the firmware is embedded
conf:
	@grep -Eq '^#define[[:space:]]+CONFIG_EMBEDDED_FWIMG[[:space:]]+1([[:space:]]|$$)' $(INC)/autoconf.h || \
		{ echo "fw-image: include/autoconf.h no longer embeds the firmware (CONFIG_EMBEDDED_FWIMG 1)"; exit 1; }

$(OUT).default: main.c drv_types.h $(FW)
	$(CC) $(CFLAGS) -o $@ main.c $(HAL)/rtl8814a/hal8814a_fw.c

$(OUT).wowlan: main.c drv_types.h $(FW)
	$(CC) $(CFLAGS) -DCONFIG_WOWLAN -o $@ main.c $(HAL)/rtl8814a/hal8814a_fw.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT).default $(OUT).wowlan *.dSYM mutant.*
