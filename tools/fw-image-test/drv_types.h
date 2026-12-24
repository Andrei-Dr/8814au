/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The stand-in for include/drv_types.h that hal/rtl8814a/hal8814a_fw.c is
 * compiled over here: the two types its arrays are made of, and the build
 * the module has (a CE driver, the firmware embedded: the Makefile
 * holds include/autoconf.h to CONFIG_EMBEDDED_FWIMG 1). CONFIG_WOWLAN comes
 * from the command line, as from the module's Makefile.
 */
#ifndef FW_IMAGE_DRV_TYPES_H
#define FW_IMAGE_DRV_TYPES_H

#include <stdint.h>

typedef uint8_t u8;
typedef uint32_t u32;

#define LOAD_FW_HEADER_FROM_DRIVER
/* hal/phydm/phydm_types.h */
#define ODM_AP			0x01
#define ODM_CE			0x04
#define ODM_WIN			0x08
#define DM_ODM_SUPPORT_TYPE	ODM_CE

#endif
