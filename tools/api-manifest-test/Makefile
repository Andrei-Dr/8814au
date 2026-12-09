# SPDX-License-Identifier: GPL-2.0
#
# Host checks of the API manifest (api/) against the driver source, with the
# standard library of python3 only (no venv, no kernel tree).
#
#   make check          the generator's unit tests, then the drift rules of
#                       check.sh (it says what each rule catches)
#   make mutants        break a scratch copy of the tree one way at a time;
#                       every such copy must fail check.sh, for its reason
#   make provenance [REV=HEAD]
#                       the copied doc lines in api/ were written after the
#                       fork point (git blame), plus its mutant; needs the
#                       repository's history, so it is not part of check
#
PYTHON ?= python3

.PHONY: check unit mutants provenance clean

REV ?= HEAD

check: unit
	PYTHON=$(PYTHON) sh ./check.sh

unit:
	$(PYTHON) -B -I -m unittest discover -s . -p 'test_*.py'

mutants:
	PYTHON=$(PYTHON) sh ./mutants.sh

provenance:
	PYTHON=$(PYTHON) sh ./provenance.sh ../.. $(REV)

clean:
	rm -rf mutant.tmp
