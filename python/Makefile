# SPDX-License-Identifier: MIT
#
# The SDK's own checks. They need venvs (pyroute2 and pytest); a missing venv
# is a failure, not a skip: the claim is "green on Python 3.9 and the newest,
# with pyroute2's 0.9 floor and its newest".
#
#   make venv           create the four venvs with uv (Python 3.9 and PY_NEW,
#                       each with pyroute2 PR_FLOOR and PR_NEW, plus pytest)
#   make check          the unit tests in every venv
#   make check-tree TREE=DIR
#                       the same tests on another tree (an export of a commit)
#
PY_OLD ?= 3.9
PY_NEW ?= 3.15
PR_FLOOR ?= 0.9.1
PR_NEW ?= 0.9.7
VENVS := .venv-39 .venv-39n .venv-new .venv-newn
TREE ?= ..

.PHONY: check check-tree venv clean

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

venv:
	uv python install $(PY_OLD) $(PY_NEW)
	uv venv -q -p $(PY_OLD) .venv-39 && VIRTUAL_ENV=.venv-39 uv pip install -q pyroute2==$(PR_FLOOR) pytest
	uv venv -q -p $(PY_OLD) .venv-39n && VIRTUAL_ENV=.venv-39n uv pip install -q pyroute2==$(PR_NEW) pytest
	uv venv -q -p $(PY_NEW) .venv-new && VIRTUAL_ENV=.venv-new uv pip install -q pyroute2==$(PR_FLOOR) pytest
	uv venv -q -p $(PY_NEW) .venv-newn && VIRTUAL_ENV=.venv-newn uv pip install -q pyroute2==$(PR_NEW) pytest

clean:
	rm -rf build dist .pytest_cache
