# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the sequence number draw (../../include/rtw_seq.h, the
# header the module itself is built from, not a copy).
#
#   make check          the source check (seq-sites), then the draw from a
#                       fresh counter, across the wrap of the counter's type,
#                       and from THREADS threads at once, under ASan and UBSan
#   make mutants        proof that the test can fail: every change mutants.sh
#                       makes to the header or to the driver must fail the run
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
HAL ?= ../../hal
OSDEP ?= ../../os_dep
THREADS ?= 8
ROUNDS ?= 256

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -pthread -iquote $(INC)
OUT := seq_draw_test

.PHONY: check seq-sites mutants clean

check: seq-sites $(OUT)
	./$(OUT) $(THREADS) $(ROUNDS)

# Source check: the per-TID counter of a station is touched through the
# functions of rtw_seq.h and nothing else; the data path draws from it at
# the three places it numbers a frame (one in rtw_make_wlanhdr(), as a draw
# it keeps for the block-ack check, two in rtw_make_tdls_wlanhdr()); the
# block-ack request takes the next draw (rtw_seq_mark()), names its number
# cut to 12 bits (rtw_seq_of(), not the last number plus one) and sets the
# session's start to it; the counter is of the type the draw is atomic on.
# The start of a TX block-ack session is set by the request and moved by
# rtw_ba_start_admit() alone, which rtw_make_wlanhdr() asks with the
# frame's draw for every frame it would aggregate, and is an ATOMIC_T.
seq-sites: $(CORE)/rtw_xmit.c $(CORE)/rtw_mlme_ext.c $(INC)/rtw_xmit.h $(INC)/sta_info.h
	@n=$$(cat $(CORE)/*.c $(CORE)/*/*.c $(HAL)/*.c $(HAL)/*/*.c $(HAL)/*/*/*.c $(OSDEP)/*.c $(OSDEP)/linux/*.c 2>/dev/null | \
		grep -E 'txseq_tid' | grep -Evc 'rtw_seq_(next|last|peek|draw|mark)\(&[a-z_]+->sta_xmitpriv\.txseq_tid\[[^]]+\]\)'); \
	 [ "$$n" = 0 ] || \
		{ echo "seq-sites: $$n uses of txseq_tid outside the functions of rtw_seq.h"; exit 1; }
	@awk '/^[[:space:]]*ba_start = rtw_seq_mark\(&psta->sta_xmitpriv\.txseq_tid\[tid & 0x07\]\);$$/ { m = NR } \
	      m && NR == m + 1 && /^[[:space:]]*start_seq = rtw_seq_of\(ba_start\);$$/ { s = NR } \
	      s && /^[[:space:]]*ATOMIC_SET\(&psta->BA_starting_seqctrl\[tid & 0x07\], \(int\)ba_start\);$$/ { a++ } \
	      /start_seq = / { n++ } /ba_start = / { b++ } \
	      END { exit !(s && a == 1 && n == 1 && b == 1) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "seq-sites: the block-ack request does not take the next draw (rtw_seq_mark()), name its number (rtw_seq_of()) and set the session's start to it"; exit 1; }
	@awk '/^(static )?s32 rtw_make_wlanhdr\(/ { f = 1 } /^(static )?s32 rtw_make_tdls_wlanhdr\(/ { f = 2 } \
	      f && /^}/ { f = 0 } \
	      /pattrib->seqnum = rtw_seq_next\(&[a-z_]+->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);/ { n[f]++ } \
	      /^[[:space:]]*draw = rtw_seq_draw\(&psta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);$$/ { d[f]++; at = NR } \
	      at && NR == at + 1 && /^[[:space:]]*pattrib->seqnum = rtw_seq_of\(draw\);$$/ { o[f]++ } \
	      END { exit !(d[1] == 1 && o[1] == 1 && n[1] == 0 && n[2] == 2 && d[2] == 0 && n[0] == 0 && d[0] == 0) }' $(CORE)/rtw_xmit.c || \
		{ echo "seq-sites: rtw_make_wlanhdr() (one draw, rtw_seq_draw()) and rtw_make_tdls_wlanhdr() (two, rtw_seq_next()) do not draw their sequence numbers at the three places they number a frame"; exit 1; }
	@grep -Eq '^[[:space:]]*ATOMIC_T[[:space:]]+txseq_tid\[16\];' $(INC)/rtw_xmit.h || \
		{ echo "seq-sites: sta_xmit_priv.txseq_tid is not sixteen ATOMIC_T"; exit 1; }
	@n=$$(cat $(CORE)/*.c $(CORE)/*/*.c $(HAL)/*.c $(HAL)/*/*.c $(HAL)/*/*/*.c $(OSDEP)/*.c $(OSDEP)/linux/*.c 2>/dev/null | \
		grep -E 'BA_starting_seqctrl\[' | \
		grep -Evc '^[[:space:]]*ATOMIC_SET\(&psta->BA_starting_seqctrl\[tid & 0x07\], \(int\)ba_start\);$$|rtw_ba_start_admit\(&psta->BA_starting_seqctrl\[pattrib->priority & 0x0f\], draw\)'); \
	 [ "$$n" = 0 ] || \
		{ echo "seq-sites: $$n uses of a station's BA_starting_seqctrl[] other than the block-ack request's ATOMIC_SET() and rtw_ba_start_admit()"; exit 1; }
	@awk '/^(static )?s32 rtw_make_wlanhdr\(/ { f = 1 } f && /^}/ { f = 0 } \
	      f && /^[[:space:]]*&& !rtw_ba_start_admit\(&psta->BA_starting_seqctrl\[pattrib->priority & 0x0f\], draw\)\)$$/ { a = NR } \
	      f && a && NR == a + 1 && /^[[:space:]]*pattrib->ampdu_en = _FALSE;$$/ { n++ } \
	      END { exit !(n == 1) }' $(CORE)/rtw_xmit.c || \
		{ echo "seq-sites: rtw_make_wlanhdr() does not send a frame rtw_ba_start_admit() refuses outside an aggregate"; exit 1; }
	@grep -Eq '^[[:space:]]*ATOMIC_T[[:space:]]+BA_starting_seqctrl\[16\];' $(INC)/sta_info.h || \
		{ echo "seq-sites: sta_info.BA_starting_seqctrl is not sixteen ATOMIC_T (a draw is 32 bits, and ARMv6 has no compare-and-swap of 16)"; exit 1; }

$(OUT): main.c $(INC)/rtw_seq.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
