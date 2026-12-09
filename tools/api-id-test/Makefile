# SPDX-License-Identifier: GPL-2.0
#
# The module reports the API id it is built with (rtw_api: a parameter and a
# field of modinfo), from the generated header ../../include/rtw_api_id.h.
# This holds the header to the form of an id, refuses the placeholder a tree
# without the generator would carry, and holds the place that reports the id
# (os_dep/linux/os_intfs.c) to that macro and to "nobody can set it".
#
#   make check          the id and the place that reports it; the check's
#                       negative tests
#   make selftest       the negative tests alone: they run on scratch trees
#                       with a well-formed id, whatever this tree's header is
#
.PHONY: check selftest clean

check:
	sh ./check.sh
	sh ./check.sh --selftest

selftest:
	sh ./check.sh --selftest

clean:
	rm -rf check.tmp
