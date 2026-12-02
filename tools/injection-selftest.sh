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
#   sudo ./tools/injection-selftest.sh --iface wlanX [--channel N] [--width 20|40|80]
#   (40 sets HT40+; 80 needs a 5 GHz channel inside a standard 80 MHz block)
#

set -eu

IFACE=""
CHANNEL="6"
WIDTH="20"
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
		-h|--help)
			echo "Usage: $0 --iface IFACE [--channel N] [--width 20|40|80]"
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

before_tx="$(cat "/sys/class/net/$IFACE/statistics/tx_packets" 2>/dev/null || echo 0)"
before_bytes="$(cat "/sys/class/net/$IFACE/statistics/tx_bytes" 2>/dev/null || echo 0)"

python3 - "$IFACE" >"$OUTDIR/python.log" <<'PY'
import socket
import struct
import sys

iface = sys.argv[1]

def send(frame: bytes) -> None:
    s = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
    s.bind((iface, 0))
    s.send(frame)
    s.close()

# radiotap headers with len 12/14/18 to exercise parser paths
rt12 = bytes([0x00,0x00,0x0c,0x00,0x04,0x80,0x00,0x00,0x02,0x00,0x18,0x00])
rt14 = bytes([0x00,0x00,0x0e,0x00,0x0c,0x80,0x00,0x00,0x02,0x00,0x18,0x00,0x00,0x00])
rt18 = bytes([0x00,0x00,0x12,0x00,0x0c,0x80,0x00,0x00,0x02,0x00,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00])

# 802.11 deauth management frame (broadcast destination)
fc = b"\xc0\x00"      # deauth
dur = b"\x00\x00"
da = b"\xff\xff\xff\xff\xff\xff"
sa = b"\x12\x34\x56\x78\x9a\xbc"
bssid = b"\x12\x34\x56\x78\x9a\xbc"
seq = b"\x10\x00"
reason = b"\x07\x00"
mgmt = fc + dur + da + sa + bssid + seq + reason

for rt in (rt12, rt14, rt18):
    send(rt + mgmt)

print("sent_frames=3")
PY

sleep 1
after_tx="$(cat "/sys/class/net/$IFACE/statistics/tx_packets" 2>/dev/null || echo 0)"
after_bytes="$(cat "/sys/class/net/$IFACE/statistics/tx_bytes" 2>/dev/null || echo 0)"
delta_pkts=$((after_tx - before_tx))
delta_bytes=$((after_bytes - before_bytes))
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

if [ "$delta_pkts" -gt 0 ] || [ "$delta_bytes" -gt 0 ]; then
	echo "PASS: monitor injection TX counters increased after test frames"
	exit 0
fi

if [ "$error_hits" -eq 0 ]; then
	echo "PASS: monitor injection frames sent from userspace with no driver-side error signatures"
	exit 0
fi

echo "CHECK: monitor injection needs deeper repro (driver-side error signatures seen)"
exit 2
