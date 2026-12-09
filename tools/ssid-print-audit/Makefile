# SPDX-License-Identifier: GPL-2.0
#
# Audit of the driver source for SSID buffers printed with a plain "%s"
# (audit.pl says which buffers and why).
#
#   make check          the audit of the tree, then the negative tests: each
#                       case of audit.sh, alone in a scratch tree, must fail
#                       the audit or pass it as the case says
#
.PHONY: check

check:
	sh ./audit.sh
	sh ./audit.sh --selftest
