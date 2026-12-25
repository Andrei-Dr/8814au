# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""docs/examples/kismet: each example runs against a fake Kismet (a REST server on 127.0.0.1, an ephemeral port)
and the SDK's fake transport. The tests assert the REST calls the example made (paths, methods, bodies), the owner
check, and that no example starts a process."""
import ast
import importlib.util
import io
import json
import os
import sys
import threading
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest

import fake
import rtl8814au
from rtl8814au import ops
from rtl8814au.manifest import load

M = load()
EXAMPLES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'docs', 'examples', 'kismet')
TOKEN = 'test-token'
UUID = '11111111-2222-4333-8444-555555555555'
SHB = bytes.fromhex('0a0d0d0a')  # the pcapng section header block's type


def load_example(name):
    path = os.path.join(EXAMPLES, name + '.py')
    if EXAMPLES not in sys.path:
        sys.path.insert(0, EXAMPLES)
    spec = importlib.util.spec_from_file_location('kismet_example_' + name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def source(**kw):
    s = {'kismet.datasource.uuid': UUID, 'kismet.datasource.name': 'wlan0', 'kismet.datasource.interface': 'wlan0',
         'kismet.datasource.capture_interface': 'wlan0', 'kismet.datasource.running': 1,
         'kismet.datasource.paused': 0, 'kismet.datasource.hopping': 1, 'kismet.datasource.channel': '',
         'kismet.datasource.hop_rate': 5.0, 'kismet.datasource.hop_channels': ['2412', '2437', '2462'],
         'kismet.datasource.num_packets': 0}
    s.update(dict(('kismet.datasource.' + k, v) for k, v in kw.items()))
    return s


class FakeKismet(object):
    """The part of Kismet's REST the examples use, with its auth (cookie token or Basic) and its two body encodings.
    Every request is recorded: (method, path, content type, body, cookie, authorization)."""

    def __init__(self, sources, step=100):
        self.sources = sources
        self.step = step
        self.requests = []
        self.refuse_writes = False
        self.source_reads = None  # a number: Kismet stops after serving that many source lists (503 from then on)
        outer = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def _reply(self, status, body=b'', ctype='application/json'):
                self.send_response(status)
                self.send_header('Content-Type', ctype)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def _handle(self, method):
                n = int(self.headers.get('Content-Length') or 0)
                body = self.rfile.read(n).decode() if n else ''
                outer.requests.append({'method': method, 'path': self.path, 'ctype': self.headers.get('Content-Type'),
                                       'body': body, 'cookie': self.headers.get('Cookie'),
                                       'auth': self.headers.get('Authorization')})
                if self.headers.get('Cookie') != 'KISMET=' + TOKEN:
                    return self._reply(401, b'login required')
                outer.route(self, method, self.path.split('?')[0], body)

            def do_GET(self):
                self._handle('GET')

            def do_POST(self):
                self._handle('POST')

        self.httpd = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        self.url = 'http://127.0.0.1:%d' % self.httpd.server_address[1]
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)

    def route(self, h, method, path, body):
        if method == 'GET' and path in ('/datasource/all_sources', '/datasource/all_sources.json'):
            if self.source_reads is not None:
                if self.source_reads <= 0:
                    return h._reply(503, b'kismet is shutting down')
                self.source_reads -= 1
            for s in self.sources:
                if s['kismet.datasource.running']:
                    s['kismet.datasource.num_packets'] += self.step
            return h._reply(200, json.dumps(self.sources).encode())
        if method == 'GET' and path.startswith('/datasource/pcap/by-uuid/') and path.endswith('/packets.pcapng'):
            return h._reply(200, SHB + b'\x1c\x00\x00\x00' + bytes(20), 'application/vnd.tcpdump.pcapng')
        parts = path.split('/')
        if method == 'POST' and len(parts) == 5 and parts[:3] == ['', 'datasource', 'by-uuid'] \
                and parts[4].endswith('.cmd'):
            found = [s for s in self.sources if s['kismet.datasource.uuid'] == parts[3]]
            if not found or self.refuse_writes:
                return h._reply(500, b'no such datasource')
            args = outer_json(h.headers.get('Content-Type'), body)
            s = found[0]
            if parts[4] == 'set_channel.cmd' and 'channel' in args:
                s['kismet.datasource.channel'] = args['channel']
                s['kismet.datasource.hopping'] = 0
                return h._reply(200, json.dumps(s).encode())
            if parts[4] == 'set_channel.cmd' and 'channels' in args:
                s['kismet.datasource.hop_channels'] = args['channels']
                s['kismet.datasource.hop_rate'] = args.get('rate', s['kismet.datasource.hop_rate'])
                s['kismet.datasource.hopping'] = 1
                return h._reply(200, json.dumps(s).encode())
            if parts[4] == 'set_hop.cmd':
                s['kismet.datasource.hopping'] = 1
                return h._reply(200, json.dumps(s).encode())
        h._reply(404, b'no such route')

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *a):
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join(5)

    def writes(self):
        return [r for r in self.requests if r['method'] != 'GET']


def outer_json(ctype, body):
    """Kismet's own reading of a POST body: application/json, or a form with the document in `json`."""
    if ctype and ctype.startswith('application/x-www-form-urlencoded'):
        return json.loads(urllib.parse.parse_qs(body)['json'][0])
    if ctype and ctype.startswith('application/json'):
        return json.loads(body)
    return {}


