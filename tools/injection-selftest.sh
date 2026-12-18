#!/bin/sh
#
# Non-destructive monitor injection self-test for rtl8814au.
# Tunes the monitor interface to a channel and checks that nl80211 reports it
# back (`iw dev <if> info`, issue #156: channel, and for 40/80 MHz also the
# width and center frequency), then sends a few crafted
# radiotap+802.11 management frames and reports TX delta. Any kernel WARNING
# logged during the run fails the test.
#
# Usage:
#   sudo ./tools/injection-selftest.sh --iface wlanX [--channel N] [--width 20|40|80] [--malformed yes|no] [--vif yes|no]
#   --malformed no skips the malformed-frame phase: drivers without the radiotap length checks spin in the
#   transmit path on it (long enough to trip a hardware watchdog).
#   The malformed-frame phase needs the module parameter rtw_inject_raw at 0 (its default): the test
#   stops before sending anything when it is set.
#   --vif yes repeats both phases through a monitor vif (iw ... interface add ... type monitor) and checks
#   that interface's own counters.
#   (40 sets HT40+; 80 needs a 5 GHz channel inside a standard 80 MHz block)
#

set -eu

IFACE=""
CHANNEL="6"
WIDTH="20"
MALFORMED="yes"
VIF="no"
OUTDIR="$(mktemp -d /tmp/rtl8814au-inject-XXXXXXXX)"

while [ $# -gt 0 ]; do
	case "$1" in
		--iface)
			IFACE="${2:-}"
			shift 2
			;;
		--channel)
			CHANNEL="${2:-}"
			shift 2
			;;
		--width)
			WIDTH="${2:-}"
			shift 2
			;;
		--malformed)
			MALFORMED="${2:-}"
			shift 2
			;;
		--vif)
			VIF="${2:-}"
			shift 2
			;;
		-h|--help)
			echo "Usage: $0 --iface IFACE [--channel N] [--width 20|40|80] [--malformed yes|no] [--vif yes|no]"
			exit 0
			;;
		*)
			echo "Unknown argument: $1" >&2
			exit 1
			;;
	esac
done

if [ "$(id -u)" -ne 0 ]; then
	echo "Run as root (use sudo)." >&2
	exit 1
fi

if [ -z "$IFACE" ]; then
	echo "Missing --iface" >&2
	exit 1
fi

# The malformed-frame phase expects the driver to refuse every frame of it. With the module
# parameter rtw_inject_raw set the driver sends some of them on purpose (frames shorter than
# 10 bytes, VHT rates it otherwise refuses), and the counts below do not hold.
RAW_PARAM=/sys/module/8814au/parameters/rtw_inject_raw
if [ "$MALFORMED" = yes ] && [ -r "$RAW_PARAM" ] && [ "$(cat "$RAW_PARAM")" != 0 ]; then
	echo "rtw_inject_raw is $(cat "$RAW_PARAM"): the malformed-frame phase holds only at 0." >&2
	echo "Write 0 to $RAW_PARAM, or pass --malformed no." >&2
	exit 1
fi

case "$CHANNEL" in
	''|*[!0-9]*)
		echo "Invalid --channel: $CHANNEL" >&2
		exit 1
		;;
esac

if [ "$CHANNEL" -le 14 ]; then
	ch_freq=$((2407 + 5 * CHANNEL))
	[ "$CHANNEL" -eq 14 ] && ch_freq=2484
else
	ch_freq=$((5000 + 5 * CHANNEL))
fi

case "$MALFORMED" in
	yes|no) ;;
	*) echo "Invalid --malformed: $MALFORMED (yes or no)" >&2; exit 1 ;;
esac
case "$VIF" in
	yes|no) ;;
	*) echo "Invalid --vif: $VIF (yes or no)" >&2; exit 1 ;;
esac
VIF_IFACE="rtwmon$$"

