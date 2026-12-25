# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP tool surface: the profiles (core, the default, and full), and the meta-tools rtl8814au_find,
rtl8814au_describe and rtl8814au_do that reach every op from any profile.

The core head (the tools/list result as the server writes it) is constant: a frozen set of discovery ops plus the
three meta-tools, pinned by sha256, unchanged by a new op, by the server's timeout or by the host."""
import copy
import hashlib
import io
import json
import os
import re
import subprocess
import sys

import fake
import pytest

from rtl8814au import __version__, cli, export, mcp, meta, ops
from rtl8814au.manifest import load

M = load()
SRC = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src'))
IMPLEMENTED = [m['name'] for m in M.catalog['methods'] if m['name'] in ops.REGISTRY.ops]
PENDING = [m['name'] for m in M.catalog['methods'] if m['name'] not in ops.REGISTRY.ops]

# The core head, pinned: changing it is a decision (every client's prompt cache starts over), so update this on
# purpose and say why in the commit.
CORE_HEAD_SHA256 = 'bbe19b525865bde6bd1997f796eeefc3e45fd415a5e2b0bc68aa8d553422956a'

# tools --format anthropic and openai, pinned like the core head: the MCP hygiene left them as they were; the
# guarded ops' allow clause, spelled as the tool argument ("allow": [...]) rather than --allow, re-pinned them;
# iface.send_frame's tool re-pinned them; so did monitor.capture's snaplen bound (the 32-bit snap
# length a capture file stores) and the counters.watch and station.link tools.
ANTHROPIC_SHA256 = '6c664e9a6eb8f1474615d8e7444ac9eb3509ec68b4687ec76fa013ec7d7ef046'
OPENAI_SHA256 = '9e01d888980e41a9dac2b2df5c0806310a3a57b96138e475d4129196179be9fb'


class Stub(object):
    """A resource source with one fixed resource, so the tests do not depend on the docs on disk."""

    def resources(self):
        return [{'uri': 'rtl8814au://doc', 'name': 'doc'}]

    def templates(self):
        return []

    def read(self, uri):
        return [{'uri': uri, 'mimeType': 'text/markdown', 'text': '# doc\n'}]

    def instructions(self):
        return 'Read the resource rtl8814au://doc before the first call.'


def server(w=None, manifest=M, registry=None, **kw):
    t = fake.FakeTransport(w)
    kw.setdefault('source', Stub())
    return mcp.Server(ops.Caller(manifest, registry or ops.REGISTRY, t), **kw), t


def req(i, method, params=None):
    m = {'jsonrpc': '2.0', 'id': i, 'method': method}
    if params is not None:
        m['params'] = params
    return m


def call(name, arguments=None, i=1):
    p = {'name': name}
    if arguments is not None:
        p['arguments'] = arguments
    return req(i, 'tools/call', p)


def text(reply):
    """The tool answer of a tools/call reply: (its text content, isError)."""
    res = reply['result']
    assert [c['type'] for c in res['content']] == ['text']
    return res['content'][0]['text'], res['isError']


def answer(reply):
    t, is_error = text(reply)
    env = json.loads(t)
    assert t == json.dumps(env, sort_keys=True)
    assert is_error is (not env['ok'])
    return env


def head(s):
    return mcp.head_bytes(s.handle(req(1, 'tools/list'))['result']['tools'])


def first_sentence(t):
    m = re.match(r'(.+?\.)(\s|$)', t, re.S)
    return (m.group(1) if m else t).strip()


def with_extra_op():
    """The catalog plus one implemented op at its end (a new op as it lands): (manifest, registry)."""
    m2 = copy.copy(M)
    m2.catalog = copy.deepcopy(M.catalog)
    extra = copy.deepcopy(M.methods['manifest.get'])
    extra.update({'name': 'extra.echo', 'x-signature': 'Echo the zebra quartz word back unchanged.',
                  'summary': 'Answer the zebra quartz word it was given.', 'x-conformance': 'extra_echo'})
    extra['params'] = [{'name': 'word', 'required': True, 'schema': {'type': 'string'}}]
    m2.catalog['methods'].append(extra)
    m2.methods = dict((x['name'], x) for x in m2.catalog['methods'])
    reg = ops.Registry()
    reg.ops = dict(ops.REGISTRY.ops)
    reg.ops['extra.echo'] = lambda ctx, word: {'word': word}
    return m2, reg


