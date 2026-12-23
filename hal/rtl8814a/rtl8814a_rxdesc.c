/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#define _RTL8814A_RXDESC_C_

/* #include <drv_types.h> */
#include <rtl8814a_hal.h>

/*
 * Fill the RX attributes of a packet the aggregate parser accepted. Lengths,
 * the error bits, the rate and the packet kind come from the parser's view;
 * the fields read from the descriptor here are flags and small counters.
 * Three of them shape the frame's copy before its header is read
 * (rtw_os_alloc_recvframe()): the more-fragments bit and the fragment number
 * pick the size of its allocation, the QoS bit its alignment shift. The copy
 * holds the frame whatever they say. validate_recv_frame() then takes the
 * fragment number and the more-fragments bit from the frame header, and the
 * QoS bit for a data frame; a management or control frame keeps the
 * descriptor's QoS bit. A frame received in monitor mode never reaches
 * validate_recv_frame(): it keeps all three, and its radiotap fragment flag
 * is the descriptor's more-fragments bit.
 */
void rtl8814a_rx_fill_attrib(struct rx_pkt_attrib *pattrib, const struct rtl8814a_rx_pkt *pkt)
{
	const u8 *pdesc = pkt->desc;

	_rtw_memset(pattrib, 0, sizeof(struct rx_pkt_attrib));
	pattrib->bw = CHANNEL_WIDTH_MAX;

	/* from the validated view */
	pattrib->pkt_len = pkt->len;
	pattrib->crc_err = pkt->crc_err;
	pattrib->icv_err = pkt->icv_err;
	pattrib->for_monitor = pkt->for_monitor;
	pattrib->fcs_kept = pkt->fcs_kept;
	pattrib->drvinfo_sz = pkt->drvinfo_sz;
	pattrib->shift_sz = pkt->shift_sz;
	pattrib->physt = pkt->phy_status != NULL;
	pattrib->data_rate = pkt->rate;
	pattrib->pkt_rpt_type = pkt->is_c2h ? C2H_PACKET : NORMAL_RX;

	/* Offset 0 */
	pattrib->encrypt = (u8)GET_RX_STATUS_DESC_SECURITY_8814A(pdesc);/* ((le32_to_cpu(pdesc->rxdw0) >> 20) & 0x7); */
	pattrib->qos = (u8)GET_RX_STATUS_DESC_QOS_8814A(pdesc);/* (( le32_to_cpu( pdesc->rxdw0 ) >> 23) & 0x1); */ /* Qos data, wireless lan header length is 26 */
	pattrib->bdecrypted = !GET_RX_STATUS_DESC_SWDEC_8814A(pdesc);/* (le32_to_cpu(pdesc->rxdw0) & BIT(27))? 0:1; */

	/* Offset 4 */
	pattrib->priority = (u8)GET_RX_STATUS_DESC_TID_8814A(pdesc);/* ((le32_to_cpu(pdesc->rxdw1) >> 8) & 0xf); */
	pattrib->mdata = (u8)GET_RX_STATUS_DESC_MORE_DATA_8814A(pdesc);/* ((le32_to_cpu(pdesc->rxdw1) >> 26) & 0x1); */
	pattrib->paggr = (u8)GET_RX_STATUS_DESC_PAGGR_8814A(pdesc);
	pattrib->mfrag = (u8)GET_RX_STATUS_DESC_MORE_FRAG_8814A(pdesc);/* ((le32_to_cpu(pdesc->rxdw1) >> 27) & 0x1); */ /* more fragment bit */
#ifdef CONFIG_TCP_CSUM_OFFLOAD_RX
	pattrib->csum_valid = (u8)GET_RX_STATUS_DESC_TCPOFFLOAD_CHK_VLD_8814A(pdesc);
	pattrib->csum_err = (u8)GET_RX_STATUS_DESC_TCPOFFLOAD_CHKERR_8814A(pdesc);
#endif

	/* Offset 8 */
	pattrib->seq_num = (u16)GET_RX_STATUS_DESC_SEQ_8814A(pdesc);/* (le32_to_cpu(pdesc->rxdw2) & 0x00000fff); */
	pattrib->frag_num = (u8)GET_RX_STATUS_DESC_FRAG_8814A(pdesc);/* ((le32_to_cpu(pdesc->rxdw2) >> 12) & 0xf); */ /* fragmentation number */

	/* Offset 16 */
	pattrib->scrambler = (u8)GET_RX_STATUS_DESC_RX_SCRAMBLER_8814A(pdesc);
}
