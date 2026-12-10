# SPDX-License-Identifier: GPL-2.0
#
# Host checks of the API manifest (api/) against the driver source, with the
# standard library of python3 only (no venv, no kernel tree).
#
#   make check          the generator's unit tests, then the drift rules of
#                       check.sh (it says what each rule catches)
#   make mutants        break a scratch copy of the tree one way at a time;
#                       every such copy must fail check.sh, for its reason
#   make bump BASE=REF  rule C8 at landing: the facts or the catalog changed in
#                       structure since REF (the branch the change lands on)
#                       without a new api.lock version or info.version; needs
#                       the repository's history, so it is not part of check
#   make provenance [REV=HEAD]
#                       the copied doc lines in api/ were written after the
#                       fork point (git blame), plus its mutant; needs the
#                       repository's history, so it is not part of check
#
PYTHON ?= python3

.PHONY: check unit mutants bump provenance clean

REV ?= HEAD

check: unit
	PYTHON=$(PYTHON) sh ./check.sh

unit:
	$(PYTHON) -B -I -m unittest discover -s . -p 'test_*.py'

mutants:
	PYTHON=$(PYTHON) sh ./mutants.sh

bump:
	@test -n "$(BASE)" || { echo "bump: name the branch the change lands on: make bump BASE=REF"; exit 2; }
	$(PYTHON) -B ../api-manifest/gen.py --check-bump $(BASE) --root ../..

provenance:
	PYTHON=$(PYTHON) sh ./provenance.sh ../.. $(REV)

clean:
	rm -rf mutant.tmp
