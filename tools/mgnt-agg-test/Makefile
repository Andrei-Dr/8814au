# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the layout of injected frames that share a bus transfer,
# of the bound on their backlog, and of the rules by which a transfer that
# collects frames is opened, kept and sent.
# They compile the header the module itself is built from (../../include), not
# a copy.
#
#   make check          the source checks (restart-sites), then fixed cases, ITERS random
#                       transfers and ITERS / 20 runs of the driver model, under ASan and UBSan
#   make mutants        proof that the tests can fail: every change mutants.sh
#                       makes to the header must fail the run
#
CC ?= cc
ITERS ?= 20000
SEED ?= 0
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := mgnt_agg_test

.PHONY: check restart-sites mutants clean

check: restart-sites $(OUT)
	./$(OUT) $(ITERS) $(SEED)

# Source checks: where a hold on the data queues ends (rtw_xmit_ac_blocked(),
# pre_xmitframe()), the frames that queued behind it are started.
restart-sites: $(CORE)/rtw_cmd.c
	@n=$$(cat $(CORE)/*.c | grep -c 'csa_ch = 0;'); \
	 awk '/^void rtw_csa_ch_clear\(/ { p = 1 } p && /csa_ch = 0;/ { c = 1 } \
	      p && c && /^\trtw_mi_os_xmit_schedule\(adapter\);/ { ok = 1 } p && /^}/ { exit } END { exit !ok }' $< && \
	 awk '/^void rtw_dfs_ch_switch_hdl\(/ { p = 1 } p && /csa_ch = 0;/ { c = 1 } \
	      p && c && /^\trtw_mi_os_xmit_schedule\(pri_adapter\);/ { ok = 1 } p && /^}/ { exit } END { exit !ok }' $< && \
	 [ "$$n" = 2 ] || \
		{ echo "restart-sites: a pending channel switch is cleared ($$n writes of csa_ch = 0 in $(CORE), 2 wanted) without starting the frames queued behind it"; exit 1; }

$(OUT): main.c $(INC)/rtw_mgnt_agg.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
