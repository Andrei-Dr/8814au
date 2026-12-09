# SPDX-License-Identifier: GPL-2.0
#
# The root `make check` runs the check of every tool, also of the ones after
# a tool that fails, and reports how many passed: a failure early in the
# list (tools/api-id-test sorts first) must not hide the rest.
#
#   make check          the root target over two fixture tools, one that fails
#                       and one that passes, and over two that pass
#   make mutants        break the root target one way at a time in a scratch
#                       copy; every one must fail the test
#
.PHONY: check mutants clean

check:
	sh ./test.sh

mutants:
	sh ./mutants.sh

clean:
	rm -rf mutant.tmp
