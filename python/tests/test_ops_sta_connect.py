# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""sta.connect: a network added to wpa_supplicant, selected, and its outcome read from the daemon's events; the
passphrase (x-secret) never echoed on any surface; a failed attempt leaves no network behind."""
import io
import json
import types

import fake
import wpamodel
from rtl8814au import _schema, cli, export, meta, ops
from rtl8814au.conformance.check import Ctx, Fail
from rtl8814au.manifest import load
from wpadaemon import Daemon

M = load()
PASS = wpamodel.PASSPHRASE
WRONG = 'zq7 wrong made-up pass'
OP = 'sta.connect'


def run(args, w=None, allow=('disruptive',), **kw):
    w = w if w is not None else fake.world()
    t = fake.FakeTransport(w)
    env = ops.Caller(M, ops.REGISTRY, t).call(OP, dict(args), allow=list(allow), **kw)
    return env, t, w['daemons'].get(wpamodel.SUPPLICANT_SOCKET)


def psk(ssid=wpamodel.NETWORK, passphrase=PASS, **kw):
    return dict({'ifname': 'wlan0', 'ssid': ssid, 'security': 'wpa2-psk', 'passphrase': passphrase}, **kw)


def secretless(env, *secrets):
    text = json.dumps(env)
    for s in (PASS, WRONG) + secrets:
        assert s not in text, (s, text)


def test_a_wpa2_network_is_added_marked_selected_and_connected():
    env, t, d = run(psk())
    assert env['ok'] is True, env
    r = env['result']
    assert _schema.validate(r, M.methods[OP]['result']['schema'], M.schemas) == []
    assert (r['wpa_state'], r['ssid'], r['bssid'], r['ours'], r['key_mgmt']) == (
        'COMPLETED', wpamodel.NETWORK, '02:00:00:00:00:a1', True, 'WPA2-PSK')
    assert env['changed'] is True
    assert env['previous'] == {'wpa_state': 'DISCONNECTED', 'ssid': None, 'bssid': None, 'network_id': None,
                               'ours': False, 'enabled_networks': []}
    hexssid = wpamodel.NETWORK.encode().hex()
    writes = [c for c in t.ctrl_sent if c.split(' ')[0] in ('ADD_NETWORK', 'SET_NETWORK', 'SELECT_NETWORK',
                                                             'REMOVE_NETWORK')]
    assert writes == ['ADD_NETWORK', 'SET_NETWORK 0 ssid %s' % hexssid, 'SET_NETWORK 0 key_mgmt WPA-PSK',
                      'SET_NETWORK 0 psk "%s"' % PASS, 'SET_NETWORK 0 ieee80211w 1',
                      'SET_NETWORK 0 id_str "rtl8814au"', 'SELECT_NETWORK 0']
    assert t.ctrl_sent.index('ATTACH') < t.ctrl_sent.index('SELECT_NETWORK 0')
    assert 'SAVE_CONFIG' not in t.ctrl_sent
    secretless(env)


def test_sae_sets_its_password_and_requires_management_frame_protection():
    env, t, _ = run(psk(ssid='example-sae', security='sae'))
    assert env['ok'] is True, env
    assert 'SET_NETWORK 0 key_mgmt SAE' in t.ctrl_sent and 'SET_NETWORK 0 ieee80211w 2' in t.ctrl_sent
    assert 'SET_NETWORK 0 sae_password P"%s"' % PASS in t.ctrl_sent
    secretless(env)


def test_transition_mode_offers_both_and_an_open_network_takes_no_passphrase():
    env, t, _ = run(psk(security='wpa2-psk+sae'))
    assert env['ok'] is True, env
    assert 'SET_NETWORK 0 key_mgmt WPA-PSK SAE' in t.ctrl_sent and 'SET_NETWORK 0 ieee80211w 1' in t.ctrl_sent
    env, t, _ = run({'ifname': 'wlan0', 'ssid': 'example-open', 'security': 'open'})
    assert env['ok'] is True, env
    assert 'SET_NETWORK 0 key_mgmt NONE' in t.ctrl_sent
    assert not [c for c in t.ctrl_sent if ' psk ' in c or 'sae_password' in c or 'ieee80211w' in c]


def test_bssid_and_freq_pin_the_bss():
    env, t, _ = run(psk(bssid='02:00:00:00:00:A1', freq=2437))
    assert env['ok'] is True, env
    for c in ('SET_NETWORK 0 bssid 02:00:00:00:00:a1', 'SET_NETWORK 0 scan_freq 2437',
              'SET_NETWORK 0 freq_list 2437'):
        assert c in t.ctrl_sent, t.ctrl_sent


def test_a_wrong_passphrase_is_invalid_argument_and_the_network_is_removed():
    env, t, d = run(psk(passphrase=WRONG))
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    tr = env['error']['transport']
    assert tr['kind'] == 'wpa_ctrl' and tr['reason'] == 'wrong_key' and tr['removed'] is True
    assert 'CTRL-EVENT-SSID-TEMP-DISABLED' in tr['event']
    assert 'REMOVE_NETWORK 0' in t.ctrl_sent and t.ctrl_sent[-1] == 'DETACH'
    assert d.networks == {}
    secretless(env)


def test_a_network_not_in_range_is_not_found_and_removed():
    env, t, d = run(psk(ssid='example-absent'))
    assert env['error']['code'] == 'not_found', env
    assert env['error']['transport']['reason'] == 'network_not_found'
    assert d.networks == {} and 'REMOVE_NETWORK 0' in t.ctrl_sent
    secretless(env)


def test_an_association_reject_names_its_status_code_and_the_network_is_removed():
    env, t, d = run(psk(ssid='example-full'))
    assert env['error']['code'] == 'kernel', env
    tr = env['error']['transport']
    assert tr['reason'] == 'assoc_rejected' and tr['status_code'] == 17
    assert d.networks == {}
    secretless(env)


def test_no_outcome_before_the_deadline_is_timeout_and_the_network_is_still_removed():
    env, t, d = run(psk(ssid='example-quiet'), timeout_ms=200)
    assert env['error']['code'] == 'timeout' and env['error']['retryable'] is True, env
    assert env['error']['transport']['reason'] == 'no_outcome'
    assert d.networks == {} and 'REMOVE_NETWORK 0' in t.ctrl_sent
    secretless(env)


def test_a_daemon_that_stops_answering_mid_configuration_never_shows_the_passphrase():
    w = fake.world()
    d = w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    orig = d.handle
    d.handle = lambda cmd: None if ' psk ' in cmd else orig(cmd)
    env, t, _ = run(psk(), w, timeout_ms=300)
    assert env['error']['code'] == 'timeout', env
    assert env['error']['transport']['request'] == 'SET_NETWORK 0 psk "<redacted>"'
    assert d.networks == {}  # removed all the same
    secretless(env)


def test_any_printable_passphrase_is_sent_as_given_and_never_shown():
    for p in ('zq{7}made-up', 'zq{word}made-up', 'a{id}b-made-up', 'zq}7made-up', 'zq"7" made-up', 'zq%s%dmade-up'):
        aps = dict(wpamodel.APS)
        aps[wpamodel.NETWORK] = dict(aps[wpamodel.NETWORK], passphrase=p)
        w = fake.world()
        w['daemons'][wpamodel.SUPPLICANT_SOCKET] = wpamodel.Supplicant(aps=aps)
        env, t, d = run(psk(passphrase=p), w)
        assert env['ok'] is True, (p, env)
        assert 'SET_NETWORK 0 psk "%s"' % p in t.ctrl_sent
        secretless(env, p)
        # refused by the network: still never shown, and nothing left behind
        env, t, d = run(psk(passphrase=p))
        assert env['error']['code'] == 'invalid_argument', (p, env)
        assert d.networks == {}
        secretless(env, p)


def test_an_unexpected_failure_after_the_network_was_added_still_removes_it(monkeypatch):
    from rtl8814au import op_ctrl

    def boom(*a):
        raise RuntimeError('a bug')
    monkeypatch.setattr(op_ctrl, '_outcome', boom)
    env, t, d = run(psk())
    assert env['ok'] is False and env['error']['code'] == 'kernel', env
    assert d.networks == {} and 'REMOVE_NETWORK 0' in t.ctrl_sent
    secretless(env)


def test_the_cli_never_echoes_a_secret_given_with_an_equals_sign():
    for argv in ([OP, '--ifname', 'wlan0', '--passphrase=' + PASS], [OP, '--args=' + json.dumps(psk())],
                 [OP, '--passphrase-env=X_NOPE'], [OP, '--ifname', 'wlan0', 'passphrase=' + PASS],
                 [OP, '-passphrase=' + PASS], [OP, '--ifname', 'wlan0', PASS], [OP, '--passphrase-env', PASS],
                 [OP, '--passphrase-env=' + PASS]):
        out = io.StringIO()
        rc = cli.main(argv, caller=caller(), stdout=out)
        assert rc == 2 and PASS not in out.getvalue(), out.getvalue()


def test_a_dry_run_shows_the_commands_with_the_passphrase_redacted_and_sends_none():
    env, t, d = run(psk(), allow=(), dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True and env['result'] is None, env
    reqs = [x['request'] for x in env['would_send']]
    assert reqs[0] == 'ADD_NETWORK' and reqs[-1] == 'SELECT_NETWORK <new>'
    assert 'SET_NETWORK <new> psk "<redacted>"' in reqs
    assert all(x['kind'] == 'wpa_ctrl' and x['socket'] == wpamodel.SUPPLICANT_SOCKET for x in env['would_send'])
    assert not [c for c in t.ctrl_sent if c.split(' ')[0] in ('ADD_NETWORK', 'SET_NETWORK', 'SELECT_NETWORK')]
    assert d.networks == {}
    secretless(env)


def test_already_connected_to_the_network_changes_nothing():
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = wpamodel.Supplicant(connected={
        'ssid': wpamodel.NETWORK, 'key_mgmt': 'WPA-PSK', 'psk': PASS})
    env, t, _ = run(psk(), w)
    assert env['ok'] is True and env['changed'] is False, env
    assert not [c for c in t.ctrl_sent if c.split(' ')[0] in ('ADD_NETWORK', 'SET_NETWORK', 'SELECT_NETWORK')]
    assert any('passphrase' in x for x in env['warnings'])


def test_a_new_connection_removes_only_the_earlier_networks_of_the_sdk():
    w = fake.world()
    d = wpamodel.Supplicant(connected={'ssid': 'example-open', 'key_mgmt': 'NONE'})  # the user's own network
    old = d._add()
    d.networks[old].update(ssid='example-sae', key_mgmt='SAE', id_str='rtl8814au')
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    env, t, _ = run(psk(), w)
    assert env['ok'] is True, env
    assert 'REMOVE_NETWORK %d' % old in t.ctrl_sent and 'REMOVE_NETWORK 0' not in t.ctrl_sent
    assert sorted(d.networks) == [0, 2] and d.networks[2]['id_str'] == 'rtl8814au'


def test_arguments_the_security_does_not_take_are_refused_before_anything_is_sent():
    cases = [({'ifname': 'wlan0', 'ssid': 'example-open', 'security': 'open', 'passphrase': PASS}, 'passphrase'),
             ({'ifname': 'wlan0', 'ssid': wpamodel.NETWORK, 'security': 'wpa2-psk'}, 'passphrase'),
             (psk(passphrase='zq7made'), '8 to 63'),
             (psk(ssid='x' * 33), '32 bytes'),
             (psk(ssid=''), 'ssid')]
    for args, words in cases:
        env, t, _ = run(args)
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (args, env)
        assert words in env['error']['message'], (words, env['error']['message'])
        assert t.ctrl_sent == [] or t.ctrl_sent == ['STATUS'], t.ctrl_sent
        secretless(env, 'zq7made')


def test_the_psk_bounds_are_measured_in_bytes_as_the_daemon_measures_them():
    # F-PSK-BYTES: the SDK measured the WPA2 passphrase in Python characters. The daemon counts bytes:
    # wpa_supplicant/config.c wpa_config_parse_psk takes the raw span between the quotes (dup_binstr) and
    # checks its length 8..63 in BYTES, so 40 U+00E9 - 40 characters, 80 UTF-8 bytes - passed the SDK and
    # the daemon answered FAIL, an error naming neither the length nor the field; 4 U+00E9 - 4 characters
    # but 8 bytes, a sound passphrase - the character count refused. The UTF-8 bytes are the measure now.
    for passphrase in ('e' * 7, '\u00e9' * 40, '\u00e9' * 32):      # 7, 80 and 64 bytes (7, 40, 32 chars)
        env, t, _ = run(psk(passphrase=passphrase))
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (len(passphrase), env)
        assert '8 to 63 bytes' in env['error']['message'], env['error']['message']
        secretless(env, passphrase)
        assert t.ctrl_sent in ([], ['STATUS']), t.ctrl_sent
    d = wpamodel.Supplicant(aps=dict(wpamodel.APS, **{wpamodel.NETWORK: dict(wpamodel.APS[wpamodel.NETWORK],
                                                                             passphrase='\u00e9' * 4)}))
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    env, t, _ = run(psk(passphrase='\u00e9' * 4), w)                 # 4 characters, 8 bytes: sound
    assert env['ok'] is True, env


def test_an_sae_password_is_not_a_psk_and_gets_the_daemon_own_bound():
    # F-PSK-BYTES: the daemon stores sae_password with no 8..63 rule at all (wpa_supplicant/config.c:
    # STR_KEY(sae_password) -> wpa_config_parse_string: the bytes between the quotes, no length check;
    # wpa_supplicant/sme.c feeds os_strlen(password) to SAE as it is). Its own bound is the control
    # socket's command limit: wpa_supplicant/ctrl_iface.h CTRL_IFACE_MAX_LEN, 8192 bytes, the size the
    # daemon receives one command into. A 77-byte password - refused for a WPA2 psk - is a sound SAE one.
    long_pw = 'zq7madelong' * 7
    d = wpamodel.Supplicant(aps=dict(wpamodel.APS, **{'example-sae': dict(wpamodel.APS['example-sae'],
                                                                         passphrase=long_pw)}))
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    env, t, _ = run({'ifname': 'wlan0', 'ssid': 'example-sae', 'security': 'sae', 'passphrase': long_pw}, w)
    assert env['ok'] is True, env
    secretless(env, long_pw)
    env, t, _ = run({'ifname': 'wlan0', 'ssid': 'example-sae', 'security': 'sae', 'passphrase': '\u00e9' * 5000})
    # 5000 characters the schema's guard passes - 10000 bytes it does not: the daemon's bound is bytes
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert '8192' in env['error']['message']
    assert t.ctrl_sent in ([], ['STATUS']), t.ctrl_sent


def test_an_sae_password_is_refused_when_the_command_it_makes_will_not_fit_the_daemon():
    # the daemon's bound measures the whole command it receives, not the passphrase: the line that goes
    # out is 'SET_NETWORK <id> sae_password P"..."' - 30 bytes of prefix and wrapper around the encoded
    # bytes (plus the id's digits), and p_quote doubles every " and \ and spends six bytes per control
    # byte. A 4100-quote passphrase is 4100 bytes, inside the bound of the previous check, but its
    # command is 8230 bytes: the daemon receives one command into CTRL_IFACE_MAX_LEN + 1 and drops a
    # longer one unread, with no reply at all (wpa_supplicant/ctrl_iface_unix.c) - a timeout that
    # names nothing. The op must measure the command it builds.
    pw = '"' * 4100
    env, t, d = run({'ifname': 'wlan0', 'ssid': 'example-sae', 'security': 'sae', 'passphrase': pw})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert '8192' in env['error']['message'], env['error']['message']
    assert not [c for c in t.ctrl_sent if 'sae_password' in c], t.ctrl_sent
    assert d.networks == {}                                   # the network added for it is gone again
    assert env['error']['transport']['removed'] is True, env['error']['transport']
    secretless(env, pw)


def test_the_sae_bound_is_measured_on_the_command_the_daemon_would_read():
    # 'SET_NETWORK 0 sae_password P"<body>"' is 30 bytes around the body: 8162 plain bytes fill the
    # daemon's 8192 exactly and must pass; one byte more does not fit and is refused like the quote
    # case - the bound is the command's, so the passphrase's own byte count is not it.
    body = 'k' * 8162
    d = wpamodel.Supplicant(aps=dict(wpamodel.APS, **{'example-sae': dict(wpamodel.APS['example-sae'],
                                                                         passphrase=body)}))
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    env, t, _ = run({'ifname': 'wlan0', 'ssid': 'example-sae', 'security': 'sae', 'passphrase': body}, w)
    assert env['ok'] is True, env['error']
    assert [c for c in t.ctrl_sent if 'sae_password' in c], t.ctrl_sent
    secretless(env, body)
    env, t, _ = run({'ifname': 'wlan0', 'ssid': 'example-sae', 'security': 'sae', 'passphrase': body + 'k'})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert not [c for c in t.ctrl_sent if 'sae_password' in c], t.ctrl_sent


def test_the_sae_password_is_sent_in_the_form_the_daemon_decodes_exactly():
    # F-WPA-QUOTE: the daemon reads sae_password with wpa_config_parse_string (src/utils/common.c): a plain
    # "..." value is the raw span up to the closing quote and nothing else - no escape rule, a backslash
    # stays a backslash, an embedded quote is its own byte - while P"..." runs through printf_decode
    # (\\ \" \n \r \t \e \xHH, every other byte passed through) and a bare value is hex-or-fail. The SDK
    # quoted every secret raw with no encoder, though its own unescape() documents the decoder it mirrors.
    # The sae password goes out as P"..." now, encoded with exactly the escapes that decoder consumes; the
    # psk keeps the raw span (wpa_config_parse_psk has no P form - a P there reaches its hex branch and
    # fails), where no decoding happens and none is needed.
    tricky = 'p\\ass"word\u00e9 12'
    d = wpamodel.Supplicant(aps=dict(wpamodel.APS, **{'example-sae': dict(wpamodel.APS['example-sae'],
                                                                         passphrase=tricky)}))
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    env, t, _ = run({'ifname': 'wlan0', 'ssid': 'example-sae', 'security': 'sae', 'passphrase': tricky}, w)
    sent = [c for c in t.ctrl_sent if 'sae_password' in c]
    assert sent == ['SET_NETWORK 0 sae_password P"p\\\\ass\\"word\u00e9 12"'], sent
    assert env['ok'] is True, env                # the fake decoded exactly these bytes and the AP accepted
    secretless(env, tricky)


def test_the_psk_quoted_span_carries_the_passphrase_as_it_is():
    # the other half of F-WPA-QUOTE: wpa_config_parse_psk copies the span between the first quote and the
    # last with no decoding at all - for a psk the raw quoted form is exact, escapes included: a
    # backslash-quote pair in the passphrase stays two bytes, and a passphrase ending in a quote still
    # closes fine because the span runs to the LAST quote, the one the SDK appended.
    tricky = 'p\\ass"word"'
    d = wpamodel.Supplicant(aps=dict(wpamodel.APS, **{wpamodel.NETWORK: dict(wpamodel.APS[wpamodel.NETWORK],
                                                                             passphrase=tricky)}))
    w = fake.world()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET] = d
    env, t, _ = run(psk(passphrase=tricky), w)
    sent = [c for c in t.ctrl_sent if ' psk ' in c]
    assert sent == ['SET_NETWORK 0 psk "p\\ass"word""'], sent
    assert env['ok'] is True, env
    secretless(env, tricky)


def test_the_model_fails_the_forms_the_daemon_fails():
    # the fake supplicant parses as the daemon parses - this is the test-teeth half of F-WPA-QUOTE: a bare
    # sae_password value is hex-or-FAIL (wpa_config_parse_string's last branch), P"..." needs its closing
    # quote as the value's last character, a seven-byte psk fails the length rule, a tab in a psk fails
    # has_ctrl_char, and a P"..." value must decode to exactly the bytes printf_decode would give.
    d = wpamodel.Supplicant()
    nid = int(d.handle('ADD_NETWORK'))
    assert d.handle('SET_NETWORK %d sae_password "seventeen"' % nid) == 'OK\n'   # raw span: any bytes
    assert d.handle('SET_NETWORK %d sae_password not-hex!' % nid) == 'FAIL\n'
    assert d.handle('SET_NETWORK %d sae_password P"no-close' % nid) == 'FAIL\n'
    assert d.handle('SET_NETWORK %d psk "short"' % nid) == 'FAIL\n'
    assert d.handle('SET_NETWORK %d psk "tab\there"' % nid) == 'FAIL\n'
    assert d.handle('SET_NETWORK %d sae_password P"a\\"\\x41"' % nid) == 'OK\n'
    assert d.networks[nid]['sae_password'] == 'a"A'   # \\" is a quote, \\x41 is A: printf_decode's own rules


def test_the_model_decoder_ends_a_value_at_a_nul_and_only_at_a_lowercase_x():
    # src/utils/common.c printf_decode, read in full (v2.10 and current): its data is NUL-terminated,
    # so the first decoded NUL byte ends the value every consumer of it reads - and its hex escape is
    # the lowercase 'x' only, so \X is no escape at all: the backslash is dropped and X, then the
    # digits, are copied as bare bytes. The model decoded past the \x00 (and past the \0) and read
    # \X41 as a hex byte.
    d = wpamodel.Supplicant()
    nid = int(d.handle('ADD_NETWORK'))
    assert d.handle('SET_NETWORK %d sae_password P"a\\x00b"' % nid) == 'OK\n'
    assert d.networks[nid]['sae_password'] == 'a'         # the decoded NUL ends the stored value
    assert d.handle('SET_NETWORK %d sae_password P"a\\0b"' % nid) == 'OK\n'
    assert d.networks[nid]['sae_password'] == 'a'         # the octal NUL ends it the same way
    assert d.handle('SET_NETWORK %d sae_password P"a\\X41"' % nid) == 'OK\n'
    assert d.networks[nid]['sae_password'] == 'aX41'      # \X is no escape: X and 41 are copied
    assert d.handle('SET_NETWORK %d sae_password P"a\\x4"' % nid) == 'OK\n'
    assert d.networks[nid]['sae_password'] == 'a\x04'     # the one-hex-digit fallback stays (hex2num)
    assert d.handle('SET_NETWORK %d sae_password P"a\\xq"' % nid) == 'OK\n'
    assert d.networks[nid]['sae_password'] == 'aq'        # \x with no hex digit: consumed, q copied


def test_no_daemon_is_unavailable_and_nothing_is_sent():
    w = fake.world()
    del w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    env, t, _ = run(psk(), w)
    assert env['error']['code'] == 'unavailable' and t.ctrl_sent == []
    secretless(env)


def test_it_runs_only_when_disruptive_is_allowed():
    env, t, _ = run(psk(), allow=())
    assert env['error']['code'] == 'invalid_argument' and t.ctrl_sent == []
    secretless(env)


# the other surfaces: the MCP server's tools, the CLI, the conformance rows

def caller(w=None):
    return ops.Caller(M, ops.REGISTRY, fake.FakeTransport(w if w is not None else fake.world()))


def test_the_tool_export_marks_the_passphrase_write_only():
    for fmt in export.FORMATS:
        tool = [t for t in export.tools(M, fmt) if export.tool_name(OP) in json.dumps(t)][0]
        assert '"writeOnly": true' in json.dumps(tool)


def test_mcp_tool_calls_never_show_the_passphrase():
    c = caller()
    tool = export.tool_name(OP)
    for args in (psk(), psk(passphrase=WRONG), psk(passphrase='zq7made'), dict(psk(), dry_run=True)):
        a = dict(args, allow=['disruptive'])
        secretless(export.dispatch(tool, a, c), 'zq7made')
        secretless(meta.Meta(caller()).call(meta.DO, {'op': OP, 'args': a}), 'zq7made')


def test_the_cli_takes_the_passphrase_from_the_environment_only(monkeypatch):
    monkeypatch.setenv('X_TEST_PASS', PASS)
    out = io.StringIO()
    rc = cli.main([OP, '--ifname', 'wlan0', '--ssid', wpamodel.NETWORK, '--security', 'wpa2-psk',
                   '--passphrase-env', 'X_TEST_PASS', '--allow', 'disruptive'], caller=caller(), stdout=out)
    assert rc == 0, out.getvalue()
    out2 = io.StringIO()
    rc2 = cli.main([OP, '--ifname', 'wlan0', '--ssid', wpamodel.NETWORK, '--security', 'wpa2-psk',
                    '--passphrase', PASS], caller=caller(), stdout=out2)
    assert rc2 == 2
    for text in (out.getvalue(), out2.getvalue()):
        assert PASS not in text


def test_a_conformance_row_never_shows_the_passphrase():
    def call(op, args, **kw):
        return {'ok': False, 'op': op, 'error': {'code': 'kernel', 'message': 'x'}}
    fs = types.SimpleNamespace(read=lambda p: None, listdir=lambda p: None, realpath=lambda p: None)
    ctx = Ctx(call, fs, types.SimpleNamespace(ifname='wlan0'), OP)
    for fn in (lambda: ctx.ok(OP, psk()), lambda: ctx.error(OP, psk(), 'timeout')):
        try:
            fn()
        except Fail as e:
            assert PASS not in str(e) and '<redacted>' in str(e), str(e)
        else:
            raise AssertionError('no Fail')


def test_over_a_real_socket_the_client_waits_for_the_connection_event():
    model = wpamodel.Supplicant()
    holder = {}

    def handler(cmd):
        reply = model.handle(cmd)
        while model.pending and holder['d'].monitors:
            holder['d'].event(model.pending.pop(0))
        return reply
    d = holder['d'] = Daemon(handler)

    class Real(fake.FakeTransport):
        def ctrl_open(self, path, missing_hint):
            from rtl8814au import _wpactrl
            self.calls.append(('wpa_ctrl', path))
            return _wpactrl.Conn(d.path, missing_hint)
    try:
        env = ops.Caller(M, ops.REGISTRY, Real(fake.world())).call(OP, psk(), allow=['disruptive'], timeout_ms=3000)
    finally:
        d.close()
    assert env['ok'] is True and env['result']['wpa_state'] == 'COMPLETED', env
    assert d.received[-1] == 'DETACH'
    secretless(env)


def test_the_codes_a_daemon_socket_answers_say_so_in_their_meaning():
    codes = M.catalog['x-error-codes']
    assert 'control socket' in codes['unavailable']['meaning'], codes['unavailable']
    assert 'control socket' in codes['permission']['meaning'], codes['permission']


def _with_own_networks():
    """A daemon with networks of its own: 0 enabled, 1 disabled by its user, 2 enabled; none the SDK's."""
    w = fake.world()
    d = w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    for ssid, disabled in (('example-open', '0'), ('example-sae', '1'), ('example-full', '0')):
        d.networks[d._add()].update(ssid=ssid, disabled=disabled)
    return w