ENV = {'KISMET_TOKEN': TOKEN}


def sdk(w=None):
    t = fake.FakeTransport(w if w is not None else fake.world())
    return rtl8814au.Client(ops.Caller(M, ops.REGISTRY, t)), t


# ---- the REST helper -------------------------------------------------------------------------------------------


def test_the_login_comes_from_the_environment_never_from_the_file():
    k = load_example('kismet_rest')
    with pytest.raises(k.KismetError, match='KISMET_TOKEN'):
        k.Kismet.from_env({})
    src = open(os.path.join(EXAMPLES, 'kismet_rest.py'), encoding='utf-8').read()
    assert TOKEN not in src


def test_sources_are_read_with_the_token_as_the_session_cookie():
    k = load_example('kismet_rest')
    with FakeKismet([source()]) as fk:
        rest = k.Kismet.from_env(dict(ENV, KISMET_URL=fk.url))
        assert [s['kismet.datasource.uuid'] for s in rest.sources()] == [UUID]
    assert fk.requests[0]['method'] == 'GET' and fk.requests[0]['path'] == '/datasource/all_sources.json'
    assert fk.requests[0]['cookie'] == 'KISMET=' + TOKEN


def test_a_user_and_password_go_as_basic_auth():
    k = load_example('kismet_rest')
    rest = k.Kismet.from_env({'KISMET_USER': 'u', 'KISMET_PASSWORD': 'p', 'KISMET_URL': 'http://127.0.0.1:1'})
    assert rest.headers()['Authorization'] == 'Basic dTpw'
    assert 'Cookie' not in rest.headers()


def test_a_refused_login_is_an_error_naming_the_status():
    k = load_example('kismet_rest')
    with FakeKismet([source()]) as fk:
        rest = k.Kismet.from_env({'KISMET_TOKEN': 'wrong', 'KISMET_URL': fk.url})
        with pytest.raises(k.KismetError, match='401'):
            rest.sources()


def test_locking_a_channel_posts_the_json_form_field_to_the_cmd_route():
    k = load_example('kismet_rest')
    with FakeKismet([source()]) as fk:
        rest = k.Kismet.from_env(dict(ENV, KISMET_URL=fk.url))
        rest.lock_channel(UUID, '2437')
        rest.hop(UUID)
        assert fk.sources[0]['kismet.datasource.hopping'] == 1
    lock, hop = fk.writes()
    assert (lock['method'], lock['path']) == ('POST', '/datasource/by-uuid/%s/set_channel.cmd' % UUID)
    assert lock['ctype'] == 'application/x-www-form-urlencoded'
    assert json.loads(urllib.parse.parse_qs(lock['body'])['json'][0]) == {'channel': '2437'}
    assert (hop['method'], hop['path']) == ('POST', '/datasource/by-uuid/%s/set_hop.cmd' % UUID)


def test_a_source_is_found_by_the_interface_it_was_opened_on():
    k = load_example('kismet_rest')
    other = source(interface='wlan9', capture_interface='wlan9', uuid='x')
    mine = source(interface='wlan0mon', capture_interface='wlan0mon')
    sources = [other, mine, source(running=0)]
    assert k.source_on(sources, 'wlan0mon') is mine
    assert k.source_on(sources, 'wlan7') is None
    # a source that is not running holds nothing
    assert k.source_on([source(running=0)], 'wlan0') is None


