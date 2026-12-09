# SPDX-License-Identifier: GPL-2.0
#
# Audit of the receive path of the monitor vif (audit.sh says what it
# requires and why).
#
#   audit.sh --kernel <net/wireless of a kernel tree>
#                       the claims about cfg80211 the verdicts stand on, read from
#                       its nl80211.c (needs a kernel tree: not part of make check)
#   make check          the audit of the tree, then the negative tests: a
#                       scratch copy with the reader, the hand-over or a
#                       teardown path broken one way at a time must fail it
#
.PHONY: check

check:
	sh ./audit.sh
	sh ./audit.sh --selftest