# iw argument and the center frequency the readback must show
case "$WIDTH" in
	20)
		iw_width=""
		expect_center=$ch_freq
		;;
	40)
		iw_width="HT40+"
		expect_center=$((ch_freq + 10))
		;;
	80)
		iw_width="80MHz"
		case "$CHANNEL" in
			36|40|44|48) block=42 ;;
			52|56|60|64) block=58 ;;
			100|104|108|112) block=106 ;;
			116|120|124|128) block=122 ;;
			132|136|140|144) block=138 ;;
			149|153|157|161) block=155 ;;
			*) echo "Channel $CHANNEL is not in a standard 80 MHz block" >&2; exit 1 ;;
		esac
		expect_center=$((5000 + 5 * block))
		;;
	*)
		echo "Invalid --width: $WIDTH (20, 40 or 80)" >&2
		exit 1
		;;
esac

if [ ! -d "/sys/class/net/$IFACE" ]; then
	echo "Interface does not exist: $IFACE" >&2
	exit 1
fi

orig_type="$(iw dev "$IFACE" info | awk '$1=="type"{print $2; exit}')"
[ -n "$orig_type" ] || orig_type="managed"

cleanup() {
	[ "$VIF" = yes ] && [ -d "/sys/class/net/$VIF_IFACE" ] && iw dev "$VIF_IFACE" del || true
	ip link set "$IFACE" down || true
	iw dev "$IFACE" set type "$orig_type" || true
	ip link set "$IFACE" up || true
}
trap cleanup EXIT

echo "Output directory: $OUTDIR"
echo "Interface: $IFACE"
echo "Original type: $orig_type"

# Anchor the WARNING check on a marker in the kernel log: a line count
# stops moving once the ring buffer is full.
dmesg_marker="rtl8814au-selftest-$$-$(date +%s)"
echo "$dmesg_marker" >/dev/kmsg

ip link set "$IFACE" down
iw dev "$IFACE" set type monitor
ip link set "$IFACE" up

# Issue #156: the channel set here must be reported back through nl80211.
iw dev "$IFACE" set channel "$CHANNEL" $iw_width
iw dev "$IFACE" info >"$OUTDIR/iw-info.txt" 2>&1 || true
readback_channel="$(awk '$1=="channel"{print $2; exit}' "$OUTDIR/iw-info.txt")"
readback_width="$(sed -n 's/.*width: \([0-9]*\) MHz.*/\1/p' "$OUTDIR/iw-info.txt" | head -n 1)"
readback_center="$(sed -n 's/.*center1: \([0-9]*\) MHz.*/\1/p' "$OUTDIR/iw-info.txt" | head -n 1)"

ifstat() { cat "/sys/class/net/${2:-$IFACE}/statistics/$1" 2>/dev/null || echo 0; }

