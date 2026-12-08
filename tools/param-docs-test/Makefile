# SPDX-License-Identifier: GPL-2.0
#
# Host check that 8814au.conf documents every module parameter of the driver
# and nothing else. The parameter names come from the source text (every
# module_param* macro in a .c or .h file outside tools/), not from a built
# module, because the set of parameters depends on the build options.
#
#   make check          every parameter has exactly one "#   name=default  text"
#                       line in 8814au.conf; every name documented that way and
#                       every name on the active options line is a parameter;
#                       a "(live)" parameter is writable and read after load;
#                       a documented default equals the C literal, if any
#   make mutants        break the conf or the source in a scratch copy in turn;
#                       every such copy must fail the check
#
.PHONY: check mutants clean

check:
	sh ./check.sh

mutants:
	sh ./mutants.sh

clean:
	rm -rf mutant.tmp
