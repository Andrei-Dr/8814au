# SPDX-License-Identifier: GPL-2.0
#
# A BSS Transition Management Request comes from whoever claims to be the
# AP. Its fixed part is read by ../../include/rtw_wnm_btm.h, which this
# compiles as the module does (builds with CONFIG_RTW_80211R and
# CONFIG_RTW_WNM; no default configuration has the code).
#
#   make check          the reader case by case and against the layout, each
#                       frame in a buffer of exactly its length, under ASan
#                       and UBSan; the header compiled on its own; the
#                       source checks below; the walk over a list of
#                       neighbor report elements (rtw_wnm_nb_elem_parsing()
#                       with rtw_get_ie(), cut out of their source files),
#                       case by case and against a model of every cut
#   make mutants        break the reader, then the source, one way at a
#                       time in a scratch copy; every one must fail
#
# The source checks (make source):
# - rtw_wnm_process_btm_req() asks rtw_wnm_btm_req_parse() first and leaves
#   on a refusal, and reads no byte of the frame itself; the macros that
#   read fixed offsets without a length (wnm_btm_*) stay gone.
# - a neighbor report element is copied and compared by its 15 bytes
#   (RTW_NB_RPT_FIXED_LEN), never by sizeof(struct nb_rpt_hdr), which is one
#   byte more: the byte behind an element without subelements.
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(HOST)
OUT := wnm_btm_test
NB := wnm_nb_test

.PHONY: check alone source mutants clean

check: alone source $(OUT) $(NB)
	./$(OUT)
	./$(NB)

# the header needs nothing its user did not include: compiled first, alone
alone:
	printf '#include "rtw_wnm_btm.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -

$(OUT): main.c $(INC)/rtw_wnm_btm.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -o $@ main.c

# The kernel builds without -Wpointer-sign (op_len is a u32 handed to
# rtw_get_ie() as a sint) and without -Wmaybe-uninitialized (op is set and
# read only for a candidate list).
$(NB): nb.c nb_types.h nb_walk.h $(INC)/rtw_wnm_btm.h $(INC)/rtw_rx_ie.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -Wno-pointer-sign -Wno-uninitialized -o $@ nb.c

# The neighbor report structures and their bounds, cut out of rtw_mlme.h
nb_types.h: $(INC)/rtw_mlme.h
	grep -E '^#define[[:space:]]+(RTW_MAX_NB_RPT_NUM|WNM_BTM_CAND_PREF_SUBEID)[[:space:]]' $< > $@
	awk '/^struct (nb_rpt_hdr|wnm_btm_cant) \{/ { p = 1 } p { print } p && /^\};/ { p = 0 }' $< >> $@
	@[ "$$(grep -c -E '^#define|^struct' $@)" = 4 ] || \
		{ echo "nb_types.h: the two bounds and the two structures not all found in $<"; rm -f $@; exit 1; }

# rtw_get_ie() and the walk, cut out of their source files whole
nb_walk.h: $(CORE)/rtw_ieee80211.c $(CORE)/rtw_mlme_ext.c
	awk '/^u8 \*rtw_get_ie\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_ieee80211.c > $@
	awk '/^static u8 rtw_wnm_nb_elem_parsing\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme_ext.c >> $@
	@grep -q '^u8 \*rtw_get_ie(' $@ && grep -q '^static u8 rtw_wnm_nb_elem_parsing(' $@ || \
		{ echo "nb_walk.h: rtw_get_ie() or rtw_wnm_nb_elem_parsing() not found"; rm -f $@; exit 1; }

source:
	@awk '/^void rtw_wnm_process_btm_req\(/ { p = 1; next } \
	     p && /^\tif \(rtw_wnm_btm_req_parse\(pframe, frame_len, &req\)\)$$/ { if (!seen) g = NR; seen = 1 } \
	     p && g && NR == g + 1 && /^\t\treturn;$$/ { ok = 1 } \
	     p && /pframe\[|\*pframe|\*\(pframe/ { raw = 1 } \
	     p && /pframe/ && !seen { early = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !raw && !early) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "source: rtw_wnm_process_btm_req() does not leave the frame to rtw_wnm_btm_req_parse(): the parse first, a return on its refusal, and no read of the frame's bytes of its own"; exit 1; }
	@! grep -n -E 'wnm_btm_(bss_term_inc|ess_disassoc_im|req_mode|disassoc_timer|valid_interval|term_duration_offset)' \
		$(INC)/rtw_mlme.h $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c $(CORE)/rtw_rm.c || \
		{ echo "source: a macro that reads a BTM request at a fixed offset, without its length, is back"; exit 1; }
	@! grep -n -E 'sizeof\(struct nb_rpt_hdr\)' $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c $(CORE)/rtw_rm.c || \
		{ echo "source: a neighbor report element is copied or compared by sizeof(struct nb_rpt_hdr), one byte more than its fixed part (RTW_NB_RPT_FIXED_LEN)"; exit 1; }
	@n=$$(grep -c 'RTW_NB_RPT_FIXED_LEN' $(CORE)/rtw_mlme_ext.c); [ "$$n" = 7 ] || \
		{ echo "source: rtw_mlme_ext.c names RTW_NB_RPT_FIXED_LEN $$n times (7 expected: three copies, two compares, the shortest candidate list, the layout assertion)"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(NB) nb_types.h nb_walk.h *.dSYM mutant.*
