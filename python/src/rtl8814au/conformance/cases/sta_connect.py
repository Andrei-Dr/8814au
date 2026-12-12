# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""sta.connect: refusals before anything is sent, a dry run that redacts the passphrase and changes nothing.

The cases that reach the daemon need a wpa_supplicant on the interface (/run/wpa_supplicant); without it they report
skip with the reason. No passphrase here is real: the dry run's is made up, and it must not appear in the answer.
"""
import json
import os

from .sta_status import need_supplicant

OP = 'sta.connect'
MADE_UP = 'conformance made-up passphrase'


def case_an_open_network_with_a_passphrase_is_refused_before_anything_is_sent(ctx):
    ctx.need_admin()
    env = ctx.error(OP, {'ifname': ctx.need_iface(), 'ssid': 'rtl8814au-conformance', 'security': 'open',
                         'passphrase': MADE_UP}, 'invalid_argument', allow=['disruptive'])
    ctx.expect(MADE_UP not in json.dumps(env), 'the refusal shows the passphrase')


def case_a_short_wpa2_passphrase_is_refused_without_its_value(ctx):
    ctx.need_admin()
    env = ctx.error(OP, {'ifname': ctx.need_iface(), 'ssid': 'rtl8814au-conformance', 'security': 'wpa2-psk',
                         'passphrase': 'zq7made'}, 'invalid_argument', allow=['disruptive'])
    ctx.expect('zq7made' not in json.dumps(env), 'the refusal shows the passphrase')


def case_a_dry_run_redacts_the_passphrase_and_changes_nothing(ctx):
    ctx.need_admin()
    ifname, before = need_supplicant(ctx)
    env = ctx.ok(OP, {'ifname': ifname, 'ssid': 'rtl8814au-conformance', 'security': 'wpa2-psk',
                      'passphrase': MADE_UP}, dry_run=True)
    ctx.expect(MADE_UP not in json.dumps(env), 'the dry run shows the passphrase')
    reqs = [x.get('request') for x in env.get('would_send', [])]
    ctx.expect('SET_NETWORK <new> psk "<redacted>"' in reqs, 'would_send names no redacted psk: %s' % reqs)
    after = ctx.result('sta.status', {'ifname': ifname})
    ctx.expect((after['wpa_state'], after['network_id']) == (before['wpa_state'], before['network_id']),
               'a dry run changed the station: %s -> %s' % (before, after))


# the live join runs only on a rig that names a test network here (the passphrase never reaches a row)
ENV_SSID, ENV_SECURITY, ENV_PASSPHRASE = 'RTL8814AU_CONF_SSID', 'RTL8814AU_CONF_SECURITY', 'RTL8814AU_CONF_PASSPHRASE'


def case_join_the_test_network_then_disconnect_leaving_nothing(ctx):
    ctx.need_admin()
    ssid = os.environ.get(ENV_SSID)
    ctx.require(ssid, 'no test network: set %s, %s (default wpa2-psk) and %s' % (ENV_SSID, ENV_SECURITY,
                                                                                 ENV_PASSPHRASE))
    ifname, _ = need_supplicant(ctx)
    args = {'ifname': ifname, 'ssid': ssid, 'security': os.environ.get(ENV_SECURITY, 'wpa2-psk')}
    if os.environ.get(ENV_PASSPHRASE):
        args['passphrase'] = os.environ[ENV_PASSPHRASE]
    ctx.defer(lambda: ctx.ok('sta.disconnect', {'ifname': ifname}, allow=['disruptive']))
    r = ctx.ok(OP, args, allow=['disruptive'], timeout_ms=60000)['result']
    ctx.expect((r['wpa_state'], r['ssid'], r['ours']) == ('COMPLETED', ssid, True),
               'joined, yet the station reads wpa_state %s, the test network %s, ours %s'
               % (r['wpa_state'], 'yes' if r['ssid'] == ssid else 'no', r['ours']))
    out = ctx.ok('sta.disconnect', {'ifname': ifname}, allow=['disruptive'])['result']
    ctx.expect(out['wpa_state'] != 'COMPLETED' and not out['ours'], 'still connected after sta.disconnect: %s' % out)


def case_missing_interface(ctx):
    ctx.need_admin()
    ctx.error(OP, {'ifname': 'nosuchif99', 'ssid': 'rtl8814au-conformance', 'security': 'open'}, 'not_found',
              allow=['disruptive'])