# the profiles

def test_core_is_the_default_profile_and_holds_the_frozen_discovery_ops_and_the_meta_tools():
    s, t = server()
    names = [x['name'] for x in s.handle(req(1, 'tools/list'))['result']['tools']]
    assert names == [export.tool_name(o) for o in mcp.CORE_OPS] + [meta.FIND, meta.DESCRIBE, meta.DO]
    assert mcp.CORE_OPS == ('driver.identity', 'driver.doctor', 'ops.list', 'iface.list', 'adapter.capabilities')
    assert head(s) == head(server(profile='core')[0])
    assert t.calls == []  # listing reads nothing of the kernel


def test_the_core_head_is_pinned():
    assert hashlib.sha256(head(server()[0])).hexdigest() == CORE_HEAD_SHA256


def test_the_pinned_bytes_are_the_bytes_on_the_wire():
    s, _ = server()
    out = io.BytesIO()
    s.serve(io.BytesIO(json.dumps(req(7, 'tools/list')).encode() + b'\n'), out)
    assert out.getvalue() == b'{"jsonrpc":"2.0","id":7,"result":' + head(s) + b'}\n'


def test_a_new_op_leaves_the_core_head_unchanged_and_joins_full_at_its_end():
    m2, reg = with_extra_op()
    assert head(server(manifest=m2, registry=reg)[0]) == head(server()[0])
    full = server(manifest=m2, registry=reg, profile='full')[0].handle(req(1, 'tools/list'))['result']['tools']
    base = server(profile='full')[0].handle(req(1, 'tools/list'))['result']['tools']
    n = len(base) - 3
    assert full[:n] == base[:n] and full[n]['name'] == 'rtl8814au_extra_echo' and full[n + 1:] == base[n:]


def test_a_new_op_is_reachable_from_the_core_head():
    m2, reg = with_extra_op()
    s, _ = server(manifest=m2, registry=reg)
    listed = answer(s.handle(call(meta.DESCRIBE, {})))['result']['ops']
    assert listed[-1] == {'op': 'extra.echo', 'signature': 'Echo the zebra quartz word back unchanged.',
                          'safety': 'read'}
    hits = answer(s.handle(call(meta.FIND, {'q': 'zebra quartz'})))['result']['hits']
    assert hits[0]['op'] == 'extra.echo'
    env = answer(s.handle(call(meta.DO, {'op': 'extra.echo', 'args': {'word': 'hi'}})))
    assert env['ok'] is True and env['result'] == {'word': 'hi'}


def test_the_core_head_is_the_same_whatever_the_servers_timeout():
    a, b = server(timeout_ms=1234)[0], server(timeout_ms=45000)[0]
    assert head(a) == head(b)
    assert b'1234' not in head(a)
    init = a.handle(req(0, 'initialize', {'protocolVersion': '2025-06-18'}))['result']
    assert '1234 ms' in init['instructions']


def names_value(v, text):
    """The match of the value V in TEXT (bytes), or None: a value, not digits inside another number (catalog 2.1
    is not the 2.1 of 802.11), and not a band's name: a frequency in GHz (2.4 GHz) or iw's per-band keyword
    (legacy-2.4, ht-mcs-2.4, sgi-2.4), which a catalog version of the same digits must not be told from."""
    return re.search(rb'(?<![0-9.])(?<!legacy-)(?<!mcs-)(?<!gi-)' + re.escape(v.encode()) + rb'(?![0-9])(?! ?GHz)',
                     text)


def test_a_value_is_told_from_a_band_name():
    for text in (b'catalog 2.4', b'"version": "2.4"', b'built from API 2.4.', b'(2.4)'):
        assert names_value('2.4', text) is not None, text
    for text in (b'Needed for 40 MHz on 2.4 GHz', b'the 2.4GHz band', b'iw dev IF set bitrates legacy-2.4 6 12',
                 b'ht-mcs-2.4 0 1', b'sgi-2.4', b'lgi-2.4', b'802.11', b'12.4', b'2.45'):
        assert names_value('2.4', text) is None, text