def test_the_pcap_stream_is_read_to_a_byte_limit_and_checked_for_its_magic():
    k = load_example('kismet_rest')
    with FakeKismet([source()]) as fk:
        rest = k.Kismet.from_env(dict(ENV, KISMET_URL=fk.url))
        data = rest.pcap_head(UUID, 16)
    assert data.startswith(SHB) and len(data) == 16
    assert fk.requests[0]['path'] == '/datasource/pcap/by-uuid/%s/packets.pcapng' % UUID


def _calls_of(path):
    tree = ast.parse(open(path, encoding='utf-8').read())
    names = set()
    for n in ast.walk(tree):
        if isinstance(n, ast.Import):
            names.update(a.name.split('.')[0] for a in n.names)
        elif isinstance(n, ast.ImportFrom) and n.module:
            names.add(n.module.split('.')[0])
        elif isinstance(n, ast.Attribute) and isinstance(n.value, ast.Name) and n.value.id == 'os' \
                and n.attr in ('system', 'popen', 'execv', 'spawnv'):
            names.add('os.' + n.attr)
    return names


@pytest.mark.parametrize('name', ['kismet_rest', 'kismet_observe', 'kismet_owns_radio', 'kismet_rest_tour'])
def test_no_example_starts_a_process_or_touches_netlink(name):
    names = _calls_of(os.path.join(EXAMPLES, name + '.py'))
    assert not names & {'subprocess', 'shlex', 'pyroute2', 'os.system', 'os.popen', 'os.execv', 'os.spawnv'}


# ---- scenario 1: Kismet owns the interface, the SDK observes ----------------------------------------------------


def run(mod, argv, fk, w=None, env=None):
    client, t = sdk(w)
    out = io.StringIO()
    code = mod.main(argv, env=dict(env if env is not None else ENV, KISMET_URL=fk.url), client=client, out=out,
                    sleep=lambda s: None)
    return code, out.getvalue(), t


def test_observing_reads_both_sides_and_writes_nothing():
    mod = load_example('kismet_observe')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--samples', '3', '--interval', '2'], fk)
    assert code == 0, text
    assert 'rtw_api ' + M.rtw_api in text                    # driver.identity
    assert 'kismet source wlan0' in text and 'hopping=yes' in text
    assert 'sdk wlan0 iftype=monitor freq=2437' in text           # iface.info
    assert 'fcsfail_if=unknown' in text                           # monitor.profile: did its request take effect
    assert text.count('sample ') == 3 and 'rx_skip_crc_err +0' in text and 'tx_acked' not in text
    assert 'packets/s 50.0' in text                               # 100 packets per 2 s
    assert t.sent == []                                           # the SDK only read
    assert fk.writes() == []                                      # and so did the REST side
    assert fk.requests[0]['cookie'] == 'KISMET=' + TOKEN


def test_observing_an_interface_kismet_does_not_hold_says_so_and_stops():
    mod = load_example('kismet_observe')
    with FakeKismet([source(interface='wlan9', capture_interface='wlan9')]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0'], fk)
    assert code == 1 and 'no running Kismet source on wlan0' in text
    assert t.sent == []


def test_a_kismet_that_cannot_be_reached_is_exit_2_with_its_reason():
    mod = load_example('kismet_observe')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0'], fk, env={'KISMET_TOKEN': 'wrong'})
    assert code == 2 and '401' in text and t.sent == []


# ---- scenario 2: the SDK owns the radio, Kismet captures --------------------------------------------------------


def sdk_writes(t):
    return [(m['cmd'], m['attrs'].get('NL80211_ATTR_WIPHY_FREQ'), m['attrs'].get('NL80211_ATTR_MNTR_FLAGS'))
            for m in t.sent]


def test_a_hopping_source_on_our_interface_stops_the_example_before_any_write():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412'], fk)
    assert code == 3 and 'Kismet owns the channel of wlan0' in text and '--lock-kismet' in text
    assert t.sent == [] and fk.writes() == []


def test_locking_kismet_first_leaves_the_sdk_the_only_channel_writer():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412', '--flags', 'fcsfail', '--lock-kismet'], fk)
        assert fk.sources[0]['kismet.datasource.hopping'] == 0
    assert code == 0, text
    lock, = fk.writes()
    assert lock['path'] == '/datasource/by-uuid/%s/set_channel.cmd' % UUID
    assert json.loads(urllib.parse.parse_qs(lock['body'])['json'][0]) == {'channel': '2412'}
    assert text.index('kismet locked') < text.index('sdk set_channel')
    assert sdk_writes(t) == [('NL80211_CMD_SET_CHANNEL', 2412, None),
                             ('NL80211_CMD_SET_INTERFACE', None, ['NL80211_MNTR_FLAG_FCSFAIL'])]


def test_a_source_that_is_not_hopping_needs_no_lock_and_gets_no_rest_write():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source(hopping=0, channel='2437')]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412'], fk)
    assert code == 0, text
    assert fk.writes() == [] and sdk_writes(t) == [('NL80211_CMD_SET_CHANNEL', 2412, None)]


