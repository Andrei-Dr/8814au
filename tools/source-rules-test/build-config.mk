# SPDX-License-Identifier: GPL-2.0
#
# Read with the driver's Makefile (make -f Makefile -f build-config.mk
# secreg-build-config): prints the compiler flags the module's build sets,
# with every Makefile setting of the chip and bus as it stands.
.PHONY: secreg-build-config
secreg-build-config:
	@echo $(ccflags-y) $(EXTRA_CFLAGS) $(subdir-ccflags-y)

# make -f Makefile -f build-config.mk secreg-build-objs KERNELRELEASE=0 src=.:
# the objects of the module as kbuild reads the Makefile, chip and bus as it
# stands (the file list the tree-wide rules name)
.PHONY: secreg-build-objs
secreg-build-objs:
	@echo $($(MODULE_NAME)-y)
