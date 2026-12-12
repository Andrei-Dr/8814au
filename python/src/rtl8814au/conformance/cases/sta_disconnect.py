# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""sta.disconnect: a dry run changes nothing; a disconnect leaves no network of the SDK behind.

The cases that reach the daemon need a wpa_supplicant on the interface (/run/wpa_supplicant); without it they report
skip with the reason. The live join (sta_connect's join case) runs only with a test network named in the
environment, and disconnects through this op.
"""
from .sta_status import need_supplicant

OP = 'sta.disconnect'


def case_a_dry_run_changes_nothing(ctx):
    ctx.need_admin()
    ifname, before = need_supplicant(ctx)
    ctx.ok(OP, {'ifname': ifname}, dry_run=True)
    after = ctx.result('sta.status', {'ifname': ifname})
    ctx.expect((after['wpa_state'], after['network_id']) == (before['wpa_state'], before['network_id']),
               'a dry run changed the station: %s -> %s' % (before, after))


def case_missing_interface(ctx):
    ctx.need_admin()
    ctx.error(OP, {'ifname': 'nosuchif99'}, 'not_found', allow=['disruptive'])
