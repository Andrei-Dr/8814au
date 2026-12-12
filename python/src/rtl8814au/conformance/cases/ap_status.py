# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""ap.status: hostapd's view of the interface agrees with the kernel's; no daemon is a skip, not a pass.

The live run needs a hostapd on the interface with its control interface in /run/hostapd (the SDK never starts
one); without it every case that reads the daemon reports skip with the reason.
"""
from ..kernel import net_iface

OP = 'ap.status'


def need_hostapd(ctx):
    """ap.status of the interface, or skip (not run) when no hostapd answers on its control socket."""
    ifname = ctx.need_iface()
    env = ctx.call(OP, {'ifname': ifname})
    err = env.get('error') or {}
    ctx.require(err.get('code') not in ('unavailable', 'permission'),
                'no hostapd this process may reach on %s (%s): the case needs one running' % (ifname, err.get('code')))
    if env.get('ok') is not True:
        ctx.ok(OP, {'ifname': ifname})  # fails with the envelope
    return ifname, env['result']


def case_a_running_ap_names_its_bss_on_the_interfaces_address(ctx):
    ifname, r = need_hostapd(ctx)
    ctx.require(r['state'] == 'ENABLED', 'hostapd is not running its BSS (%s)' % r['state'])
    i = net_iface(ctx, ifname)
    ctx.expect(r['freq'] and r['ssid'] is not None, 'an enabled AP without its channel or SSID: %s' % r)
    ctx.expect((r['bssid'] or '').lower() == (i['address'] or '').lower(),
               'bssid %s is not the address of %s (%s)' % (r['bssid'], ifname, i['address']))


def case_each_client_is_listed_once(ctx):
    _, r = need_hostapd(ctx)
    macs = [c['mac'] for c in r['clients']]
    ctx.expect(len(macs) == len(set(macs)), 'a client listed twice: %s' % macs)


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')


def case_a_directory_without_a_daemon_is_unavailable(ctx):
    ctx.error(OP, {'ifname': ctx.need_iface(), 'ctrl_dir': '/nonexistent/rtl8814au-ctrl'}, 'unavailable')
