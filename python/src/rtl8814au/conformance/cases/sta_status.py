# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""sta.status: wpa_supplicant's view of the interface agrees with the kernel's; no daemon is a skip, not a pass.

The live run needs a wpa_supplicant on the interface with its control interface in /run/wpa_supplicant (the SDK
never starts one); without it every case that reads the daemon reports skip with the reason.
"""
from ..kernel import net_iface

OP = 'sta.status'


def need_supplicant(ctx):
    """sta.status of the interface, or skip (not run) when no wpa_supplicant answers on its control socket."""
    ifname = ctx.need_iface()
    env = ctx.call(OP, {'ifname': ifname})
    err = env.get('error') or {}
    ctx.require(err.get('code') not in ('unavailable', 'permission'),
                'no wpa_supplicant this process may reach on %s (%s): the case needs one running' % (ifname,
                                                                                                    err.get('code')))
    if env.get('ok') is not True:
        ctx.ok(OP, {'ifname': ifname})  # fails with the envelope
    return ifname, env['result']


def case_the_state_is_a_word_and_a_connection_names_its_bss(ctx):
    _, r = need_supplicant(ctx)
    ctx.expect(r['wpa_state'].isupper(), 'wpa_state %r is not a state word' % r['wpa_state'])
    if r['wpa_state'] == 'COMPLETED':
        ctx.expect(r['bssid'] and r['freq'] and r['ssid'] is not None,
                   'a completed connection without its BSS: %s' % r)


def case_a_connected_station_is_up_on_the_interface(ctx):
    ifname, r = need_supplicant(ctx)
    ctx.require(r['wpa_state'] == 'COMPLETED', 'the station is not connected (%s)' % r['wpa_state'])
    i = net_iface(ctx, ifname)
    ctx.expect(i['up'], '%s is connected (wpa_supplicant) while its link is down (sysfs)' % ifname)


def case_missing_interface(ctx):
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found')


def case_a_directory_without_a_daemon_is_unavailable(ctx):
    ctx.error(OP, {'ifname': ctx.need_iface(), 'ctrl_dir': '/nonexistent/rtl8814au-ctrl'}, 'unavailable')
