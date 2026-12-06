# SPDX-License-Identifier: GPL-2.0
#
# Audit of the driver's timers, works, delayed works, tasklets and NAPI
# contexts against its teardown (audit.py says what it requires).
#
#   make check          the audit of the tree, then the negative tests: every
#                       mutation of the teardown must fail it, for its reason
#
PYTHON ?= python3
SRC ?= ../..

.PHONY: check

check:
	$(PYTHON) -I audit.py $(SRC)
	$(PYTHON) -I audit.py --selftest $(SRC)
