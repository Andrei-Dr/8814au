/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A received GAS initial request: whether the driver holds off scans for its
 * answer. The decision, without the driver around it, so that
 * tools/gas-req-test can run it on the build host.
 *
 * Every such request goes up to cfg80211 unchanged, whatever this says. Ahead
 * of that, the driver can deny scans for a moment and abort a running one on
 * every interface of the adapter, so that the answer user space sends goes out
 * on the channel. Any station in range can send the request, so the driver
 * does it only where an exchange of user space that the request can belong to
 * is open:
 *
 *  - a remain-on-channel of user space is in progress on an interface of the
 *    adapter: a P2P device listening (alone or in the listen phase of a find)
 *    answers service discovery, a DPP configurator listening or waiting off
 *    its channel answers the configuration request;
 *  - the interface is an access point: hostapd's GAS server (ANQP, DPP)
 *    answers any station, and a P2P group owner answers service discovery;
 *  - the interface is a P2P group client: wpa_supplicant's P2P device answers
 *    service discovery on it.
 *
 * Elsewhere (a station, the common case) the request no longer stops a scan.
 * The answer's own transmit still denies scans and aborts a running one before
 * it is sent, so an exchange this leaves out (a DPP configurator that started
 * on its own channel, with no remain-on-channel) still completes: its previous
 * transmit set that deny.
 *
 * The P2P role and state are not read: the first P2P scan or remain-on-channel
 * sets them, they stay set until the interface goes down, and once they are
 * set every connect of a plain station takes the P2P client role. A group
 * client is told by its interface type instead, which wpa_supplicant makes a
 * P2P client for the group and a station again for anything else.
 *
 * Needs bool from the includer.
 */
#ifndef __RTW_GAS_REQ_H_
#define __RTW_GAS_REQ_H_

/*
 * rtw_gas_req_holds_scan - does a received GAS initial request stop scans?
 * @roch: a remain-on-channel is in progress on an interface of the adapter
 * @ap: the receiving interface is an access point (a P2P group owner too)
 * @p2p_client: the receiving interface is a P2P group client (its type)
 */
static inline bool rtw_gas_req_holds_scan(bool roch, bool ap, bool p2p_client)
{
	return roch || ap || p2p_client;
}

#endif /* __RTW_GAS_REQ_H_ */
