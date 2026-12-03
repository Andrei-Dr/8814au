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
#   sudo ./tools/injection-selftest.sh --iface wlanX [--channel N] [--width 20|40|80] [--malformed yes|no]
#   --malformed no skips the malformed-frame phase: drivers without the radiotap length checks spin in the
#   transmit path on it (long enough to trip a hardware watchdog).
#   (40 sets HT40+; 80 needs a 5 GHz channel inside a standard 80 MHz block)
#

set -eu

IFACE=""
CHANNEL="6"
WIDTH="20"
MALFORMED="yes"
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
		-h|--help)
			echo "Usage: $0 --iface IFACE [--channel N] [--width 20|40|80] [--malformed yes|no]"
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

ifstat() { cat "/sys/class/net/$IFACE/statistics/$1" 2>/dev/null || echo 0; }

# One phase per call: "valid" sends three well-formed frames, "malformed" sends
# frames the driver must drop without stalling the transmit path.
inject() {
	python3 - "$IFACE" "$1" "$CHANNEL" <<'PY'
import socket
import sys
import time

iface, phase, channel = sys.argv[1], sys.argv[2], int(sys.argv[3])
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
# rt18: RATE, CHANNEL, TX_FLAGS, two bytes of trailing padding
rt18 = bytes([0x00,0x00,0x12,0x00,0x0c,0x80,0x00,0x00,rate,0x00,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00])

# 802.11 deauth management frame (broadcast destination)
fc = b"\xc0\x00"      # deauth
dur = b"\x00\x00"
da = b"\xff\xff\xff\xff\xff\xff"
sa = b"\x12\x34\x56\x78\x9a\xbc"
bssid = b"\x12\x34\x56\x78\x9a\xbc"
seq = b"\x10\x00"
reason = b"\x07\x00"
mgmt = fc + dur + da + sa + bssid + seq + reason

if phase == "valid":
    for name, rt in (("rt12", rt12), ("rt14", rt14), ("rt18", rt18)):
        send(name, rt + mgmt)
else:
    # it_len below the 8-byte fixed header (0, 4, 7)
    for n in (0, 4, 7):
        send("it_len%d" % n, bytes([0x00, 0x00, n, 0x00, 0x00, 0x00, 0x00, 0x00]) + mgmt)
    # it_len past the end of the frame
    send("it_len_past_end", bytes([0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00]) + mgmt)
    # it_len 14 with RATE, CHANNEL and TX_FLAGS present: TX_FLAGS ends at byte 16
    send("it_len_short_of_fields", bytes([0x00,0x00,0x0e,0x00,0x0c,0x80,0x00,0x00,0x02,0x00,0x18,0x00,0x00,0x00]) + mgmt)
    # radiotap header with no 802.11 frame behind it
    send("empty_frame", rt12)
    # 802.11 frame one byte longer than a management xmit buffer holds (2048 minus the
    # 48-byte TX descriptor). The netdev MTU keeps the stack from passing it today
    # (refused, not counted); the case guards the bound if the MTU ever grows.
    send("oversize", rt12 + mgmt + bytes(2001 - len(mgmt)))
PY
}

before_tx="$(ifstat tx_packets)"
before_bytes="$(ifstat tx_bytes)"
before_drop="$(ifstat tx_dropped)"
inject valid >"$OUTDIR/python.log"
sleep 1
after_tx="$(ifstat tx_packets)"
after_bytes="$(ifstat tx_bytes)"
valid_delta_drop=$(($(ifstat tx_dropped) - before_drop))
delta_pkts=$((after_tx - before_tx))
delta_bytes=$((after_bytes - before_bytes))

mal_before_tx="$(ifstat tx_packets)"
mal_before_drop="$(ifstat tx_dropped)"
[ "$MALFORMED" = yes ] && inject malformed >>"$OUTDIR/python.log"
sleep 1
mal_delta_tx=$(($(ifstat tx_packets) - mal_before_tx))
mal_delta_drop=$(($(ifstat tx_dropped) - mal_before_drop))
mal_sent="$(grep -cE '^frame=(it_len|empty|oversize)[a-z_0-9]* len=[0-9]+ sent ' "$OUTDIR/python.log" || true)"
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
	echo "malformed_sent=$mal_sent malformed_delta_tx=$mal_delta_tx malformed_delta_dropped=$mal_delta_drop slow_sends=$slow_sends"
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
if [ "$delta_pkts" -ne 3 ] || [ "$delta_bytes" -le 0 ]; then
	echo "FAIL: 3 valid frames injected, tx_packets moved by $delta_pkts and tx_bytes by $delta_bytes"
	exit 1
fi
if [ "$valid_delta_drop" -ne 0 ]; then
	echo "FAIL: tx_dropped moved by $valid_delta_drop while 3 valid frames were injected"
	exit 1
fi
echo "PASS: all 3 valid injected frames were accepted by the driver, none counted as dropped"

if [ "$slow_sends" -gt 0 ]; then
	echo "FAIL: $slow_sends injected frame(s) took over 500 ms to send (see $OUTDIR/python.log)"
	exit 1
fi
if [ "$MALFORMED" != yes ]; then
	echo "SKIP: malformed-frame phase (--malformed no)"
	exit 0
fi
if [ "$mal_delta_tx" -ne 0 ] || [ "$mal_delta_drop" -ne "$mal_sent" ]; then
	echo "FAIL: $mal_sent malformed frames reached the driver: tx_packets moved by $mal_delta_tx, tx_dropped by $mal_delta_drop (want 0 and $mal_sent)"
	exit 1
fi
echo "PASS: $mal_sent malformed frames dropped and counted in tx_dropped, no transmit stall"
exit 0