def test_no_tool_text_names_a_value_of_this_build_or_host():
    for profile in mcp.PROFILES:
        h = head(server(profile=profile)[0])
        for v in (__version__, M.rtw_api, M.catalog['info']['version'], 'Default 30000'):
            assert names_value(v, h) is None, (profile, v)
        # the tools come from the catalog alone: a host with other interfaces and capabilities gets the same head
        assert head(server(fake.world(caps=()), profile=profile)[0]) == h


def test_full_is_every_op_tool_in_catalog_order_then_the_meta_tools():
    s, _ = server(profile='full')
    tools = s.handle(req(1, 'tools/list'))['result']['tools']
    assert tools == export.tools(M, 'mcp') + meta.tools()
    assert [x['name'] for x in tools[:-3]] == [export.tool_name(o) for o in IMPLEMENTED]
    assert head(s) == head(server(profile='full')[0])


def test_a_core_op_tool_is_the_full_profiles_tool_byte_for_byte():
    full = dict((x['name'], x) for x in server(profile='full')[0].handle(req(1, 'tools/list'))['result']['tools'])
    for x in server()[0].handle(req(1, 'tools/list'))['result']['tools']:
        assert json.dumps(x) == json.dumps(full[x['name']])


@pytest.mark.parametrize('profile', ['core', 'full'])
def test_every_tools_first_sentence_is_at_most_12_words(profile):
    for x in server(profile=profile)[0].handle(req(1, 'tools/list'))['result']['tools']:
        assert len(first_sentence(x['description']).split()) <= 12, x['name']


def test_an_op_tool_leads_with_the_ops_signature():
    for x in export.tools(M, 'mcp'):
        op = next(n for n in IMPLEMENTED if export.tool_name(n) == x['name'])
        assert first_sentence(x['description']) == M.methods[op]['x-signature']


def test_the_anthropic_and_openai_exports_are_pinned():
    for fmt, pin in (('anthropic', ANTHROPIC_SHA256), ('openai', OPENAI_SHA256)):
        b = json.dumps(export.tools(M, fmt), sort_keys=True).encode()
        assert hashlib.sha256(b).hexdigest() == pin, fmt


def test_an_op_tool_outside_the_profile_is_bad_params_naming_rtl8814au_do():
    s, t = server()
    r = s.handle(call('rtl8814au_iface_info', {'ifname': 'wlan0'}))
    assert r['error']['code'] == -32602 and 'rtl8814au_do' in r['error']['message'] and t.sent == []


def test_the_instructions_describe_the_call_options_once():
    """The call options and the meta-tools are in the instructions (the MCP entry), not in any tool's text."""
    for profile in mcp.PROFILES:
        s, _ = server(profile=profile, timeout_ms=30000, source=mcp.SkillSource.default())
        ins = s.handle(req(0, 'initialize', {'protocolVersion': '2025-06-18'}))['result']['instructions']
        for word in ('"timeout_ms"', '"dry_run": true', '"allow"', '30000 ms', meta.FIND, meta.DESCRIBE, meta.DO,
                     'rtl8814au://skill/references/', 'error.code', 'the %s profile' % profile):
            assert word in ins, (profile, word)


def test_the_instructions_are_the_sources_then_the_server_line():
    s, _ = server(profile='full', timeout_ms=1234)
    ins = s.handle(req(0, 'initialize', {'protocolVersion': '2025-06-18'}))['result']['instructions']
    assert ins == ('Read the resource rtl8814au://doc before the first call.\n\nThis server: the full profile; a call '
                   'that names no timeout_ms runs for at most the server default 1234 ms.')


def test_the_op_list_is_a_resource():
    s, _ = server()
    listed = s.handle(req(1, 'resources/list'))['result']['resources']
    assert [r['uri'] for r in listed] == ['rtl8814au://doc', mcp.OPS_URI]
    body = s.handle(req(2, 'resources/read', {'uri': mcp.OPS_URI}))['result']['contents'][0]['text']
    for op in IMPLEMENTED:
        assert '`%s`' % op in body and M.methods[op]['x-signature'] in body


# rtl8814au_do

