# SPDX-License-Identifier: GPL-2.0
#
# Audit of the receive path of the monitor vif (audit.sh says what it
# requires and why).
#
#   make check          the audit of the tree, then the negative tests: a
#                       scratch copy with the reader, the hand-over or a
#                       teardown path broken one way at a time must fail it
#
.PHONY: check

check:
	sh ./audit.sh
	sh ./audit.sh --selftest