def test_previous_names_the_networks_select_network_leaves_disabled():
    env, t, d = run(psk(), _with_own_networks())
    assert env['ok'] is True, env
    assert env['previous']['enabled_networks'] == [0, 2]
    assert [d.networks[k]['disabled'] for k in (0, 1, 2)] == ['1', '1', '1']
    assert not [c for c in t.ctrl_sent if c.startswith('ENABLE_NETWORK')]
    assert _schema.validate(env['previous'], M.methods[OP]['x-previous'], M.schemas) == []


def test_previous_names_the_enabled_networks_under_dry_run_and_when_already_connected():
    env, t, d = run(psk(), _with_own_networks(), dry_run=True)
    assert env['ok'] is True and env['previous']['enabled_networks'] == [0, 2], env
    w = _with_own_networks()
    run(psk(), w)
    env, t, d = run(psk(), w)
    assert env['ok'] is True and env['changed'] is False, env
    # SELECT_NETWORK left the daemon's own networks disabled; the SDK's own network (3) is never listed
    assert env['previous']['enabled_networks'] == [], env


def test_a_freq_the_adapter_does_not_offer_or_has_disabled_is_refused_before_the_daemon_is_asked():
    for freq, word in ((2484, 'disabled'), (5560, 'disabled'), (2450, 'not a channel')):
        env, t, d = run(psk(freq=freq), fake.synthetic_channels())
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (freq, env)
        assert str(freq) in env['error']['message'] and word in env['error']['message'], env
        assert t.ctrl_sent == [] and d.networks == {}, t.ctrl_sent
        secretless(env)


