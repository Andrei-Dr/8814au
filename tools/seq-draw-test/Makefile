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

# Source check: the per-TID counter of a station is touched through the two
# functions of rtw_seq.h and nothing else, the data path draws from it at
# the three places it numbers a frame (one in rtw_make_wlanhdr(), two in
# rtw_make_tdls_wlanhdr()), the block-ack request takes its starting number
# from rtw_seq_peek() (cut to 12 bits, not the last number plus one), and
# the counter is of the type the draw is atomic on.
seq-sites: $(CORE)/rtw_xmit.c $(CORE)/rtw_mlme_ext.c $(INC)/rtw_xmit.h
	@n=$$(cat $(CORE)/*.c $(CORE)/*/*.c $(HAL)/*.c $(HAL)/*/*.c $(HAL)/*/*/*.c $(OSDEP)/*.c $(OSDEP)/linux/*.c 2>/dev/null | \
		grep -E 'txseq_tid' | grep -Evc 'rtw_seq_(next|last|peek)\(&[a-z_]+->sta_xmitpriv\.txseq_tid\[[^]]+\]\)'); \
	 [ "$$n" = 0 ] || \
		{ echo "seq-sites: $$n uses of txseq_tid outside rtw_seq_next(), rtw_seq_last() and rtw_seq_peek()"; exit 1; }
	@grep -Eq '^[[:space:]]*start_seq = rtw_seq_peek\(&psta->sta_xmitpriv\.txseq_tid\[tid & 0x07\]\);' $(CORE)/rtw_mlme_ext.c || \
		{ echo "seq-sites: the block-ack request does not take its starting number from rtw_seq_peek()"; exit 1; }
	@awk '/^(static )?s32 rtw_make_wlanhdr\(/ { f = 1 } /^(static )?s32 rtw_make_tdls_wlanhdr\(/ { f = 2 } \
	      f && /^}/ { f = 0 } \
	      /pattrib->seqnum = rtw_seq_next\(&[a-z_]+->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);/ { n[f]++ } \
	      END { exit !(n[1] == 1 && n[2] == 2 && n[0] == 0) }' $(CORE)/rtw_xmit.c || \
		{ echo "seq-sites: rtw_make_wlanhdr() and rtw_make_tdls_wlanhdr() do not draw their sequence numbers with rtw_seq_next() at the three places they number a frame"; exit 1; }
	@grep -Eq '^[[:space:]]*ATOMIC_T[[:space:]]+txseq_tid\[16\];' $(INC)/rtw_xmit.h || \
		{ echo "seq-sites: sta_xmit_priv.txseq_tid is not sixteen ATOMIC_T"; exit 1; }

$(OUT): main.c $(INC)/rtw_seq.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
