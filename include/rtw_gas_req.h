/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A received GAS initial request: whether the driver holds off scans for its
 * answer. The decision, without the driver around it, so that
 * tools/gas-req-test can run it on the build host.
 *
 * Needs bool from the includer.
 */
#ifndef __RTW_GAS_REQ_H_
#define __RTW_GAS_REQ_H_

/*
 * rtw_gas_req_holds_scan - does a received GAS initial request stop scans?
 * @roch: a remain-on-channel is in progress on an interface of the adapter
 * @ap: the receiving interface is an access point (a P2P group owner too)
 * @p2p_client: the receiving interface is a P2P group client
 *
 * Today every request does, whoever sent it.
 */
static inline bool rtw_gas_req_holds_scan(bool roch, bool ap, bool p2p_client)
{
	(void)roch;
	(void)ap;
	(void)p2p_client;
	return true;
}

#endif /* __RTW_GAS_REQ_H_ */