def test_a_radar_or_no_ir_freq_warns_and_is_not_refused():
    env, t, d = run(psk(freq=5260), fake.synthetic_channels(), dry_run=True)
    assert env['ok'] is True, env
    assert [x for x in env['warnings'] if '5260' in x and 'radar' in x], env['warnings']
    env, t, d = run(psk(freq=2437), fake.synthetic_channels())
    assert env['ok'] is True and not [x for x in env['warnings'] if 'radar' in x], env


def test_the_description_says_select_network_leaves_the_others_disabled_until_enabled_again():
    text = M.methods[OP]['description']
    assert 'previous.enabled_networks' in text and 'ENABLE_NETWORK' in text and 'restart' in text


def _refused_world():
    """_with_own_networks whose daemon's AP refuses the passphrase: the attempt fails after SELECT_NETWORK."""
    w = _with_own_networks()
    d = w['daemons'][wpamodel.SUPPLICANT_SOCKET]
    d.aps[wpamodel.NETWORK] = dict(d.aps[wpamodel.NETWORK], passphrase='zq other made-up pass')
    return w, d


def test_a_failure_after_select_network_enables_again_the_networks_it_found_enabled():
    w, d = _refused_world()
    env, t, _ = run(psk(), w)
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    tr = env['error']['transport']
    assert tr['removed'] is True and tr['restored'] == [0, 2] and 'restore_failed' not in tr, tr
    assert [d.networks[k]['disabled'] for k in (0, 1, 2)] == ['0', '1', '0']  # 1 stays as its user left it
    assert 3 not in d.networks
    enables = [c for c in t.ctrl_sent if c.startswith('ENABLE_NETWORK')]
    assert enables == ['ENABLE_NETWORK 0', 'ENABLE_NETWORK 2']
    assert t.ctrl_sent.index('REMOVE_NETWORK 3') < t.ctrl_sent.index('ENABLE_NETWORK 0')
    secretless(env)


