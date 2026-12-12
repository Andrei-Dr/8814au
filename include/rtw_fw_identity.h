/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_FW_IDENTITY_H__
#define __RTW_FW_IDENTITY_H__

/*
 * The firmware as ethtool's driver information shows it (ethtool -i,
 * firmware-version): the version and the sub-version of the firmware the
 * chip runs, in decimal with a dot between them, and an empty text while the
 * chip runs none. The driver loads the firmware when it powers the chip on
 * (the first interface of the adapter is brought up) and the chip loses it
 * with its power: when the last interface goes down, while the driver keeps
 * an idle adapter powered off (inactive power save) and across a suspend. An
 * adapter shows none at those times, and none when the load failed.
 *
 * buf    the field, of len bytes; it always ends up terminated
 * ready  whether a firmware runs on the chip
 * ver    the version in the header of the firmware that was loaded last
 * sub    its sub-version
 *
 * Needs u16, size_t and snprintf().
 */
static inline void rtw_fw_version_str(char *buf, size_t len, int ready, u16 ver, u16 sub)
{
	if (!len)
		return;
	buf[0] = '\0';
	if (ready)
		snprintf(buf, len, "%u.%u", ver, sub);
}

#endif /* __RTW_FW_IDENTITY_H__ */
