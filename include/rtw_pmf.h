/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_PMF_H__
#define __RTW_PMF_H__

/*
 * Management frame protection (802.11w): the rules that are plain logic,
 * apart from the frames and the timers, so that a user-space test can run
 * them as the module has them (tools/pmf-test).
 */

/*
 * Whether a received management frame is held to the protection rules at
 * all: an unprotected deauthentication, disassociation or robust action
 * frame of a peer is then refused, a protected one decrypted, a
 * group-addressed one verified with the BIP key.
 *
 * bip_key: a BIP key (IGTK) is installed. mfp_peer: the frame comes from a
 * station entry that negotiated management frame protection. peer_keyed:
 * that entry's pairwise key is installed.
 *
 * The rules hold from the BIP key on, and also from the pairwise key of a
 * protecting peer on: the BIP key is the last key of a handshake to arrive,
 * and one the driver cannot take (a cipher it does not have) never does.
 * Asking for the BIP key alone left such a link without any of the rules,
 * its unicast frames included, which the pairwise key protects.
 *
 * With neither, nothing is checked, as before: a frame with the Protected
 * bit can be a shared-key authentication frame of a network without
 * protection, and its handler decrypts it.
 */
static inline int rtw_pmf_rx_checked(int bip_key, int mfp_peer, int peer_keyed)
{
	return bip_key || (mfp_peer && peer_keyed);
}

/*
 * A group-addressed robust frame of a protecting peer is verified with the
 * BIP key and its packet number. Where the rules hold without a BIP key
 * there is nothing to verify it with: it is refused, not checked against
 * the empty key slot.
 */
static inline int rtw_pmf_bip_verifiable(int bip_key)
{
	return bip_key != 0;
}

#endif /* __RTW_PMF_H__ */
