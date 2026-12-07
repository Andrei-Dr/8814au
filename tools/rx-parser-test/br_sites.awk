# SPDX-License-Identifier: GPL-2.0
#
# The client bridge asks the frame before it believes a length in it: every
# protocol branch of nat25_db_handle() that reads behind the Ethernet header
# calls its length helper (include/rtw_br_frame.h, rtw_pppoe_tag.h) before
# its "switch (method)", so NAT25_CHECK, NAT25_INSERT and NAT25_LOOKUP get
# the same answer. The helpers are tested alone (test_br.c, test_pppoe.c);
# this is the proof that the module calls them. "want" is the number of
# branches that must do so.
/^int nat25_db_handle\(/ { f = 1 }
f && /^}/ { f = 0 }
# nothing is read from the frame before it is known to hold an Ethernet header
f && /skb->len < ETH_HLEN/ { hdr = 1 }
f && /skb->data/ && !hdr { early = 1 }
f && /protocol == __constant_htons\(ETH_P_IP\)\)/ { helper = "rtw_ipv4_hdr_len"; seen = 0 }
f && /protocol == __constant_htons\(ETH_P_ARP\)\)/ { helper = "rtw_arp_eth_ipv4_ok"; seen = 0 }
f && /protocol == __constant_htons\(ETH_P_PPP_DISC\)\)/ { helper = "rtw_pppoe_payload_len"; seen = 0 }
f && /protocol == __constant_htons\(0x888e\)\)/ { helper = "" }
f && /protocol == __constant_htons\(0xe2ae\)\)/ { helper = "" }
f && helper != "" && index($0, helper "(") { seen = 1 }
f && /switch \(method\)/ {
	if (helper != "") {
		n++
		if (!seen)
			bad = bad " " helper "()"
	}
	helper = ""
}
END {
	if (early || !hdr) {
		print "wiring: nat25_db_handle() reads the frame before it has asked for the Ethernet header"
		exit 1
	}
	if (bad != "" || n != want) {
		print "wiring: nat25_db_handle() has " n " of " want " protocol branches that ask a length helper before the switch;" \
		      " not called there:" (bad == "" ? " none" : bad)
		exit 1
	}
}
