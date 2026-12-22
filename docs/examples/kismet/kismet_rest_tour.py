# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A tour of Kismet's REST API with the standard library: no SDK, no radio access of ours.

  1. list the sources Kismet holds (uuid, name, interface, running, hopping, channel)
  2. optionally lock a source to a channel (--lock-channel), which stops its hopping
  3. read the packet rate of a source from its packet counter, twice, --seconds apart
  4. optionally fetch the first bytes of its pcapng stream into a file (--pcap-out)

Steps 2 and 4 are the only ones that do anything but read, and each runs only when asked. Locking the channel
makes Kismet the one writer of the phy's channel; do not run it while a program using the SDK's iface.set_channel
holds the same adapter (see kismet_owns_radio.py for the hand-over).

  KISMET_TOKEN=... python kismet_rest_tour.py --seconds 5 --lock-channel 2437 --pcap-out kismet.pcapng

Without --uuid the first running source is the one steps 2 to 4 use.

Exit codes: 0 done, 1 no running source, 2 Kismet unreachable or refused, 4 the stream was not a pcapng.
"""
import argparse
import os
import sys
import time

from kismet_rest import Kismet, KismetError, field, hopping

PCAPNG_SHB = bytes.fromhex('0a0d0d0a')  # block type of a pcapng section header block


def main(argv=None, env=None, client=None, out=None, sleep=time.sleep):
    out = out or sys.stdout
    args = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    args.add_argument('--uuid', help='the source to use (default: the first running one)')
    args.add_argument('--seconds', type=float, default=5.0, help='the time between the two packet counts')
    args.add_argument('--lock-channel', help='lock the source to this channel (Kismet syntax; MHz works)')
    args.add_argument('--pcap-out', help='write the first bytes of the pcapng stream to this file')
    args.add_argument('--pcap-bytes', type=int, default=4096)
    a = args.parse_args(argv)
    env = os.environ if env is None else env

    def say(text):
        print(text, file=out)

    try:
        rest = Kismet.from_env(env)
        sources = rest.sources()
        for s in sources:
            say('source uuid=%s name=%s interface=%s running=%s hopping=%s channel=%r' % (
                field(s, 'uuid'), field(s, 'name'), field(s, 'interface'), 'yes' if field(s, 'running') else 'no',
                'yes' if hopping(s) else 'no', field(s, 'channel')))
        running = [s for s in sources if field(s, 'running') and (a.uuid is None or field(s, 'uuid') == a.uuid)]
        if not running:
            say('kismet: no running source%s' % (' with uuid ' + a.uuid if a.uuid else ''))
            return 1
        src = running[0]
        uuid, name = field(src, 'uuid'), field(src, 'name')

        if a.lock_channel:
            rest.lock_channel(uuid, a.lock_channel)
            say('kismet locked %s at %s' % (name, a.lock_channel))

        first = field(src, 'num_packets', 0)
        sleep(a.seconds)
        later = [s for s in rest.sources() if field(s, 'uuid') == uuid]
        count = field(later[0], 'num_packets', 0) if later else first
        say('source %s packets/s %.1f (%d packets in %g s)' % (name, (count - first) / a.seconds, count - first,
                                                               a.seconds))

        if a.pcap_out:
            head = rest.pcap_head(uuid, a.pcap_bytes)
            with open(a.pcap_out, 'wb') as f:
                f.write(head)
            if not head.startswith(PCAPNG_SHB):
                say('kismet: the stream does not start with a pcapng section header: %s' % head[:8].hex())
                return 4
            say('wrote %d bytes of the pcapng stream (starts with a pcapng section header) to %s' % (
                len(head), a.pcap_out))
    except KismetError as e:
        say('kismet: %s' % e)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
