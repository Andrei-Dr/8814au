# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# The SDK's own checks. They need venvs (pyroute2 and pytest); a missing venv
# is a failure, not a skip: the claim is "green on Python 3.11 (the floor), 3.12
# and the newest, with pyroute2's 0.9 floor and its newest".
#
#   make venv           create the four venvs with uv: 3.11 + PR_FLOOR, 3.12 +
#                       PR_NEW, PY_NEW + PR_FLOOR, PY_NEW + PR_NEW (plus pytest)
#   make check          the unit tests in every venv
#   make check-tree TREE=DIR
#                       the same tests on another tree (an export of a commit)
#   make check-license  every SDK file is MIT with the credit line (REUSE: reuse
#                       lint-file + reuse spdx from .venv-dev), and its mutant
#   make check-install [REV=HEAD]
#                       the install forms the docs print, against commit REV:
#                       wheel and sdist, pip install git+file://, pip install -e
#                       (fresh venvs on PY_OLD; needs network, so not in check)
#
PY_OLD ?= 3.11
PY_MID ?= 3.12
PY_NEW ?= 3.15
PR_FLOOR ?= 0.9.1
PR_NEW ?= 0.9.7
VENVS := .venv-311 .venv-312 .venv-new .venv-newn
TREE ?= ..
REV ?= HEAD

.PHONY: check check-tree check-license check-install venv clean

check:
	@$(MAKE) --no-print-directory check-tree TREE=..

check-tree:
	@set -e; for v in $(VENVS); do \
		if [ ! -x "$(CURDIR)/$$v/bin/python" ]; then \
			echo "python check: FAILED: venv $$v missing (make venv)"; exit 1; \
		fi; \
		echo "== $$v: $$($(CURDIR)/$$v/bin/python -c 'import sys, pyroute2; print(sys.version.split()[0], "pyroute2", pyroute2.__version__)')"; \
		(cd "$(TREE)/python" && PYTHONDONTWRITEBYTECODE=1 "$(CURDIR)/$$v/bin/python" -m pytest -q -p no:cacheprovider tests); \
	done; echo "python check: $(words $(VENVS)) of $(words $(VENVS)) venvs passed"

check-license:
	@test -x .venv-dev/bin/reuse || { echo "check-license: FAILED: .venv-dev missing (make venv)"; exit 1; }
	sh check-license.sh $(TREE) $(CURDIR)/.venv-dev

check-install:
	python3 install_check.py --repo .. --rev $(REV) --python "$$(uv python find $(PY_OLD))"

venv:
	uv python install $(PY_OLD) $(PY_MID) $(PY_NEW)
	uv venv -q --allow-existing -p $(PY_OLD) .venv-311 && VIRTUAL_ENV=.venv-311 uv pip install -q pyroute2==$(PR_FLOOR) pytest
	uv venv -q --allow-existing -p $(PY_MID) .venv-312 && VIRTUAL_ENV=.venv-312 uv pip install -q pyroute2==$(PR_NEW) pytest
	uv venv -q --allow-existing -p $(PY_NEW) .venv-new && VIRTUAL_ENV=.venv-new uv pip install -q pyroute2==$(PR_FLOOR) pytest
	uv venv -q --allow-existing -p $(PY_NEW) .venv-newn && VIRTUAL_ENV=.venv-newn uv pip install -q pyroute2==$(PR_NEW) pytest
	uv venv -q --allow-existing -p $(PY_OLD) .venv-dev && VIRTUAL_ENV=.venv-dev uv pip install -q 'reuse[charset-normalizer]'

clean:
	rm -rf build dist .pytest_cache