# One phase per call: "valid" sends well-formed frames the driver must accept,
# "malformed" sends frames it must drop without stalling the transmit path.
# Each frame logs one line; the counts below are taken from those lines.
inject() {
	python3 - "${2:-$IFACE}" "$1" "$CHANNEL" "$WIDTH" <<'PY'
import socket
import struct
import sys
import time

iface, phase, channel, width = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
# radiotap RATE in 500 kb/s units: 1 Mb/s (CCK) on 2.4 GHz, 6 Mb/s on 5 GHz where CCK is refused
rate = 0x02 if channel <= 14 else 0x0c

def send(name: str, frame: bytes) -> None:
    s = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
    s.bind((iface, 0))
    t0 = time.monotonic()
    try:
        s.send(frame)
        res = "sent"
    except OSError as e:
        res = "refused:" + e.strerror.replace(" ", "_")
    print("frame=%s len=%d %s send_ms=%d" % (name, len(frame), res, (time.monotonic() - t0) * 1000))
    s.close()

# radiotap headers with len 12/14/18 to exercise parser paths
# rt12: RATE, TX_FLAGS (no ACK, no seqno)
rt12 = bytes([0x00,0x00,0x0c,0x00,0x04,0x80,0x00,0x00,rate,0x00,0x18,0x00])
# rt14: RATE, TX_FLAGS, DATA_RETRIES, one byte of trailing padding
rt14 = bytes([0x00,0x00,0x0e,0x00,0x04,0x80,0x02,0x00,rate,0x00,0x18,0x00,0x00,0x00])
# rt18: RATE, one pad byte, CHANNEL (frequency, flags), TX_FLAGS (no ACK, no seqno),
# two bytes of trailing padding
freq = 2484 if channel == 14 else (2407 + 5 * channel if channel <= 14 else 5000 + 5 * channel)
# 2 GHz + CCK or 5 GHz + OFDM, matching the RATE above
chan_flags = 0x00a0 if channel <= 14 else 0x0140
rt18 = bytes([0x00,0x00,0x12,0x00,0x0c,0x80,0x00,0x00,rate,0x00]) + struct.pack("<HHH", freq, chan_flags, 0x0018) + bytes(2)

# 802.11 deauth management frame (broadcast destination)
fc = b"\xc0\x00"      # deauth
dur = b"\x00\x00"
da = b"\xff\xff\xff\xff\xff\xff"
sa = b"\x12\x34\x56\x78\x9a\xbc"
bssid = b"\x12\x34\x56\x78\x9a\xbc"
seq = b"\x10\x00"
reason = b"\x07\x00"
mgmt = fc + dur + da + sa + bssid + seq + reason
# ACK: frame control, duration, receiver address; the shortest frame sent
ack = b"\xd4\x00" + dur + sa
# robust management frames shorter than or equal to a 24-byte header: a Deauth cut
# after addr2 and an Action frame without its category byte. They reach the
# driver's management frame protection only with a PMF key installed, which
# this test does not set up; injected frames must bypass it either way.
deauth16 = mgmt[:16]
action24 = b"\xd0\x00" + mgmt[2:24]

def rtap(present: int, fields: bytes) -> bytes:
    return struct.pack("<BBHI", 0, 0, 8 + len(fields), present) + fields

FLAGS, RATE, MCS, VHT = 1 << 1, 1 << 2, 1 << 19, 1 << 21
F_FCS = 0x10
MCS_HAVE_BW, MCS_HAVE_MCS = 0x01, 0x02
VHT_KNOWN_BW = 0x0040

def mcs(index: int, bw40: bool = False) -> bytes:
    return rtap(MCS, bytes([MCS_HAVE_MCS | MCS_HAVE_BW, 0x01 if bw40 else 0x00, index]))

def vht(mcs_idx: int, nss: int, bw: int = 0) -> bytes:
    # bandwidth code: 0 = 20, 1 = 40, 4 = 80 MHz; user 0 only
    return rtap(VHT, struct.pack("<HBB4BBBH", VHT_KNOWN_BW, 0, bw, (mcs_idx << 4) | nss, 0, 0, 0, 0, 0, 0))

if phase == "valid":
    for name, rt in (("rt12", rt12), ("rt14", rt14), ("rt18", rt18), ("mcs0", mcs(0))):
        send(name, rt + mgmt)
    send("ack10", rt12 + ack)
    send("deauth16", rt12 + deauth16)
    send("action24", rt12 + action24)
    # an MCS field without HAVE_MCS names no rate: sent at the default rate, as mac80211 does
    send("mcs_no_index", rtap(MCS, bytes([MCS_HAVE_BW, 0x00, 0x00])) + mgmt)
    # the frame ends in its FCS (radiotap FLAGS F_FCS): the driver strips it
    send("fcs", rtap(FLAGS, bytes([F_FCS])) + mgmt + bytes(4))
    if channel > 14:
        send("vht1ss_mcs0", vht(0, 1) + mgmt)
else:
    # 802.11 frames shorter than an ACK, behind the 18-byte header: the stack
    # refuses raw sends shorter than the netdev's 14-byte link header
    for n in (1, 9):
        send("short_%d" % n, rt18 + ack[:n])
    # rates the driver must refuse rather than send at another rate
    send("rate_not_legacy", rtap(RATE, bytes([0x0d])) + mgmt)
    send("rate_mcs32", mcs(32) + mgmt)
    send("rate_ht_4ss", mcs(24) + mgmt)
    if channel > 14:
        # on 2.4 GHz each of these would be refused as VHT on 2.4 GHz instead
        send("rate_vht_nss0", vht(0, 0) + mgmt)
        send("rate_vht_mcs10", vht(10, 1) + mgmt)
        send("rate_vht_mcs9_20mhz", vht(9, 1) + mgmt)
        send("rate_cck_5ghz", rtap(RATE, bytes([0x02])) + mgmt)
    else:
        send("rate_vht_2ghz", vht(0, 1) + mgmt)
    if width == 20:
        send("rate_ht40_on_20mhz", mcs(0, bw40=True) + mgmt)
    elif width == 40 and channel > 14:
        send("rate_vht80_on_40mhz", vht(0, 1, bw=4) + mgmt)
    # it_len below the 8-byte fixed header (0, 4, 7)
    for n in (0, 4, 7):
        send("it_len%d" % n, bytes([0x00, 0x00, n, 0x00, 0x00, 0x00, 0x00, 0x00]) + mgmt)
    # it_len past the end of the frame
    send("it_len_past_end", bytes([0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00]) + mgmt)
    # it_len 14 with RATE, CHANNEL and TX_FLAGS present: TX_FLAGS ends at byte 16
    send("it_len_short_of_fields", bytes([0x00,0x00,0x0e,0x00,0x0c,0x80,0x00,0x00,0x02,0x00,0x18,0x00,0x00,0x00]) + mgmt)
    # an ACK that claims to end in an FCS: 6 bytes are left once it is stripped
    send("fcs_short", rtap(FLAGS, bytes([F_FCS])) + ack)
    # radiotap header with no 802.11 frame behind it
    send("empty_frame", rt12)
    # 802.11 frame one byte longer than a management xmit buffer holds (2048 minus the
    # 48-byte TX descriptor). The netdev MTU keeps the stack from passing it today
    # (refused, not counted); the case guards the bound if the MTU ever grows.
    send("oversize", rt12 + mgmt + bytes(2001 - len(mgmt)))
PY
}