def pair(op, args, w=None):
    """The answer of op's own tool (full profile) and of rtl8814au_do, each on a fresh world: (direct, do)."""
    direct = text(server(w, profile='full')[0].handle(call(export.tool_name(op), args)))
    via = text(server(w)[0].handle(call(meta.DO, {'op': op, 'args': args})))
    return direct, via


@pytest.mark.parametrize('op,args', [
    ('driver.identity', {}), ('iface.list', {}), ('iface.info', {'ifname': 'wlan0'}),
    ('monitor.profile', {'ifname': 'wlan0'}), ('manifest.get', {'part': 'versions'}),
    ('iface.info', {'ifname': 'nope0'}),                                    # an op error
    ('link.set_state', {'ifname': 'wlan0', 'up': False}),                   # refused: no allow
    ('link.set_state', {'ifname': 'wlan0', 'up': False, 'dry_run': True}),  # a dry run
    ('link.set_state', {'ifname': 'wlan0', 'up': False, 'allow': ['disruptive']}),
    ('iface.info', {'ifname': 3}),                                          # bad args
    ('iface.info', {'ifname': 'wlan0', 'allow': ['disruptive']}),           # an option it does not take
    ('iface.info', {'ifname': 'wlan0', 'timeout_ms': 7000}),
])
def test_do_answers_the_ops_own_tool_byte_for_byte(op, args):
    direct, via = pair(op, args)
    assert via == direct


def test_do_sends_what_the_ops_own_tool_sends():
    args = {'ifname': 'wlan0', 'up': False, 'allow': ['disruptive']}
    s1, t1 = server(profile='full')
    s1.handle(call('rtl8814au_link_set_state', args))
    s2, t2 = server()
    s2.handle(call(meta.DO, {'op': 'link.set_state', 'args': args}))
    assert t2.sent == t1.sent and t2.sent


def test_do_takes_the_servers_timeout_when_args_name_none():
    seen = []

    class Spy(ops.Caller):
        def call(self, op, args=None, **kw):
            seen.append(kw.get('timeout_ms'))
            return ops.Caller.call(self, op, args, **kw)
    s = mcp.Server(Spy(M, ops.REGISTRY, fake.FakeTransport()), source=Stub(), timeout_ms=45000)
    s.handle(call(meta.DO, {'op': 'driver.identity'}))
    s.handle(call(meta.DO, {'op': 'driver.identity', 'args': {'timeout_ms': 7}}))
    assert seen == [45000, 7]


def test_do_takes_args_as_json_text_and_a_tool_name_as_op():
    s, _ = server()
    want = answer(s.handle(call(meta.DO, {'op': 'iface.info', 'args': {'ifname': 'wlan0'}})))
    assert answer(s.handle(call(meta.DO, {'op': 'iface.info', 'args': '{"ifname": "wlan0"}'}))) == want
    assert answer(s.handle(call(meta.DO, {'op': 'rtl8814au_iface_info', 'args': {'ifname': 'wlan0'}}))) == want


@pytest.mark.parametrize('arguments,fix', [
    ({'op': 'iface.inf', 'args': {'ifname': 'wlan0'}}, 'iface.info'),       # a near miss names the op
    ({'op': 'no.such'}, meta.FIND),
    ({}, 'op'),
    ({'op': 3}, 'op'),
    ({'op': 'iface.info', 'args': [1]}, 'object'),
    ({'op': 'iface.info', 'args': '{nope'}, 'JSON'),
    ({'op': 'link.set_state', 'args': {'ifname': 'wlan0', 'up': False}, 'dry_run': True}, 'inside args'),
    ({'op': 'link.set_state', 'args': {'ifname': 'wlan0', 'up': False}, 'allow': ['disruptive']}, 'inside args'),
])
def test_a_bad_do_call_is_refused_naming_the_fix_and_sends_nothing(arguments, fix):
    s, t = server()
    env = answer(s.handle(call(meta.DO, arguments)))
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert fix in env['error']['message'] + ' ' + env['error']['hint'], env['error']
    assert t.sent == [] and t.calls == []


