# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Kismet owns the interface, the SDK observes.

Kismet opened the adapter with its own source line and hops. For this driver's name Kismet makes no vif: it puts
the interface itself into monitor mode and sets its flags (its `fcsfail` source option). This script only reads:

  driver.identity   which module is loaded (rtw_api)
  monitor.profile   did Kismet's fcsfail request take effect (active.fcsfail_if)
  iface.info        the channel the interface is on right now, against the channel Kismet reports over REST
  counters.read     the receive counters, once per sample: the change of each against the interval and Kismet's
                    packet rate, so a hop shows up as a burst of rx_urb_* or rx_drop_* movement; only the rows
                    the manifest labels kind counter (a gauge's difference is no movement); a module of another
                    API answers unlabeled rows, and the script says once why the moved column stays empty

No write op is called on either side: Kismet owns the channel, the type and the flags of the phy, and a second
writer would race it.

  KISMET_TOKEN=... python kismet_observe.py --ifname wlan0 --samples 10 --interval 1

Exit codes: 0 done, 1 no running Kismet source on the interface, 2 Kismet unreachable or the login refused,
3 the SDK could not read (the module not loaded, the interface gone: its error code is printed).
"""
import argparse
import os
import sys
import time

import rtl8814au
from rtl8814au import Rtl8814auError

from kismet_rest import Kismet, KismetError, field, hopping, source_on


def rx_counters(iface):
    """(labeled, {name: value} of the interface's receive rows of kind counter): gauges and thresholds
    (rx_urb_in_flight, rx_skbq_len, ...) go up and down, so their difference between two samples is no movement.
    Unlabeled (a module of another API) no row carries its kind, so none is known to be a counter."""
    got = iface.counters.read()
    return got['labeled'], dict((c['name'], c['value']) for c in got['counters']
                                if c['name'].startswith('rx_') and c.get('kind') == 'counter')


def main(argv=None, env=None, client=None, out=None, sleep=time.sleep):
    out = out or sys.stdout
    args = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    args.add_argument('--ifname', required=True, help='the interface Kismet captures on')
    args.add_argument('--samples', type=int, default=5)
    args.add_argument('--interval', type=float, default=1.0, help='seconds between samples')
    a = args.parse_args(argv)
    env = os.environ if env is None else env
    client = client or rtl8814au.client()

    def say(text):
        print(text, file=out)

    try:
        rest = Kismet.from_env(env)
        src = source_on(rest.sources(), a.ifname)
    except KismetError as e:
        say('kismet: %s' % e)
        return 2
    if src is None:
        say('kismet: no running Kismet source on %s: nothing to observe' % a.ifname)
        return 1

    try:
        iface = rtl8814au.Interface(a.ifname, client=client)
        module = client.driver.identity()['module']
        say('driver module %s rtw_api %s' % (module['version'], module['rtw_api']))
        say('kismet source %s uuid=%s hopping=%s channel=%r' % (
            field(src, 'name'), field(src, 'uuid'), 'yes' if hopping(src) else 'no', field(src, 'channel')))
        active = rtl8814au.Monitor(a.ifname, client=client).profile()['active']
        say('sdk monitor.profile fcsfail_if=%s fcsfail_vif=%s' % (active['fcsfail_if'], active['fcsfail_vif']))

        info = iface.info()
        say('sdk %s iftype=%s freq=%s width=%s' % (a.ifname, info['iftype'], info['freq'], info['width']))
        labeled, previous = rx_counters(iface)
        if not labeled:
            say('sdk counters.read is unlabeled (the module\'s rtw_api %s is not this SDK\'s catalog): no row is '
                'known to be a counter, so the moved column stays empty' % module['rtw_api'])
        packets = field(src, 'num_packets', 0)
        seen = set([info['freq']])
        for n in range(1, a.samples + 1):
            sleep(a.interval)
            src = source_on(rest.sources(), a.ifname) or src
            info = iface.info()
            seen.add(info['freq'])
            now = rx_counters(iface)[1]
            moved = ' '.join('%s %+d' % (k, now[k] - previous.get(k, 0)) for k in sorted(now))
            rate = (field(src, 'num_packets', 0) - packets) / a.interval
            packets = field(src, 'num_packets', 0)
            say('sample %d: sdk %s iftype=%s freq=%s width=%s | kismet channel=%r hopping=%s packets/s %.1f | %s' % (
                n, a.ifname, info['iftype'], info['freq'], info['width'], field(src, 'channel'),
                'yes' if hopping(src) else 'no', rate, moved))
            previous = now
    except Rtl8814auError as e:
        # the module not loaded, the interface gone: the error, not a traceback
        say('sdk: %s: %s' % (e.code, e))
        return 3
    except KismetError as e:
        # Kismet stopped (or refused) while it was being sampled
        say('kismet: %s' % e)
        return 2
    say('%d distinct frequencies over %d samples' % (len(seen), a.samples))
    return 0


if __name__ == '__main__':
    sys.exit(main())