# drop-expected frames the stack handed to the driver (a refused send never reaches it)
count_sent() { grep -cE "^frame=[a-z_0-9]+ len=[0-9]+ sent " "$1" || true; }

before_tx="$(ifstat tx_packets)"
before_bytes="$(ifstat tx_bytes)"
before_drop="$(ifstat tx_dropped)"
inject valid >"$OUTDIR/valid.log"
sleep 1
after_tx="$(ifstat tx_packets)"
after_bytes="$(ifstat tx_bytes)"
valid_delta_drop=$(($(ifstat tx_dropped) - before_drop))
delta_pkts=$((after_tx - before_tx))
delta_bytes=$((after_bytes - before_bytes))
valid_total="$(grep -c '^frame=' "$OUTDIR/valid.log" || true)"
valid_sent="$(count_sent "$OUTDIR/valid.log")"

mal_before_tx="$(ifstat tx_packets)"
mal_before_drop="$(ifstat tx_dropped)"
: >"$OUTDIR/malformed.log"
[ "$MALFORMED" = yes ] && inject malformed >"$OUTDIR/malformed.log"
sleep 1
mal_delta_tx=$(($(ifstat tx_packets) - mal_before_tx))
mal_delta_drop=$(($(ifstat tx_dropped) - mal_before_drop))
mal_sent="$(count_sent "$OUTDIR/malformed.log")"