def test_a_pending_op_is_refused_by_do_and_absent_from_describe_and_find():
    s, t = server()
    for op in PENDING:
        env = answer(s.handle(call(meta.DO, {'op': op, 'args': {}})))
        assert env['error']['code'] == 'unavailable' and 'not implemented' in env['error']['message']
        assert op not in [x['op'] for x in answer(s.handle(call(meta.DESCRIBE, {})))['result']['ops']]
        env = answer(s.handle(call(meta.DESCRIBE, {'op': op})))
        assert env['ok'] is False and 'not implemented' in env['error']['message']
        hits = answer(s.handle(call(meta.FIND, {'q': M.methods[op]['x-signature'], 'limit': 20})))['result']['hits']
        assert op not in [h['op'] for h in hits]
    assert t.sent == []


# rtl8814au_describe

def test_describe_without_an_op_lists_every_op_with_its_signature():
    env = answer(server()[0].handle(call(meta.DESCRIBE, {})))
    assert env['ok'] is True
    assert env['result']['ops'] == [{'op': o, 'signature': M.methods[o]['x-signature'],
                                     'safety': M.methods[o]['x-safety']} for o in IMPLEMENTED]


@pytest.mark.parametrize('op', IMPLEMENTED)
def test_describe_gives_the_ops_input_schema_and_errors(op):
    s, t = server()
    d = answer(s.handle(call(meta.DESCRIBE, {'op': op})))['result']
    tool = next(x for x in export.tools(M, 'mcp') if x['name'] == export.tool_name(op))
    m = M.methods[op]
    assert d['op'] == op and d['signature'] == m['x-signature'] and d['safety'] == m['x-safety']
    assert d['input_schema'] == tool['inputSchema']
    codes = M.catalog['x-error-codes']
    assert d['errors'] == [{'code': e['message'], 'meaning': codes[e['message']]['meaning'],
                            'hint': codes[e['message']]['hint']} for e in m['errors']]
    assert op in d['call'] and meta.DO in d['call']
    assert t.calls == []


def test_describe_an_unknown_op_names_the_near_one():
    env = answer(server()[0].handle(call(meta.DESCRIBE, {'op': 'iface.infos'})))
    assert env['ok'] is False and 'iface.info' in env['error']['message']


# rtl8814au_find

# One intent per op, in words of an agent with a task (not the catalog's).
INTENTS = {
    'driver.identity': 'which version of the kernel module is loaded',
    'driver.doctor': 'diagnose what this process is allowed to do and why some ops cannot run',
    'ops.list': 'list all available operations with their safety class',
    'manifest.get': 'get the API manifest version and its files',
    'adapter.list': 'enumerate the wifi adapters bound to this driver',
    'adapter.capabilities': 'what bands, channels and ciphers does the adapter support',
    'iface.list': 'list the network interfaces with their MAC addresses',
    'iface.info': 'current frequency and tx power of wlan0',
    'counters.read': 'read the ethtool statistics counters of an interface',
    'counters.watch': 'estimate how many A-MPDUs lost their first MPDU over a window',
    'counters.telemetry': 'the radio measurements the driver computes every two seconds: false alarms, channel load, noise, offset',
    'params.read': 'show the module parameters and their defaults',
    'monitor.profile': 'which radiotap fields and monitor flags does the interface deliver',
    'monitor.sample': 'grab some frames from the monitor interface and parse their radiotap',
    'monitor.capture': 'save the traffic on the monitor interface to a pcapng file for ten seconds',
    'monitor.inject': 'send frames with my own radiotap transmit vector out of the monitor interface',
    'monitor.exchange': 'send a probe request and collect the frames that answer it, with when each was heard',
    'link.set_state': 'bring the interface down',
    'iface.set_type': 'change the type of wlan0 to monitor mode',
    'iface.set_monitor_flags': 'change which monitor flags are active on mon0',
    'iface.set_channel': 'tune the monitor interface to channel 36 at 80 MHz',
    'iface.add_monitor': 'create a new monitor vif on phy0',
    'iface.del': 'remove the monitor interface mon1',
    'iface.set_txpower': 'limit the transmit power to 20 dBm',
    'reg.get': 'which country regulatory domain is in force',
    'reg.set': 'change the regulatory country to DE',
    'params.set': 'write a new value to a module parameter at runtime',
    'station.list': 'which stations are associated with this interface and their signal',
    'station.link': 'which access point is this interface connected to, its ssid and frequency, like iw link',
    'scan.results': 'which access points and networks did the last scan find nearby',
    'iface.set_power_save': 'turn power save off on this interface',
    'adapter.wiphy_params': 'read the retry limits and RTS threshold this adapter has in force',
    'adapter.set_wiphy_params': 'change the retry limit and turn the RTS threshold off',
    'iface.set_bitrates': 'limit which legacy bitrates and MCS this interface transmits at',
    'iface.set_mac': 'change the MAC address of this interface',
    'scan.run': 'scan for nearby access points now',
    'sta.status': 'what is the wpa_state of the station, its bssid and ssid',
    'ap.status': 'which clients are associated to the access point hostapd runs',
    'sta.connect': 'join the wifi network example-net with its wpa2 passphrase',
    'sta.disconnect': 'disconnect the station from its wifi network',
    'events.watch': 'watch the adapter for a few seconds and tell me when it disconnects, roams or switches channel',
    'iface.send_frame': 'send one management frame through cfg80211 and tell me whether it was acknowledged',
}