def test_a_re_enable_the_daemon_refuses_is_reported_and_keeps_the_original_error():
    for broken in ('fail', 'silent'):
        w, d = _refused_world()
        getattr(d, broken).add('ENABLE_NETWORK 0')
        env, t, _ = run(psk(), w)
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (broken, env)
        tr = env['error']['transport']
        assert tr['reason'] == 'wrong_key' and tr['restored'] == [2] and tr['restore_failed'] == [0], (broken, tr)
        assert d.networks[2]['disabled'] == '0'
        secretless(env)


def test_an_unexpected_failure_after_select_network_still_enables_the_networks_again(monkeypatch):
    from rtl8814au import op_ctrl

    def boom(*a):
        raise RuntimeError('a bug')
    monkeypatch.setattr(op_ctrl, '_outcome', boom)
    env, t, d = run(psk(), _with_own_networks())
    assert env['ok'] is False and env['error']['code'] == 'kernel', env
    assert [d.networks[k]['disabled'] for k in (0, 1, 2)] == ['0', '1', '0']


def test_a_failure_before_select_network_enables_nothing():
    w = _with_own_networks()
    w['daemons'][wpamodel.SUPPLICANT_SOCKET].fail.add('SET_NETWORK 3 key_mgmt WPA-PSK')
    env, t, d = run(psk(), w)
    assert env['ok'] is False, env
    assert not [c for c in t.ctrl_sent if c.startswith('ENABLE_NETWORK')]
    assert 'restored' not in env['error']['transport']


def test_the_description_says_a_failed_connect_leaves_the_networks_enabled_as_it_found_them():
    text = M.methods[OP]['description']
    assert 'enabled as it found them' in text and 'restored' in text and 'restore_failed' in text


def test_every_control_request_a_restoring_failure_sends_is_in_the_catalog():
    w, d = _refused_world()
    env, t, _ = run(psk(), w)
    wpa = [x for x in M.methods[OP]['x-transport'] if x['kind'] == 'wpa_ctrl'][0]
    assert set(c.split(' ')[0] for c in t.ctrl_sent) - set(wpa['requests']) == set(), t.ctrl_sent