# the same two phases through a monitor vif, on the vif's own counters
: >"$OUTDIR/vif-valid.log"
: >"$OUTDIR/vif-malformed.log"
vif_added=no
if [ "$VIF" = yes ] && iw dev "$IFACE" interface add "$VIF_IFACE" type monitor && ip link set "$VIF_IFACE" up; then
	vif_added=yes
	vif_before_tx="$(ifstat tx_packets "$VIF_IFACE")"
	vif_before_drop="$(ifstat tx_dropped "$VIF_IFACE")"
	inject valid "$VIF_IFACE" >"$OUTDIR/vif-valid.log"
	sleep 1
	vif_valid_delta_tx=$(($(ifstat tx_packets "$VIF_IFACE") - vif_before_tx))
	vif_valid_delta_drop=$(($(ifstat tx_dropped "$VIF_IFACE") - vif_before_drop))
	vif_before_tx="$(ifstat tx_packets "$VIF_IFACE")"
	vif_before_drop="$(ifstat tx_dropped "$VIF_IFACE")"
	[ "$MALFORMED" = yes ] && inject malformed "$VIF_IFACE" >"$OUTDIR/vif-malformed.log"
	sleep 1
	vif_mal_delta_tx=$(($(ifstat tx_packets "$VIF_IFACE") - vif_before_tx))
	vif_mal_delta_drop=$(($(ifstat tx_dropped "$VIF_IFACE") - vif_before_drop))
	ip link set "$VIF_IFACE" down || true
	iw dev "$VIF_IFACE" del || true
fi
vif_valid_sent="$(count_sent "$OUTDIR/vif-valid.log")"
vif_mal_sent="$(count_sent "$OUTDIR/vif-malformed.log")"

cat "$OUTDIR/valid.log" "$OUTDIR/malformed.log" "$OUTDIR/vif-valid.log" "$OUTDIR/vif-malformed.log" >"$OUTDIR/python.log"
slow_sends="$(awk '{split($NF, a, "="); if (a[2] + 0 > 500) c++} END {print c + 0}' "$OUTDIR/python.log")"
dmesg_tail="$OUTDIR/dmesg-tail.txt"
dmesg | awk -v m="$dmesg_marker" 'seen; index($0, m) {seen = 1}' >"$dmesg_tail" 2>/dev/null || true
marker_seen="$(dmesg | grep -c "$dmesg_marker" || true)"
error_hits="$(awk '/(rtw|8814au).*(fail|error|drop|invalid|radiotap)/{c++} END{print c+0}' "$dmesg_tail" 2>/dev/null || echo 0)"
warn_hits="$(awk '/WARNING:/{c++} END{print c+0}' "$dmesg_tail" 2>/dev/null || echo 0)"

{
	echo "before_tx=$before_tx"
	echo "after_tx=$after_tx"
	echo "delta_pkts=$delta_pkts"
	echo "before_bytes=$before_bytes"
	echo "after_bytes=$after_bytes"
	echo "delta_bytes=$delta_bytes"
	echo "valid_total=$valid_total valid_sent=$valid_sent valid_delta_dropped=$valid_delta_drop"
	echo "malformed_sent=$mal_sent malformed_delta_tx=$mal_delta_tx malformed_delta_dropped=$mal_delta_drop slow_sends=$slow_sends"
	if [ "$vif_added" = yes ]; then
		echo "vif_valid_sent=$vif_valid_sent vif_valid_delta_tx=$vif_valid_delta_tx vif_valid_delta_dropped=$vif_valid_delta_drop"
		echo "vif_malformed_sent=$vif_mal_sent vif_malformed_delta_tx=$vif_mal_delta_tx vif_malformed_delta_dropped=$vif_mal_delta_drop"
	fi
	echo "dmesg_error_hits=$error_hits"
	echo "dmesg_warning_hits=$warn_hits"
	echo "channel_set=$CHANNEL"
	echo "channel_readback=${readback_channel:-none}"
	echo "width_set=$WIDTH width_readback=${readback_width:-none}"
	echo "center_expected=$expect_center center_readback=${readback_center:-none}"
	echo "python_log:"
	cat "$OUTDIR/python.log"
} | tee "$OUTDIR/report.txt"