def test_every_implemented_op_has_an_intent():
    assert sorted(INTENTS) == sorted(IMPLEMENTED)


@pytest.mark.parametrize('op', sorted(INTENTS))
def test_find_ranks_the_op_first_for_its_intent(op):
    env = answer(server()[0].handle(call(meta.FIND, {'q': INTENTS[op]})))
    assert [h['op'] for h in env['result']['hits']][:1] == [op], env['result']['hits'][:3]


# "nearby" is a query word for what a scan has seen: it lifts scan.run for access points nearby, and leaves the
# stations of this interface to station.list, never to station.link (the one access point this station is on)
@pytest.mark.parametrize('q,first,above', [('scan for nearby access points now', 'scan.run', 'ap.status'),
                                           ('list nearby stations', 'station.list', 'station.link')])
def test_find_ranks_nearby_queries_as_their_intent(q, first, above):
    env = answer(server()[0].handle(call(meta.FIND, {'q': q, 'limit': 10})))
    hits = [h['op'] for h in env['result']['hits']]
    assert hits[:1] == [first], hits[:3]
    assert above not in hits or hits.index(first) < hits.index(above)


def test_a_hit_is_the_op_its_signature_its_safety_and_how_to_use_it():
    env = answer(server()[0].handle(call(meta.FIND, {'q': 'bring the interface down', 'limit': 1})))
    hit, = env['result']['hits']
    assert hit == {'op': 'link.set_state', 'signature': M.methods['link.set_state']['x-signature'],
                   'safety': 'disruptive', 'how': meta.PASSAGE(M, 'link.set_state')}
    assert meta.DO in hit['how'] and 'allow' in hit['how'] and 'dry_run' in hit['how']


def test_the_passage_has_one_source_hook(monkeypatch):
    monkeypatch.setattr(meta, 'PASSAGE', lambda manifest, op: 'how to ' + op)
    hits = answer(server()[0].handle(call(meta.FIND, {'q': 'interface', 'limit': 2})))['result']['hits']
    assert [h['how'] for h in hits] == ['how to ' + h['op'] for h in hits]


REFS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'skills', 'rtl8814au', 'references')


def op_reference(op):
    """The text of the op reference that heads OP: references/op-<op>.md, else the file of its namespace."""
    own = os.path.join(REFS, 'op-%s.md' % op)
    path = own if os.path.isfile(own) else os.path.join(REFS, 'op-%s.md' % op.split('.')[0])
    with open(path, encoding='utf-8') as f:
        return f.read()


def reference_passage(op, text):
    """find's passage of OP rebuilt from its op reference's TEXT: the summary and description the file holds, bounded
    the way find bounds them, then the call line."""
    if text.startswith('<!--') and '\n# %s\n\n' % op in text:          # its own file: H1, summary, parent line
        summary, rest = text.split('\n# %s\n\n' % op, 1)[1].split('\n\n', 1)
        rest = rest.split('Parent skill: rtl8814au\n\n', 1)[1]
    else:                                                               # its namespace's file: an H2 section
        summary, rest = text.split('\n## %s\n\n' % op, 1)[1].split('\n\n', 1)
    desc = '' if rest.startswith('| | |\n') else rest.split('\n\n| | |\n', 1)[0]
    return meta.bounded(summary.replace('\\|', '|') + (' ' + desc if desc else '')) + ' ' + meta.call_line(M, op)


