/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Bounds of the phydm LA capture copy and repeat: small pure functions of
 * u32, used by hal/phydm/phydm_adc_sampling.c and compiled unchanged by
 * tools/la-bound-test.
 */
#ifndef __PHYDM_LA_BOUND_H__
#define __PHYDM_LA_BOUND_H__

/* the most repeats one lamode request may ask for */
#define PHYDM_LA_COUNT_MAX 16

/* the samples the copy may run: no more than the capture ring holds, no
 * more than the buffer holds, no more than were asked for */
static inline u32 phydm_la_smp_bound(u32 smp_number_max, u32 buf_length,
				     u32 want)
{
	u32 cap = buf_length >> 3;

	if (smp_number_max < cap)
		cap = smp_number_max;
	return want < cap ? want : cap;
}

/* is this byte address inside the capture ring [start_pos, end_pos)? */
static inline u32 phydm_la_ring_has(u32 start_pos, u32 end_pos, u32 byte_addr)
{
	return byte_addr >= start_pos && byte_addr < end_pos;
}

/* the address of byte_addr inside the ring, for a start at or past the
 * ring's end: the round-up read of the last two slots lands there */
static inline u32 phydm_la_ring_wrap(u32 start_pos, u32 end_pos, u32 byte_addr)
{
	if (byte_addr < end_pos)
		return byte_addr;
	return start_pos + (byte_addr - end_pos);
}

/* the repeats that may run for a requested count */
static inline u32 phydm_la_count_bound(u32 la_count)
{
	return la_count > PHYDM_LA_COUNT_MAX ? PHYDM_LA_COUNT_MAX : la_count;
}

#endif /* __PHYDM_LA_BOUND_H__ */
