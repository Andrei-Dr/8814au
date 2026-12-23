/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The spatial streams a station entry is given and the MIMO type the rate
 * adaptation reads from them (rtw_get_sta_tx_nss(), rtw_get_sta_rx_nss(),
 * rtw_hal_update_sta_mimo_type()). No driver around it: tools/sta-info-test
 * runs it on the build host.
 *
 * An entry's streams are the HAL's, bounded by the count of the peer's VHT
 * MCS map or HT MCS set. Those come from the peer's frames (its association
 * request to an AP, the association response to a station) and a map can
 * mark every stream count "not supported": it counts 0.
 *
 * Needs s8, bool and enum rf_type (include/cmn_info/rtw_sta_info.h) from the
 * includer.
 */
#ifndef __RTW_STA_NSS_H_
#define __RTW_STA_NSS_H_

/*
 * rtw_sta_nss_floor - the streams an entry is given from the bounded count
 * @nss: the HAL's streams bounded by the peer's count
 *
 * One at least: a peer that names no stream it can take is sent and heard
 * as a peer of one, the same as one whose HT set is empty
 * (rtw_ht_mcsset_to_nss()).
 */
static inline s8 rtw_sta_nss_floor(s8 nss)
{
	return nss < 1 ? 1 : nss;
}

/*
 * rtw_sta_mimo_type - the MIMO type of an entry with these streams
 * @tx_nss: its transmit streams
 * @rx_nss: its receive streams
 * @type: gets the type
 *
 * Returns whether the pair has a type of its own. Any other pair (fewer
 * receive than transmit streams, or one transmit stream with three or more
 * receive streams, from uneven stream parameters or a transmit limit of the
 * HAL, or a count of no stream) takes the even type of its smaller side, one to four streams:
 * transmit 3 and receive 2 is 2T2R, every stream both sides can take. That
 * is never fewer than 1T1R, the type of a new entry, which such a pair kept
 * before (phydm_get_tx_stream_num() reads the transmit streams from it).
 */
static inline bool rtw_sta_mimo_type(s8 tx_nss, s8 rx_nss, enum rf_type *type)
{
	if (tx_nss == 1 && rx_nss == 1)
		*type = RF_1T1R;
	else if (tx_nss == 1 && rx_nss == 2)
		*type = RF_1T2R;
	else if (tx_nss == 2 && rx_nss == 2)
		*type = RF_2T2R;
	else if (tx_nss == 2 && rx_nss == 3)
		*type = RF_2T3R;
	else if (tx_nss == 2 && rx_nss == 4)
		*type = RF_2T4R;
	else if (tx_nss == 3 && rx_nss == 3)
		*type = RF_3T3R;
	else if (tx_nss == 3 && rx_nss == 4)
		*type = RF_3T4R;
	else if (tx_nss == 4 && rx_nss == 4)
		*type = RF_4T4R;
	else {
		s8 n = tx_nss < rx_nss ? tx_nss : rx_nss;

		if (n >= 4)
			*type = RF_4T4R;
		else if (n == 3)
			*type = RF_3T3R;
		else if (n == 2)
			*type = RF_2T2R;
		else
			*type = RF_1T1R;
		return false;
	}
	return true;
}

#endif /* __RTW_STA_NSS_H_ */