@pytest.mark.parametrize('op', [m['name'] for m in M.catalog['methods']])
def test_finds_passage_is_the_text_of_the_ops_reference(op):
    assert meta.PASSAGE(M, op) == reference_passage(op, op_reference(op))


def test_an_op_reference_edited_by_hand_parts_from_finds_passage():
    op = next(m['name'] for m in M.catalog['methods'] if len(m.get('description', '').split()) > 3)
    text = op_reference(op)
    desc = M.methods[op]['description']
    word = desc.split()[3]
    # the edit goes into the description text itself: that bare word can also sit earlier in the generated
    # header (openrpc, "Op"), and only an edit inside the description may move the passage
    assert text.count(desc) == 1
    edited = text.replace(desc, desc.replace(word, word + 'x', 1), 1)
    assert edited != text
    assert reference_passage(op, edited) != meta.PASSAGE(M, op)


def test_a_passage_is_bounded():
    for op in IMPLEMENTED:
        assert len(meta.PASSAGE(M, op)) <= meta.PASSAGE_CHARS + 400, op


def test_find_naming_an_op_ranks_it_first():
    for op in IMPLEMENTED:
        hits = answer(server()[0].handle(call(meta.FIND, {'q': op})))['result']['hits']
        assert hits[0]['op'] == op


def test_find_takes_a_limit_five_by_default():
    s, _ = server()
    assert len(answer(s.handle(call(meta.FIND, {'q': 'interface'})))['result']['hits']) == 5
    assert len(answer(s.handle(call(meta.FIND, {'q': 'interface', 'limit': 2})))['result']['hits']) == 2


def test_find_with_no_match_answers_no_hits_and_where_to_look():
    env = answer(server()[0].handle(call(meta.FIND, {'q': 'xylophone'})))
    assert env['ok'] is True and env['result']['hits'] == [] and meta.DESCRIBE in env['result']['hint']


@pytest.mark.parametrize('arguments', [{}, {'q': ''}, {'q': '   '}, {'q': 3}, {'q': 'x', 'limit': 0},
                                       {'q': 'x', 'limit': 'five'}, {'q': 'x', 'other': 1}])
def test_a_bad_find_call_is_refused_naming_the_fix(arguments):
    env = answer(server()[0].handle(call(meta.FIND, arguments)))
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument' and env['error']['hint']


# the command line

def test_the_mcp_subcommand_takes_a_profile_and_a_timeout():
    for argv in (['mcp', '--profile', 'read'], ['mcp', '--profile'], ['mcp', '--timeout-ms', '0'],
                 ['mcp', '--safety', 'read']):
        out = io.StringIO()
        assert cli.main(argv, caller=ops.Caller(M, ops.REGISTRY, fake.FakeTransport()), stdout=out) == 2
        assert json.loads(out.getvalue())['error']['code'] == 'invalid_argument'


@pytest.mark.parametrize('argv,profile', [([], 'core'), (['--profile', 'core'], 'core'),
                                          (['--profile', 'full', '--timeout-ms', '40000'], 'full')])
def test_the_server_process_serves_the_profile_it_is_given(argv, profile):
    lines = [req(0, 'initialize', {'protocolVersion': '2025-06-18'}), req(1, 'tools/list'),
             call(meta.DO, {'op': 'manifest.get'}, i=2)]
    p = subprocess.run([sys.executable, '-m', 'rtl8814au', 'mcp'] + argv,
                       input=b''.join(json.dumps(x).encode() + b'\n' for x in lines), capture_output=True,
                       timeout=60, env=dict(os.environ, PYTHONPATH=SRC, PYTHONDONTWRITEBYTECODE='1'))
    assert p.returncode == 0, p.stderr
    replies = p.stdout.splitlines()
    assert replies[1] == b'{"jsonrpc":"2.0","id":1,"result":' + head(server(profile=profile)[0]) + b'}'
    env = answer(json.loads(replies[2]))
    assert env['ok'] is True and env['result']['rtw_api'] == M.rtw_api