if [ "$marker_seen" -eq 0 ]; then
	echo "FAIL: the kernel log wrapped past the start marker; WARNINGs cannot be checked"
	exit 1
fi

if [ "$warn_hits" -gt 0 ]; then
	echo "FAIL: kernel WARNING logged during the test (see $dmesg_tail)"
	exit 1
fi

if [ "$readback_channel" != "$CHANNEL" ]; then
	echo "FAIL: set channel $CHANNEL but iw dev info reports ${readback_channel:-no channel} (issue #156)"
	exit 1
fi
if [ "$readback_width" != "$WIDTH" ] || [ "$readback_center" != "$expect_center" ]; then
	echo "FAIL: set $WIDTH MHz centered at $expect_center MHz but iw dev info reports ${readback_width:-no} MHz centered at ${readback_center:-no} MHz"
	exit 1
fi
echo "PASS: monitor channel $CHANNEL, $WIDTH MHz, center $expect_center MHz reported back by iw dev info"

# Counted on hand-off to the driver, not on air: this proves the driver
# accepted every frame, a second radio has to prove transmission.
if [ "$valid_sent" -ne "$valid_total" ]; then
	echo "FAIL: the stack refused $((valid_total - valid_sent)) of $valid_total valid frames (see $OUTDIR/valid.log)"
	exit 1
fi
if [ "$delta_pkts" -ne "$valid_sent" ] || [ "$delta_bytes" -le 0 ]; then
	echo "FAIL: $valid_sent valid frames injected, tx_packets moved by $delta_pkts and tx_bytes by $delta_bytes"
	exit 1
fi
if [ "$valid_delta_drop" -ne 0 ]; then
	echo "FAIL: tx_dropped moved by $valid_delta_drop while $valid_sent valid frames were injected"
	exit 1
fi
echo "PASS: all $valid_sent valid injected frames were accepted by the driver, none counted as dropped"

if [ "$slow_sends" -gt 0 ]; then
	echo "FAIL: $slow_sends injected frame(s) took over 500 ms to send (see $OUTDIR/python.log)"
	exit 1
fi
if [ "$MALFORMED" != yes ]; then
	echo "SKIP: malformed-frame phase (--malformed no)"
elif [ "$mal_delta_tx" -ne 0 ] || [ "$mal_delta_drop" -ne "$mal_sent" ]; then
	echo "FAIL: $mal_sent malformed frames reached the driver: tx_packets moved by $mal_delta_tx, tx_dropped by $mal_delta_drop (want 0 and $mal_sent)"
	exit 1
else
	echo "PASS: $mal_sent malformed frames dropped and counted in tx_dropped, no transmit stall"
fi

if [ "$VIF" != yes ]; then
	exit 0
fi
if [ "$vif_added" != yes ]; then
	echo "FAIL: could not add and bring up monitor vif $VIF_IFACE on $IFACE"
	exit 1
fi
if [ "$vif_valid_sent" -ne "$valid_total" ] || [ "$vif_valid_delta_tx" -ne "$vif_valid_sent" ] || [ "$vif_valid_delta_drop" -ne 0 ]; then
	echo "FAIL: monitor vif: $vif_valid_sent of $valid_total valid frames sent, tx_packets moved by $vif_valid_delta_tx, tx_dropped by $vif_valid_delta_drop (want $valid_total and 0)"
	exit 1
fi
echo "PASS: monitor vif accepted all $vif_valid_sent valid injected frames on its own counters"
if [ "$MALFORMED" = yes ]; then
	if [ "$vif_mal_delta_tx" -ne 0 ] || [ "$vif_mal_delta_drop" -ne "$vif_mal_sent" ]; then
		echo "FAIL: monitor vif: $vif_mal_sent malformed frames, tx_packets moved by $vif_mal_delta_tx, tx_dropped by $vif_mal_delta_drop (want 0 and $vif_mal_sent)"
		exit 1
	fi
	echo "PASS: monitor vif dropped and counted all $vif_mal_sent malformed frames"
fi
exit 0
