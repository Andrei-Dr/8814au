# SPDX-License-Identifier: GPL-2.0
#
# Audit of the driver source for zero-length array declarations (audit.sh
# says what it requires and why).
#
#   make check          the audit of the tree, then the negative tests: a
#                       scratch tree with such a declaration put back, or with
#                       an include of the header the audit skips, must fail it
#
.PHONY: check

check:
	sh ./audit.sh
	sh ./audit.sh --selftest
