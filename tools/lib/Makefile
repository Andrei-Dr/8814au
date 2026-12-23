# SPDX-License-Identifier: GPL-2.0
#
# mutant-verdict.sh: the verdict every tools/*/mutants.sh takes on a mutant
# (killed only with a failure line of the tool's own shape; SURVIVED on a
# pass; ABORTED otherwise, counted, kept and failing the run).
#
#   make check      the helper's test, then the check that every runner uses it
#   make selftest   the helper's test alone
#   make tree       every tools/*/mutants.sh sources it and prints no verdict of its own

.PHONY: check selftest tree

check: selftest tree

selftest:
	@sh selftest.sh

tree:
	@sh tree-check.sh
