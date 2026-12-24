// SPDX-License-Identifier: GPL-2.0
/*
 * The 8814A firmware images the module embeds (hal/rtl8814a/hal8814a_fw.c,
 * compiled here whole, over the stand-in drv_types.h, beside this file),
 * in the default build and in one with CONFIG_WOWLAN:
 * - the NIC image is in both, its bytes those recorded below;
 * - the WoWLAN image, which only a CONFIG_WOWLAN build reads
 *   (rtl8814a_hal_init.c), is in that build, its bytes those recorded
 *   below, and in no other: the default build carries none of its bytes;
 * - both are const, read-only data.
 * See the Makefile.
 */
#include <stdio.h>
#include "drv_types.h"
#include "hal8814a_fw.h"

static unsigned int checks, failures;

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* FNV-1a, 64 bits: enough to tell the recorded bytes from any others */
static unsigned long long digest(const u8 *p, u32 n)
{
	unsigned long long h = 0xcbf29ce484222325ULL;

	while (n--) {
		h ^= *p++;
		h *= 0x100000001b3ULL;
	}
	return h;
}

/* the images as recorded: length, the 3081 header's signature, version and sub-version, digest */
#define NIC_LEN		68320
#define NIC_DIGEST	0x1ce6e36abbb71848ULL
#define WOW_LEN		45944
#define WOW_DIGEST	0x984b92978a89ce04ULL

static void image(const char *what, const u8 *p, u32 len, u32 want_len, unsigned long long want)
{
	unsigned long long got = digest(p, len);

	CHECK(len == want_len, "%s image: %u bytes, not %u", what, len, want_len);
	CHECK((p[0] | p[1] << 8) == 0x8814 && (p[4] | p[5] << 8) == 33 && p[6] == 6,
	      "%s image: signature %02x%02x, version %u, sub-version %u, not 8814, 33, 6", what, p[1], p[0],
	      p[4] | p[5] << 8, p[6]);
	CHECK(got == want, "%s image: digest %016llx, not %016llx", what, got, want);
}

#ifndef CONFIG_WOWLAN
/*
 * Where the build has no WoWLAN image these stand in, empty; an image that
 * hal8814a_fw.c still defines takes their place at the link.
 */
__attribute__((weak)) u8 array_mp_8814a_fw_wowlan[WOW_LEN];
__attribute__((weak)) u32 array_length_mp_8814a_fw_wowlan;
#endif

/*
 * An image is read only: const in hal8814a_fw.h, which hal8814a_fw.c
 * includes, so the compiler holds the definitions to it, and the module
 * keeps the bytes in read-only data.
 */
#define READ_ONLY(a) __builtin_types_compatible_p(__typeof__(&(a)[0]), const u8 *)

int main(void)
{
	CHECK(READ_ONLY(array_mp_8814a_fw_nic), "the NIC image is not const");
	image("NIC", array_mp_8814a_fw_nic, array_length_mp_8814a_fw_nic, NIC_LEN, NIC_DIGEST);
#ifdef CONFIG_WOWLAN
	CHECK(READ_ONLY(array_mp_8814a_fw_wowlan), "the WoWLAN image is not const");
	image("WoWLAN", array_mp_8814a_fw_wowlan, array_length_mp_8814a_fw_wowlan, WOW_LEN, WOW_DIGEST);
#else
	CHECK(array_length_mp_8814a_fw_wowlan == 0 && array_mp_8814a_fw_wowlan[0] == 0,
	      "a build without CONFIG_WOWLAN carries the WoWLAN image (%u bytes), which only CONFIG_WOWLAN reads",
	      array_length_mp_8814a_fw_wowlan);
#endif
	printf("fw-image (%s): %u of %u checks failed\n",
#ifdef CONFIG_WOWLAN
	       "CONFIG_WOWLAN",
#else
	       "default",
#endif
	       failures, checks);
	return failures ? 1 : 0;
}