def test_an_interface_kismet_does_not_hold_is_the_sdks_without_asking():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source(interface='wlan9', capture_interface='wlan9')]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412'], fk)
    assert code == 0 and 'no running Kismet source on wlan0' in text
    assert fk.writes() == [] and sdk_writes(t) == [('NL80211_CMD_SET_CHANNEL', 2412, None)]


def test_a_frequency_the_adapter_refuses_is_found_before_kismet_is_touched():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '1234', '--lock-kismet'], fk)
        assert fk.sources[0]['kismet.datasource.hopping'] == 1
    assert code == 4 and 'invalid_argument' in text
    assert fk.writes() == [] and t.sent == []


def test_an_interface_that_is_not_in_monitor_mode_is_not_changed_here():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source(hopping=0)]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412'], fk, w=fake.world(iftype='station'))
    assert code == 5 and 'iftype=station' in text
    assert fk.writes() == [] and t.sent == []


def test_a_lock_kismet_refuses_leaves_the_radio_alone():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source()]) as fk:
        fk.refuse_writes = True
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412', '--lock-kismet'], fk)
    assert code == 2 and '500' in text and t.sent == []


def test_the_tour_lists_sources_and_reads_a_packet_rate_without_writing(tmp_path):
    mod = load_example('kismet_rest_tour')
    other = source(uuid='99999999-2222-4333-8444-555555555555', name='other', interface='wlan9', running=0)
    with FakeKismet([source(), other]) as fk:
        code, text, _ = run(mod, ['--seconds', '2'], fk)
    assert code == 0, text
    assert UUID in text and 'name=wlan0' in text and 'interface=wlan0' in text and 'running=yes' in text
    assert 'name=other' in text and 'running=no' in text
    assert 'packets/s 50.0' in text and 'source wlan0' in text    # the first running source, 100 packets per 2 s
    assert fk.writes() == []


def test_the_tour_locks_a_channel_only_when_asked():
    mod = load_example('kismet_rest_tour')
    with FakeKismet([source()]) as fk:
        code, text, _ = run(mod, ['--seconds', '1', '--lock-channel', '2437'], fk)
        assert fk.sources[0]['kismet.datasource.channel'] == '2437'
        assert fk.sources[0]['kismet.datasource.hopping'] == 0
    assert code == 0, text
    lock, = fk.writes()
    assert lock['path'] == '/datasource/by-uuid/%s/set_channel.cmd' % UUID
    assert json.loads(urllib.parse.parse_qs(lock['body'])['json'][0]) == {'channel': '2437'}
    assert 'locked wlan0 at 2437' in text


def test_the_tour_fetches_the_pcap_stream_and_checks_its_magic(tmp_path):
    mod = load_example('kismet_rest_tour')
    target = tmp_path / 'kismet.pcapng'
    with FakeKismet([source()]) as fk:
        code, text, _ = run(mod, ['--seconds', '1', '--pcap-out', str(target), '--pcap-bytes', '24'], fk)
    assert code == 0, text
    assert target.read_bytes().startswith(SHB) and len(target.read_bytes()) == 24
    assert fk.requests[-1]['path'] == '/datasource/pcap/by-uuid/%s/packets.pcapng' % UUID
    assert 'pcapng section header' in text


def test_the_tour_with_no_running_source_has_nothing_to_read():
    mod = load_example('kismet_rest_tour')
    with FakeKismet([source(running=0)]) as fk:
        code, text, _ = run(mod, ['--seconds', '1', '--lock-channel', '2437'], fk)
    assert code == 1 and 'no running source' in text and fk.writes() == []


