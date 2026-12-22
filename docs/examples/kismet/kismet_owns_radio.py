# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The SDK owns the radio, Kismet captures.

One program writes the channel of a phy. Kismet hops by default, so before this script writes anything it asks
Kismet's REST whether a source is open on the interface and hopping, and refuses to set a channel when Kismet owns
it. With --lock-kismet it hands the channel over first: Kismet's source is locked to the channel (which stops its
hopping), and from then on the SDK is the only channel writer. Kismet keeps capturing from the interface; capturing
does not control the radio.

Order, so a refusal never leaves a half change:
  1. read: Kismet's sources, iface.info (the interface must already be in monitor mode: Kismet puts it there for
     this driver's name, this script does not change the type)
  2. check: iface.set_channel as a dry run (the adapter's own list of channels and widths decides)
  3. owner check: a running, hopping Kismet source on the interface stops the script (exit 3) unless --lock-kismet
  4. REST: lock the source to the channel, read it back and require hopping to be off
  5. SDK: iface.set_channel, then iface.set_monitor_flags when --flags names some; when the SDK refuses here after
     step 4 locked Kismet, the lock is handed back (with or without --hand-back) and the script exits 4
  6. with --hand-back: let Kismet hop again, only when step 4 locked it in this run (a source that was not hopping
     when the script began stays as it was)

This script never adds a monitor vif: the driver takes one monitor vif per adapter, and iface.add_monitor answers
`busy` when one exists. For this driver's name Kismet makes no vif of its own, so the interface it captures on is
the one this script writes.

  KISMET_TOKEN=... python kismet_owns_radio.py --ifname wlan0 --freq 2412 --flags fcsfail --lock-kismet

Kismet reads a number above 1000 in its channel syntax as a frequency in MHz, so the lock uses the same number the
SDK sets.

Exit codes: 0 done, 2 Kismet unreachable or refused, 3 Kismet owns the channel, 4 the adapter refused (or Kismet
did not stop hopping), 5 the interface is not in monitor mode.
"""
import argparse
import os
import sys
import time

import rtl8814au
from rtl8814au import Rtl8814auError

from kismet_rest import Kismet, KismetError, field, hopping, source_on


def main(argv=None, env=None, client=None, out=None, sleep=time.sleep):
    out = out or sys.stdout
    args = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    args.add_argument('--ifname', required=True)
    args.add_argument('--freq', type=int, required=True, help='MHz, one this adapter lists (adapter.capabilities)')
    args.add_argument('--width', default='20', help='MHz, or a width word iface.info reports')
    args.add_argument('--flags', nargs='*', default=[], help='monitor flags to set, e.g. fcsfail')
    args.add_argument('--lock-kismet', action='store_true', help='lock Kismet\'s source to the channel first')
    args.add_argument('--hand-back', action='store_true', help='let Kismet hop again when done')
    a = args.parse_args(argv)
    env = os.environ if env is None else env
    client = client or rtl8814au.client()
    width = int(a.width) if a.width.isdigit() else a.width

    def say(text):
        print(text, file=out)

    iface = rtl8814au.Interface(a.ifname, client=client)
    try:
        rest = Kismet.from_env(env)
        src = source_on(rest.sources(), a.ifname)
    except KismetError as e:
        say('kismet: %s' % e)
        return 2
    if src is None:
        say('kismet: no running Kismet source on %s: the SDK owns it' % a.ifname)

    try:
        info = iface.info()
        if info['iftype'] != 'monitor':
            say('sdk %s iftype=%s: not in monitor mode; Kismet puts it there, this script does not change the type'
                % (a.ifname, info['iftype']))
            return 5
        iface.set_channel(a.freq, width=width, dry_run=True)
    except Rtl8814auError as e:
        say('sdk refused: %s: %s' % (e.code, e))
        return 4

    locked = False  # whether this run locked Kismet's source: only then is it this run's to hand back
    if src is not None and hopping(src):
        if not a.lock_kismet:
            say('Kismet owns the channel of %s: its source %s is hopping. Nothing was written. Lock it with '
                '--lock-kismet, or stop Kismet\'s hopping yourself.' % (a.ifname, field(src, 'name')))
            return 3
        try:
            rest.lock_channel(field(src, 'uuid'), a.freq)
            src = source_on(rest.sources(), a.ifname)
        except KismetError as e:
            say('kismet: %s: the radio was not touched' % e)
            return 2
        if src is None or hopping(src):
            say('kismet is still hopping after the lock: the radio was not touched')
            return 4
        locked = True
        say('kismet locked %s at %s hopping=no' % (field(src, 'name'), a.freq))

    try:
        r = iface.set_channel(a.freq, width=width)
        say('sdk set_channel freq=%d width=%s changed=%s' % (a.freq, a.width, r.changed))
        if a.flags:
            r = iface.set_monitor_flags(a.flags)
            say('sdk set_monitor_flags %s changed=%s' % (' '.join(a.flags), r.changed))
    except Rtl8814auError as e:
        say('sdk refused: %s: %s' % (e.code, e))
        if locked:
            # the lock was taken for this write: hand it back, with or without --hand-back, so the refusal does not
            # leave Kismet's source locked
            try:
                rest.hop(field(src, 'uuid'))
                say('kismet hopping again on %s (the lock this run took is handed back)' % field(src, 'name'))
            except KismetError as k:
                say('kismet: %s: its source stays locked at %s' % (k, a.freq))
        return 4

    if a.hand_back and src is not None and not locked:
        # its source was not hopping when this run began: someone else stopped it, and it stays as it was
        say('kismet: %s not handed back: this run did not lock it' % field(src, 'name'))
    elif a.hand_back and locked:
        try:
            rest.hop(field(src, 'uuid'))
        except KismetError as e:
            say('kismet: %s' % e)
            return 2
        say('kismet hopping again on %s' % field(src, 'name'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
