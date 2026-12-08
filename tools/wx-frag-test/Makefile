# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the WEXT fragmentation threshold handlers. It compiles
# rtw_wx_set_frag() and rtw_wx_get_frag() cut out of the driver's own source
# file, not copies.
#
#   make check          every value a caller can pass, under ASan and UBSan;
#                       and in the source: rtw_xmitframe_coalesce() fails
#                       where a second fragment would start, and no sender
#                       states more than one fragment
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core
HAL ?= ../../hal

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := wx_frag_test

.PHONY: check sources mutants clean

check: $(OUT) sources
	./$(OUT)

$(OUT): main.c frag_extract.h range_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# The fragmentation range rtw_wx_get_range() advertises, cut out of the same
# source file: its one assignment of each bound, as RANGE_MIN_FRAG and
# RANGE_MAX_FRAG.
range_extract.h: $(OSDEP)/ioctl_linux.c
	awk '/^static int rtw_wx_get_range\(/ { p = 1 } \
	     p && /^\trange->(min|max)_frag = [A-Z_0-9]+;$$/ { v = $$3; sub(/;$$/, "", v); \
	                                                       n = $$1; sub(/^range->/, "", n); print "#define RANGE_" toupper(n) " " v } \
	     p && /^}/ { exit }' $< > $@
	@[ "$$(grep -c '^#define RANGE_MIN_FRAG ' $@)" = 1 ] && [ "$$(grep -c '^#define RANGE_MAX_FRAG ' $@)" = 1 ] || \
		{ echo "range_extract.h: rtw_wx_get_range() does not set min_frag and max_frag once each in $<"; rm -f $@; exit 1; }

# The two handlers, cut out of their source file whole. The thresholds main.c
# defines are checked against the header that defines them.
frag_extract.h: $(OSDEP)/ioctl_linux.c $(INC)/ieee80211.h
	@for c in 'MIN_FRAG_THRESHOLD[[:space:]]+256U' 'MAX_FRAG_THRESHOLD[[:space:]]+2346U'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(INC)/ieee80211.h || \
			{ echo "main.c: $$c differs from ieee80211.h"; exit 1; }; done
	awk '/^static int rtw_wx_(set|get)_frag\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^static int rtw_wx_set_frag' $@ && grep -q '^static int rtw_wx_get_frag' $@ || \
		{ echo "frag_extract.h: handlers not found in $<"; rm -f $@; exit 1; }

# One frame is one MPDU. A frame is given its packet number once, when its
# attributes are made, and the IV built from it is what the fragment loop of
# rtw_xmitframe_coalesce() writes: a second fragment would go out under the
# first one's number. The loop therefore has one way on from its first pass,
# the drop, and every other place that states a frame's fragments states one.
sources:
	@awk '/^s32 rtw_xmitframe_coalesce\(/ { p = 1 } \
	     p && !w && !n && /^\twhile \(1\) \{$$/ { w = 1; next } \
	     w && /(^|[^_[:alnum:]])continue;/ { bad = 1 } \
	     w && /^\t\}$$/ { ok = (a == "\t\tres = _FAIL;" && b == "\t\tgoto exit;"); w = 0; n++ } \
	     w { a = b; b = $$0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && ok && !bad) }' $(CORE)/rtw_xmit.c || \
		{ echo "sources: the fragment loop of rtw_xmitframe_coalesce() does not end in the drop of a frame that needs a second fragment"; exit 1; }
	@n=$$(grep -rhE 'nr_frags[[:space:]]*(=[^=]|\+\+|--|\+=|-=)' $(CORE) $(OSDEP) $(HAL) --include='*.c' --include='*.h' | wc -l | tr -d ' '); \
	k=$$(grep -rhE '^[[:space:]]+pattrib->nr_frags = 1;$$' $(CORE) $(OSDEP) $(HAL) --include='*.c' --include='*.h' | wc -l | tr -d ' '); \
	j=$$(grep -cE '^[[:space:]]+pattrib->nr_frags = frg_inx;$$' $(CORE)/rtw_xmit.c); \
	[ "$$j" = 1 ] && [ "$$k" -ge 6 ] && [ "$$n" = "$$((k + j))" ] || \
		{ echo "sources: a frame's fragments are stated as something else than one ($$n writers, $$k of them one, $$j the loop's count)"; exit 1; }
	@echo "sources: one MPDU and one packet number per frame"

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) frag_extract.h range_extract.h *.dSYM mutant.tmp