def test_handing_back_lets_kismet_hop_again():
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412', '--lock-kismet', '--hand-back'], fk)
        assert fk.sources[0]['kismet.datasource.hopping'] == 1
    assert code == 0, text
    assert [r['path'].rsplit('/', 1)[1] for r in fk.writes()] == ['set_channel.cmd', 'set_hop.cmd']
    assert text.index('sdk set_channel') < text.index('kismet hopping again')


def test_handing_back_leaves_a_source_this_run_did_not_lock_as_it_was():
    """A source that was locked before the script ran is not this run's to hand back: no hop write."""
    mod = load_example('kismet_owns_radio')
    with FakeKismet([source(hopping=0, channel='2437')]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--freq', '2412', '--hand-back'], fk)
        assert fk.sources[0]['kismet.datasource.hopping'] == 0
    assert code == 0, text
    assert fk.writes() == [] and 'kismet hopping again' not in text
    assert 'not handed back' in text


@pytest.mark.parametrize('hand_back', [False, True])
def test_an_sdk_refusal_after_the_lock_hands_the_lock_back(hand_back):
    """Step 5 refused after step 4 locked Kismet: the lock this run took is handed back, with or without --hand-back,
    so the refusal leaves Kismet hopping as it found it."""
    mod = load_example('kismet_owns_radio')
    argv = ['--ifname', 'wlan0', '--freq', '2412', '--flags', 'bogus', '--lock-kismet'] + (['--hand-back'] if hand_back
                                                                                           else [])
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, argv, fk)   # the channel is set, then the SDK refuses the flags
        assert fk.sources[0]['kismet.datasource.hopping'] == 1
    assert code == 4 and 'sdk refused: invalid_argument' in text, text
    assert [r['path'].rsplit('/', 1)[1] for r in fk.writes()] == ['set_channel.cmd', 'set_hop.cmd']
    assert text.index('sdk refused') < text.index('kismet hopping again')


def test_kismet_stopping_while_it_is_observed_is_exit_2_not_a_traceback():
    mod = load_example('kismet_observe')
    with FakeKismet([source()]) as fk:
        fk.source_reads = 1   # the first read is served, then Kismet stops
        code, text, t = run(mod, ['--ifname', 'wlan0', '--samples', '3'], fk)
    assert code == 2 and 'kismet: ' in text and '503' in text, text
    assert t.sent == []


def test_observing_an_interface_the_sdk_cannot_read_is_exit_3_with_the_error_not_a_traceback():
    mod = load_example('kismet_observe')
    w = fake.world()
    del w['ifaces']['wlan0']
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0'], fk, w=w)
    assert code == 3 and 'sdk: not_found' in text, text
    assert t.sent == []


@pytest.mark.parametrize('rtw_api', [None, '9.0+000000000000'])   # a module with no rtw_api; another MAJOR
def test_unlabeled_counters_say_once_why_the_moved_line_is_empty(rtw_api):
    """counters.read answers labeled false: no row carries its kind, so none is known to be a counter and the
    moved line is empty; the example says why, once, instead of printing empty lines."""
    mod = load_example('kismet_observe')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--samples', '3'], fk, w=fake.world(rtw_api=rtw_api))
    assert code == 0, text
    why = [line for line in text.splitlines() if 'unlabeled' in line]
    assert len(why) == 1 and 'moved' in why[0] and str(rtw_api) in why[0], text
    assert text.count('sample ') == 3 and 'rx_skip_crc_err' not in text
    assert t.sent == []


def test_the_moved_line_counts_counters_only_never_gauges():
    """A gauge's difference between two samples is no movement: only rows of kind counter are counted."""
    gauges = [c['name'] for c in M.counters['counters'] if c['name'].startswith('rx_') and c['kind'] != 'counter']
    assert gauges
    w = fake.world()
    w['ethtool'] = {'names': w['ethtool']['names'] + gauges, 'values': w['ethtool']['values'] + [7] * len(gauges)}
    mod = load_example('kismet_observe')
    with FakeKismet([source()]) as fk:
        code, text, t = run(mod, ['--ifname', 'wlan0', '--samples', '2'], fk, w=w)
    assert code == 0, text
    assert 'rx_skip_crc_err +0' in text
    for g in gauges:
        assert '%s ' % g not in text, g
