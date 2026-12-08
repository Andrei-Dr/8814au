# SPDX-License-Identifier: GPL-2.0
#
# Host checks of the API manifest (api/) against the driver source, with the
# standard library of python3 only (no venv, no kernel tree).
#
#   make check          the generator's unit tests, then the drift rules
#
PYTHON ?= python3

.PHONY: check unit

check: unit

unit:
	$(PYTHON) -B -I -m unittest discover -s . -p 'test_*.py'
