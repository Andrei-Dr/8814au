# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how many TCP session trackers a station can hold
# (session_tracker_cmd_hdl()), with the function and the tracker types cut
# out of the driver's own source, not copies. Each matching SYN-ACK of a
# station queues an ADD; the handler keeps one tracker per address/port
# tuple. The test holds the bound: at the cap an unseen tuple takes the
# oldest tracker of that station, so the count never passes the cap and
# the newest session is always tracked.
#
#   make check          trackers below the cap, at the cap (the oldest is
#                       taken, a seen tuple changes nothing), a flood of
#                       tuples, a removal under the cap; ASan and UBSan
#
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := st_cap_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	./$(OUT)

$(OUT): main.c st_cap_types.h st_cap_hdl.h
	$(CC) $(CFLAGS) -o $@ main.c

# the tracker types, from the status values to struct st_ctl_t
st_cap_types.h: $(INC)/sta_info.h
	LC_ALL=C awk 'index($$0, "/* session tracker status */") == 1 { p = 1 } p && /^struct st_ctl_t \{/ { s = 1 } p { print } s && /^};/ { exit }' $< > $@
	@test "$$(grep -c '^struct session_tracker {' $@)" -eq 1 || { echo "st_cap_types.h: no struct session_tracker"; rm -f $@; exit 1; }
	@test "$$(grep -c '^struct st_ctl_t {' $@)" -eq 1 || { echo "st_cap_types.h: no struct st_ctl_t"; rm -f $@; exit 1; }

st_cap_hdl.h: $(CORE)/rtw_cmd.c
	LC_ALL=C awk 'index($$0, "void session_tracker_cmd_hdl(") == 1 && !/;$$/ { p = 1 } p { print } p && /^}/ { exit }' $< > $@
	@test "$$(grep -c '^void session_tracker_cmd_hdl(_adapter \*adapter, struct st_cmd_parm \*parm)$$' $@)" -eq 1 || { echo "st_cap_hdl.h: no session_tracker_cmd_hdl() body"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) st_cap_types.h st_cap_hdl.h *.dSYM
