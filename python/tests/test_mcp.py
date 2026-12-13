# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP server (python -m rtl8814au mcp): JSON-RPC 2.0 over stdio, one message per line, the tools exactly as
`tools --format mcp` exports them, every call through export.dispatch, the docs as resources."""
import hashlib
import io
import json
import os
import subprocess
import sys

import fake
import pytest

from rtl8814au import __version__, cli, export, mcp, meta, ops
from rtl8814au.manifest import load

M = load()
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
SRC = os.path.join(ROOT, 'python', 'src')


def server(w=None, **kw):
    """A server of the full profile (one tool per op) unless KW names another: these tests call op tools."""
    t = fake.FakeTransport(w)
    kw.setdefault('profile', 'full')
    return mcp.Server(ops.Caller(M, ops.REGISTRY, t), **kw), t


def session(lines, w=None, **kw):
    """Run the server over LINES (objects are sent as JSON, bytes as they are); the replies, parsed, and the
    transport."""
    s, t = server(w, **kw)
    inp = io.BytesIO(b''.join((x if isinstance(x, bytes) else json.dumps(x).encode()) + b'\n' for x in lines))
    out = io.BytesIO()
    assert s.serve(inp, out) == 0
    text = out.getvalue()
    assert text == b'' or text.endswith(b'\n')
    return [json.loads(x) for x in text.splitlines()], t


def req(i, method, params=None):
    m = {'jsonrpc': '2.0', 'id': i, 'method': method}
    if params is not None:
        m['params'] = params
    return m


INIT = req(0, 'initialize', {'protocolVersion': '2025-06-18', 'capabilities': {},
                             'clientInfo': {'name': 'test', 'version': '0'}})


def call(name, arguments=None, i=1):
    p = {'name': name}
    if arguments is not None:
        p['arguments'] = arguments
    return req(i, 'tools/call', p)


def envelope(reply):
    content = reply['result']['content']
    assert [c['type'] for c in content] == ['text']
    env = json.loads(content[0]['text'])
    assert content[0]['text'] == json.dumps(env, sort_keys=True)  # the CLI's serialization
    assert reply['result']['isError'] is (not env['ok'])
    assert 'structuredContent' not in reply['result']  # no tool declares an outputSchema
    return env


# handshake

def test_initialize_answers_the_version_capabilities_and_instructions():
    (r,), _ = session([INIT])
    assert r['jsonrpc'] == '2.0' and r['id'] == 0
    res = r['result']
    assert res['protocolVersion'] == '2025-06-18'
    assert res['capabilities'] == {'tools': {'listChanged': False},
                                   'resources': {'subscribe': False, 'listChanged': False},
                                   'prompts': {'listChanged': False}}
    assert res['serverInfo'] == {'name': 'rtl8814au', 'version': __version__}
    # the MCP entry, its frontmatter aside (one source, no copy), then one line on this server
    assert res['instructions'] == entry_body() + '\n\nThis server: the full profile; a call that names no ' \
        'timeout_ms runs for at most the server default %d ms.' % ops.DEFAULT_TIMEOUT_MS


@pytest.mark.parametrize('asked,got', [('2025-06-18', '2025-06-18'), ('2025-03-26', '2025-03-26'),
                                       ('2024-11-05', '2024-11-05'), ('2099-01-01', '2025-06-18'),
                                       ('1.0', '2025-06-18')])
def test_the_version_is_the_clients_when_supported_else_the_latest(asked, got):
    (r,), _ = session([req(0, 'initialize', {'protocolVersion': asked, 'capabilities': {}})])
    assert r['result']['protocolVersion'] == got


def test_initialize_without_a_version_is_bad_params():
    (r,), _ = session([req(0, 'initialize', {'capabilities': {}})])
    assert r['error']['code'] == -32602


def test_ping_and_the_initialized_notification():
    replies, _ = session([INIT, {'jsonrpc': '2.0', 'method': 'notifications/initialized'}, req('p', 'ping')])
    assert [r['id'] for r in replies] == [0, 'p']
    assert replies[1]['result'] == {}


# tools

def test_the_full_tools_list_is_the_export_byte_for_byte_then_the_meta_tools():
    replies, t = session([INIT, req(1, 'tools/list')])
    tools = replies[1]['result']['tools'][:-3]
    assert replies[1]['result']['tools'][-3:] == meta.tools()
    assert tools == export.tools(M, 'mcp')
    assert json.dumps(tools, sort_keys=True) == json.dumps(export.tools(M, 'mcp'), sort_keys=True)
    out = io.StringIO()
    assert cli.main(['tools', '--format', 'mcp'], caller=ops.Caller(M, ops.REGISTRY, fake.FakeTransport()),
                    stdout=out) == 0
    assert json.dumps(tools, sort_keys=True) + '\n' == out.getvalue()
    # every op this build implements, in catalog order, and nothing read the kernel to list them
    assert [x['name'] for x in tools] == [export.tool_name(m['name']) for m in M.catalog['methods']
                                          if m['name'] in ops.REGISTRY.ops]
    assert t.calls == []


def test_each_tool_carries_the_annotations_of_its_safety_class():
    # a client that asks before a destructive call (MCP: destructiveHint, default true) asks only for the guarded
    # classes; a read is read-only; the idempotency is the catalog's
    for t in export.tools(M, 'mcp'):
        m = M.methods[next(n for n in M.methods if export.tool_name(n) == t['name'])]
        safety = m['x-safety']
        assert t['annotations'] == {'readOnlyHint': safety == 'read' and not m.get('x-effects'),
                                    'destructiveHint': safety in ops.GUARDED,
                                    'idempotentHint': bool(m['x-idempotent']),
                                    'openWorldHint': safety == 'transmit'}, t['name']
    for fmt in ('anthropic', 'openai'):
        assert all('annotations' not in json.dumps(t) for t in export.tools(M, fmt))


def test_a_server_timeout_is_the_default_its_instructions_state_and_its_calls_take():
    replies, _ = session([INIT, req(1, 'tools/list')], timeout_ms=45000)
    assert 'default 45000 ms' in replies[0]['result']['instructions']
    for tool in replies[1]['result']['tools'][:-3]:  # no tool states it: the head stays byte-stable
        assert tool['inputSchema']['properties']['timeout_ms']['description'] == export.MCP_TIMEOUT_TEXT
    assert replies[1]['result']['tools'] == export.tools(M, 'mcp') + meta.tools()
    seen = []

    class Spy(ops.Caller):
        def call(self, op, args=None, **kw):
            seen.append(kw.get('timeout_ms'))
            return ops.Caller.call(self, op, args, **kw)
    s = mcp.Server(Spy(M, ops.REGISTRY, fake.FakeTransport()), timeout_ms=45000)
    s.handle(call('rtl8814au_driver_identity'))
    s.handle(call('rtl8814au_driver_identity', {'timeout_ms': 7}))
    assert seen == [45000, 7]
    assert mcp.Server(Spy(M, ops.REGISTRY, fake.FakeTransport())).timeout_ms == ops.DEFAULT_TIMEOUT_MS


def test_a_read_tool_call_answers_the_envelope():
    replies, _ = session([INIT, call('rtl8814au_iface_info', {'ifname': 'wlan0'})])
    env = envelope(replies[1])
    assert env['ok'] is True and env['op'] == 'iface.info' and env['result']['ifname'] == 'wlan0'


def test_a_call_without_arguments_takes_an_empty_object():
    replies, _ = session([INIT, call('rtl8814au_driver_identity')])
    assert envelope(replies[1])['op'] == 'driver.identity'


def test_an_op_error_is_a_tool_error_with_the_envelope():
    replies, _ = session([INIT, call('rtl8814au_iface_info', {'ifname': 'nope0'})])
    env = envelope(replies[1])
    assert replies[1]['result']['isError'] is True and env['error']['code'] == 'not_found'


def test_a_disruptive_op_without_allow_is_refused_and_sends_nothing():
    replies, t = session([INIT, call('rtl8814au_link_set_state', {'ifname': 'wlan0', 'up': False})])
    env = envelope(replies[1])
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert 'allow' in env['error']['message'] and t.sent == []


def test_allow_and_dry_run_are_the_sdks():
    replies, t = session([INIT, call('rtl8814au_link_set_state', {'ifname': 'wlan0', 'up': False, 'dry_run': True})])
    dry = envelope(replies[1])
    assert dry['ok'] is True and dry['would_send'] and t.sent == []
    replies, t = session([INIT, call('rtl8814au_link_set_state', {'ifname': 'wlan0', 'up': False,
                                                                  'allow': ['disruptive']})])
    assert envelope(replies[1])['ok'] is True
    assert t.sent == [{'rtnl': 'set_link', 'ifindex': t.w['ifaces']['wlan0']['ifindex'], 'up': False}]


def test_bad_tool_input_is_the_sdks_refusal():
    replies, t = session([INIT, call('rtl8814au_iface_info', {'ifname': 'wlan0', 'allow': ['disruptive']}),
                          call('rtl8814au_iface_info', {'ifname': 3}, i=2)])
    for r in replies[1:]:
        env = envelope(r)
        assert env['error']['code'] == 'invalid_argument'
    assert t.sent == []


@pytest.mark.parametrize('params', [{'name': 'rtl8814au_no_such'}, {'name': 3}, {},
                                    {'name': 'rtl8814au_driver_identity', 'arguments': [1]},
                                    {'name': 'rtl8814au_driver_identity', 'arguments': 'x'}])
def test_a_call_naming_no_tool_or_without_an_arguments_object_is_bad_params(params):
    replies, t = session([INIT, req(1, 'tools/call', params)])
    assert replies[1]['error']['code'] == -32602 and t.sent == []


def test_a_pending_op_has_no_tool():
    pending = [m['name'] for m in M.catalog['methods'] if m['name'] not in ops.REGISTRY.ops]
    for op in pending:
        replies, _ = session([INIT, call(export.tool_name(op))])
        assert replies[1]['error']['code'] == -32602


def test_an_op_the_host_refuses_answers_the_sdks_refusal():
    # the tool stays listed whatever this process may do; the SDK's own refusal comes back as the envelope
    s = mcp.Server(ops.Caller(M, ops.REGISTRY, fake.FakeTransport(fake.world(caps=()))), profile='full')
    env = envelope(s.handle(call('rtl8814au_link_set_state', {'ifname': 'wlan0', 'up': False,
                                                              'allow': ['disruptive']})))
    assert env['ok'] is False and env['error']['code'] == 'permission'


NOISY = r'''
import os, sys
from rtl8814au import cli, export
real = export.dispatch
def noisy(*a, **kw):
    print('stray text from inside an op')
    sys.stdout.flush()
    os.write(1, b'stray bytes on fd 1\n')
    return real(*a, **kw)
export.dispatch = noisy
sys.exit(cli.main(['mcp', '--profile', 'full']))
'''


def spawn(argv, lines):
    env = dict(os.environ, PYTHONPATH=SRC, PYTHONDONTWRITEBYTECODE='1')
    return subprocess.run([sys.executable] + argv, input=b''.join(json.dumps(x).encode() + b'\n' for x in lines),
                          capture_output=True, env=env, cwd=os.path.dirname(ROOT), timeout=120)


def test_nothing_an_op_prints_reaches_the_protocol_stream():
    p = spawn(['-c', NOISY], [INIT, call('rtl8814au_manifest_get')])
    assert p.returncode == 0, p.stderr
    replies = [json.loads(x) for x in p.stdout.splitlines()]
    assert envelope(replies[1])['op'] == 'manifest.get'
    assert b'stray text from inside an op' in p.stderr and b'stray bytes on fd 1' in p.stderr


# JSON-RPC framing

def test_malformed_json_is_a_parse_error_with_a_null_id():
    replies, _ = session([b'{"jsonrpc": "2.0", "id": 1, "method": ', b'\xff\xfe', req(2, 'ping')])
    assert [(r['id'], r.get('error', {}).get('code')) for r in replies] == [(None, -32700), (None, -32700), (2, None)]


@pytest.mark.parametrize('msg', [[req(1, 'ping')], 'ping', 3, {'id': 1, 'method': 'ping'},
                                 {'jsonrpc': '1.0', 'id': 1, 'method': 'ping'},
                                 {'jsonrpc': '2.0', 'id': 1, 'method': 7},
                                 {'jsonrpc': '2.0', 'id': None, 'method': 'ping'},
                                 {'jsonrpc': '2.0', 'id': True, 'method': 'ping'},
                                 {'jsonrpc': '2.0', 'id': 1.5, 'method': 'ping'}])
def test_an_invalid_request_is_answered_invalid_request(msg):
    (r,), _ = session([msg])
    assert r['error']['code'] == -32600


def test_an_unknown_method_is_method_not_found():
    (r,), _ = session([req(5, 'sampling/createMessage')])
    assert r['id'] == 5 and r['error']['code'] == -32601


@pytest.mark.parametrize('params', [[1, 2], 'x'])
def test_params_that_are_not_an_object_are_bad_params(params):
    (r,), _ = session([req(1, 'tools/list', params)])
    assert r['error']['code'] == -32602


def test_no_reply_to_a_notification_or_a_response():
    replies, _ = session([{'jsonrpc': '2.0', 'method': 'notifications/roots/list_changed'},
                          {'jsonrpc': '2.0', 'method': 'no/such/notification'},
                          {'jsonrpc': '2.0', 'method': 'tools/list'},
                          {'jsonrpc': '2.0', 'id': 9, 'result': {}},
                          b'', b'   ', req(1, 'ping')])
    assert [r['id'] for r in replies] == [1]


def test_one_compact_line_per_reply():
    s, _ = server()
    out = io.BytesIO()
    s.serve(io.BytesIO(json.dumps(INIT).encode() + b'\n' + json.dumps(req(1, 'resources/read', {
        'uri': mcp.SOURCE.default().first_uri()})).encode() + b'\n'), out)
    lines = out.getvalue().split(b'\n')
    assert lines[-1] == b'' and len(lines) == 3 and all(json.loads(x) for x in lines[:-1])


def test_a_closed_output_ends_the_server_quietly():
    class Closed(io.BytesIO):
        def write(self, b):
            raise BrokenPipeError(32, 'Broken pipe')
    s, _ = server()
    assert s.serve(io.BytesIO(json.dumps(INIT).encode() + b'\n' + json.dumps(req(1, 'ping')).encode() + b'\n'),
                   Closed()) == 0


# resources

SKILL = os.path.join(ROOT, 'skills', 'rtl8814au')
MCP_ENTRY = os.path.join(ROOT, 'skills', 'rtl8814au-mcp')
# The references of the SDK alone: the MCP entry never serves them.
SDK_ONLY = ('install', 'cli', 'object-api', 'llm-harness', 'mcp')


def entry_body():
    with open(os.path.join(MCP_ENTRY, 'SKILL.md'), encoding='utf-8') as f:
        text = f.read()
    assert text.startswith('---\n')
    return text.split('\n---\n', 1)[1].strip('\n')


def docs():
    """(uri, path, manifest entry) of every file the default source serves: the MCP entry's SKILL.md first, then
    each reference skills/rtl8814au-mcp/manifest.json lists, by name, read from the skill tree (skills/rtl8814au)."""
    with open(os.path.join(MCP_ENTRY, 'manifest.json'), encoding='utf-8') as f:
        files = json.load(f)['files']
    out = [('rtl8814au://skill', os.path.join(MCP_ENTRY, 'SKILL.md'), files.pop('SKILL.md'))]
    out += [('rtl8814au://skill/references/' + rel[len('references/'):-3], os.path.join(SKILL, rel), files[rel])
            for rel in sorted(files)]
    return out


def test_the_default_source_is_the_mcp_entry():
    assert mcp.SOURCE is mcp.SkillSource
    assert mcp.SOURCE.default().first_uri() == 'rtl8814au://skill'


def test_the_served_set_is_the_mcp_manifest_and_no_sdk_only_reference():
    replies, _ = session([INIT, req(1, 'resources/list')] +
                         [req(2 + i, 'resources/read', {'uri': 'rtl8814au://skill/references/' + n})
                          for i, n in enumerate(SDK_ONLY)])
    with open(os.path.join(MCP_ENTRY, 'manifest.json'), encoding='utf-8') as f:
        listed = sorted(json.load(f)['files'])
    with open(os.path.join(SKILL, 'manifest.json'), encoding='utf-8') as f:
        sdk = json.load(f)['files']
    served = [r['uri'] for r in replies[1]['result']['resources'] if r['uri'] != mcp.OPS_URI]
    assert sorted(served) == sorted('rtl8814au://skill' if p == 'SKILL.md' else
                                    'rtl8814au://skill/references/' + p[len('references/'):-3] for p in listed)
    # every reference of the skill but the SDK-only ones, and none of those
    assert listed == sorted(['SKILL.md'] + [p for p in sdk if p.startswith('references/') and
                                            p[len('references/'):-3] not in SDK_ONLY])
    for r in replies[2:]:
        assert r['error']['code'] == mcp.RESOURCE_NOT_FOUND, r
    # the served SKILL.md is the MCP entry's, not the SDK skill's
    assert replies[1]['result']['resources'][0]['_meta']['version'] != sdk['SKILL.md']['version']


def test_the_skill_files_are_listed_in_order():
    replies, _ = session([INIT, req(1, 'resources/list')])
    got = replies[1]['result']['resources']
    assert got[-1]['uri'] == mcp.OPS_URI  # the op list follows the skill
    got = got[:-1]
    assert [(r['uri'], r['name']) for r in got] == [(u, u.rsplit('/', 1)[1] if '/references/' in u else 'SKILL')
                                                    for u, _, _ in docs()]
    for r, (_, path, entry) in zip(got, docs()):
        with open(path, 'rb') as f:
            data = f.read()
        assert r['mimeType'] == 'text/markdown' and r['size'] == len(data)
        assert r['_meta'] == {'version': entry['version'], 'updated_at': entry['updated_at']}
        assert entry['version'] == hashlib.sha256(data).hexdigest()[:16], path  # the manifest is current
        assert r['title'] and not r['title'].startswith('#')


def test_a_doc_reads_byte_for_byte():
    for i, (uri, path, _) in enumerate(docs()):
        replies, _ = session([INIT, req(1, 'resources/read', {'uri': uri})])
        (c,) = replies[1]['result']['contents']
        with open(path, 'rb') as f:
            assert c['text'].encode('utf-8') == f.read()
        assert c['uri'] == uri and c['mimeType'] == 'text/markdown'


def test_an_unknown_resource_names_the_known_ones():
    bad = 'rtl8814au://skill/references/../../etc/passwd'
    replies, _ = session([INIT, req(1, 'resources/read', {'uri': bad}),
                          req(2, 'resources/read', {}), req(3, 'resources/templates/list')])
    e = replies[1]['error']
    assert e['code'] == -32002 and e['data']['uri'] == bad
    assert 'rtl8814au://skill/references/index' in e['message']
    assert replies[2]['error']['code'] == -32602
    assert replies[3]['result'] == {'resourceTemplates': mcp.SOURCE.default().templates() + [mcp.SEARCH_TEMPLATE]}


def skill_tree(tmp_path):
    """A skill tree to contract 3.2: SKILL.md, flat references, manifest.json listing them."""
    root = tmp_path / 'skill'
    (root / 'references').mkdir(parents=True)
    files = {'SKILL.md': b'---\nname: rtl8814au\n---\n# The skill\n', 'references/index.md': b'# Index\n',
             'references/op-iface.info.md': b'# iface.info\n', 'references/schema-Envelope.md': b'# Envelope\n'}
    for rel, data in files.items():
        (root / rel).write_bytes(data)
    (root / 'references' / 'unlisted.md').write_bytes(b'# not in the manifest\n')
    man = {'skill': 'rtl8814au', 'version': '0123456789abcdef',
           'files': dict((rel, {'version': hashlib.sha256(d).hexdigest()[:16], 'updated_at': '2026-12-11T00:00:00Z'})
                         for rel, d in files.items())}
    (root / 'manifest.json').write_text(json.dumps(man))
    return root, files, man


def test_the_skill_source_serves_exactly_the_manifests_files(tmp_path):
    root, files, man = skill_tree(tmp_path)
    src = mcp.SkillSource(str(root))
    uris = [r['uri'] for r in src.resources()]
    assert uris == ['rtl8814au://skill', 'rtl8814au://skill/references/index',
                    'rtl8814au://skill/references/op-iface.info', 'rtl8814au://skill/references/schema-Envelope']
    assert src.first_uri() == 'rtl8814au://skill' and src.instructions() == '# The skill'
    for r in src.resources():
        rel = 'SKILL.md' if r['uri'] == 'rtl8814au://skill' else 'references/%s.md' % r['uri'].rsplit('/', 1)[1]
        assert r['_meta'] == man['files'][rel]
        (c,) = src.read(r['uri'])
        assert c['text'].encode() == files[rel] and c['_meta'] == man['files'][rel]
    assert src.templates() == [{'uriTemplate': 'rtl8814au://skill/references/{name}', 'name': 'reference',
                                'mimeType': 'text/markdown',
                                'description': src.templates()[0]['description']}]
    with pytest.raises(mcp.RpcError) as e:
        src.read('rtl8814au://skill/references/unlisted')
    assert e.value.code == -32002


def test_an_entry_reads_its_references_from_the_tree_that_holds_them(tmp_path):
    root, files, man = skill_tree(tmp_path)
    entry = tmp_path / 'entry'
    entry.mkdir()
    (entry / 'SKILL.md').write_bytes(b'---\nname: rtl8814au-mcp\n---\n\n# The entry\n')
    man['files']['SKILL.md'] = {'version': '1' * 16, 'updated_at': '2026-12-11T00:00:00Z'}
    (entry / 'manifest.json').write_text(json.dumps(man))
    src = mcp.SkillSource(str(entry), str(root))
    assert src.instructions() == '# The entry'
    assert src.read('rtl8814au://skill')[0]['text'] == '---\nname: rtl8814au-mcp\n---\n\n# The entry\n'
    (c,) = src.read('rtl8814au://skill/references/op-iface.info')
    assert c['text'].encode() == files['references/op-iface.info.md']


def test_a_skill_manifest_outside_the_contract_is_refused(tmp_path):
    root, _, man = skill_tree(tmp_path)
    man['files']['references/sub/x.md'] = {'version': '0' * 16, 'updated_at': '2026-12-11T00:00:00Z'}
    (root / 'manifest.json').write_text(json.dumps(man))
    with pytest.raises(ValueError):
        mcp.SkillSource(str(root))


def test_the_server_serves_whichever_source_it_is_given(tmp_path):
    root, _, _ = skill_tree(tmp_path)
    s = mcp.Server(ops.Caller(M, ops.REGISTRY, fake.FakeTransport()), source=mcp.SkillSource(str(root)))
    r = s.handle(INIT)
    assert r['result']['instructions'].startswith('# The skill\n\nThis server: the core profile;')
    assert s.handle(req(1, 'resources/list'))['result']['resources'][0]['uri'] == 'rtl8814au://skill'


# the search resource: the resource form of rtl8814au_find

def search_uri(q=None):
    return mcp.SEARCH_URI + ('' if q is None else '?q=' + q)


def find_text(s, q):
    """The text a tools/call of rtl8814au_find answers for Q (the envelope as the server writes it)."""
    return s.handle(call(meta.FIND, {'q': q}))['result']['content'][0]['text']


def test_reading_the_search_resource_answers_the_find_tool_byte_for_byte():
    s, _ = server()
    for q in ('scan', 'set the tx power', 'no such words at all'):
        r = s.handle(req(1, 'resources/read', {'uri': search_uri(q)}))
        (c,) = r['result']['contents']
        assert c['uri'] == search_uri(q) and c['mimeType'] == 'application/json'
        assert c['text'] == find_text(s, q)  # the same envelope, the same bytes, the same order of hits
        assert c['_meta']['version'] == hashlib.sha256(c['text'].encode('utf-8')).hexdigest()[:16]
    env = json.loads(s.handle(req(1, 'resources/read', {'uri': search_uri('scan')}))['result']['contents'][0]['text'])
    assert env['ok'] is True and env['result']['ranking'] == 'lexical'
    for hit in env['result']['hits']:
        assert set(hit) == {'op', 'signature', 'safety', 'how'}
        assert hit['how'] == meta.PASSAGE(M, hit['op'])  # the same passage the tool answers


def test_every_op_is_findable_through_the_search_resource():
    s, _ = server()
    for op in [m['name'] for m in M.catalog['methods'] if m['name'] in ops.REGISTRY.ops]:
        r = s.handle(req(1, 'resources/read', {'uri': search_uri(op)}))
        hits = json.loads(r['result']['contents'][0]['text'])['result']['hits']
        assert hits[0]['op'] == op
        assert hits[0]['signature'] == M.methods[op]['x-signature']


def test_the_skill_docs_name_the_search_template():
    for path in (os.path.join(SKILL, 'references', 'mcp.md'),
                 os.path.join(ROOT, 'plugin', 'skills', 'rtl8814au', 'references', 'mcp.md')):
        with open(path, encoding='utf-8') as f:
            assert 'rtl8814au://skill/search?q=' in f.read(), path
    # The MCP entry's SKILL.md holds at most 2048 bytes (rule C14) and the server's instructions are that file, so
    # the template is documented in the reference, not the entry; the entry's manifest still matches its bytes.
    with open(os.path.join(MCP_ENTRY, 'manifest.json'), encoding='utf-8') as f:
        files = json.load(f)['files']
    with open(os.path.join(MCP_ENTRY, 'SKILL.md'), 'rb') as f:
        skill_md = f.read()
    assert len(skill_md) <= 2048
    assert files['SKILL.md']['version'] == hashlib.sha256(skill_md).hexdigest()[:16]


def test_the_search_template_is_listed():
    replies, _ = session([INIT, req(1, 'resources/templates/list')])
    templates = replies[1]['result']['resourceTemplates']
    assert templates[-1] == mcp.SEARCH_TEMPLATE
    assert templates[:-1] == mcp.SOURCE.default().templates()
    assert mcp.SEARCH_TEMPLATE['uriTemplate'] == 'rtl8814au://skill/search{?q}'
    assert mcp.SEARCH_TEMPLATE['description']
    for word in ('q', 'rtl8814au_find'):
        assert word in mcp.SEARCH_TEMPLATE['description']
    assert mcp.SEARCH_TEMPLATE['mimeType'] == 'application/json'


def test_the_search_resource_refuses_a_missing_or_empty_q():
    for uri in (search_uri(), mcp.SEARCH_URI + '?', search_uri(''), search_uri('%20'), mcp.SEARCH_URI + '?q'):
        replies, _ = session([INIT, req(1, 'resources/read', {'uri': uri})])
        e = replies[1]['error']
        assert e['code'] == -32602, (uri, e)
        assert 'rtl8814au://skill/search?q=' in e['message'] and e['data']['uri'] == uri


def test_an_unknown_search_parameter_is_refused_naming_the_fix():
    replies, _ = session([INIT, req(1, 'resources/read', {'uri': search_uri('scan') + '&limit=2'})])
    e = replies[1]['error']
    assert e['code'] == -32602 and 'limit' in e['message'] and 'q' in e['message']
    assert e['data']['uri'] == search_uri('scan') + '&limit=2'


def test_a_search_query_naming_q_twice_is_refused():
    replies, _ = session([INIT, req(1, 'resources/read', {'uri': mcp.SEARCH_URI + '?q=scan&q=tx'})])
    e = replies[1]['error']
    assert e['code'] == -32602 and 'q' in e['message']


def test_a_broken_percent_encoding_is_refused_naming_the_fix():
    for raw in ('a%zzb', 'a%2', 'a%', '%'):   # every % must open a %XX escape
        uri = search_uri(raw)
        replies, _ = session([INIT, req(1, 'resources/read', {'uri': uri})])
        e = replies[1]['error']
        assert e['code'] == -32602, (uri, e)
        assert 'percent-encoding' in e['message'] and '%20' in e['message']


def test_a_search_query_that_is_not_valid_utf8_once_decoded_is_refused():
    replies, _ = session([INIT, req(1, 'resources/read', {'uri': search_uri('%ff%fe')})])
    e = replies[1]['error']
    assert e['code'] == -32602 and 'UTF-8' in e['message']


def test_the_search_q_is_url_decoded_and_plus_and_percent20_are_spaces():
    s, _ = server()
    want = json.loads(find_text(s, 'set tx power'))
    for uri in (search_uri('set+tx+power'), search_uri('set%20tx%20power'), search_uri('SET+TX+POWER')):
        r = s.handle(req(1, 'resources/read', {'uri': uri}))
        assert json.loads(r['result']['contents'][0]['text']) == want, uri
    # a # encoded inside q is part of q, not a fragment
    want = json.loads(find_text(s, 'scan#x'))
    r = s.handle(req(1, 'resources/read', {'uri': search_uri('scan%23x')}))
    assert json.loads(r['result']['contents'][0]['text']) == want


def test_a_fragment_in_the_search_uri_is_refused_naming_the_fix():
    for uri in (search_uri('scan') + '#x', mcp.SEARCH_URI + '?q=scan#', mcp.SEARCH_URI + '#frag'):
        replies, _ = session([INIT, req(1, 'resources/read', {'uri': uri})])
        e = replies[1]['error']
        assert e['code'] == -32602, (uri, e)
        assert 'fragment' in e['message'] and 'rtl8814au://skill/search?q=' in e['message']
        assert e['data']['uri'] == uri


# the command line and the process

def test_the_mcp_subcommand_refuses_a_bad_timeout_or_an_unknown_option():
    for argv in (['mcp', '--timeout-ms', '0'], ['mcp', '--timeout-ms', 'x'], ['mcp', '--safety', 'read'],
                 ['mcp', '--timeout-ms']):
        out = io.StringIO()
        assert cli.main(argv, caller=ops.Caller(M, ops.REGISTRY, fake.FakeTransport()), stdout=out) == 2
        assert json.loads(out.getvalue())['error']['code'] == 'invalid_argument'


def test_the_process_answers_each_line_as_it_comes():
    """A client waits for each answer before it sends the next message: no answer may wait for more input."""
    import threading
    env = dict(os.environ, PYTHONPATH=SRC, PYTHONDONTWRITEBYTECODE='1')
    p = subprocess.Popen([sys.executable, '-m', 'rtl8814au', 'mcp'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, env=env, cwd=os.path.dirname(ROOT))
    killer = threading.Timer(60, p.kill)
    killer.start()
    try:
        for i, msg in enumerate([INIT, req(1, 'ping'), req(2, 'tools/list')]):
            p.stdin.write(json.dumps(msg).encode() + b'\n')
            p.stdin.flush()
            assert json.loads(p.stdout.readline())['id'] == i
        p.stdin.close()
        assert p.wait() == 0
    finally:
        killer.cancel()
        p.kill()
        p.stdout.close()


def test_the_server_process_over_stdio():
    """python -m rtl8814au mcp as a client spawns it: kernel-free calls only, so it runs on any host."""
    lines = [INIT, {'jsonrpc': '2.0', 'method': 'notifications/initialized'}, req(1, 'tools/list'),
             req(2, 'resources/list'), req(3, 'resources/read', {'uri': 'rtl8814au://skill'}),
             call('rtl8814au_manifest_get', i=4), req(5, 'ping')]
    p = spawn(['-m', 'rtl8814au', 'mcp', '--profile', 'full', '--timeout-ms', '40000'], lines)
    assert p.returncode == 0, p.stderr
    replies = [json.loads(x) for x in p.stdout.splitlines()]
    assert [r['id'] for r in replies] == [0, 1, 2, 3, 4, 5]
    assert replies[1]['result']['tools'] == export.tools(M, 'mcp') + meta.tools()
    assert 'default 40000 ms' in replies[0]['result']['instructions']
    assert replies[2]['result']['resources'][0]['uri'] == 'rtl8814au://skill'
    with open(os.path.join(MCP_ENTRY, 'SKILL.md'), 'rb') as f:
        assert replies[3]['result']['contents'][0]['text'].encode() == f.read()
    env4 = envelope(replies[4])
    assert env4['ok'] is True and env4['result']['rtw_api'] == M.rtw_api


# prompts: the session prime and the handoff

def prime_of(w=None):
    from rtl8814au import prime
    return prime.prime(ops.Caller(M, ops.REGISTRY, fake.FakeTransport(w)))


def prompt(name, arguments=None, i=1):
    p = {} if name is None else {'name': name}
    if arguments is not None:
        p['arguments'] = arguments
    return req(i, 'prompts/get', p)


def test_prompts_list_names_start_session_and_handoff():
    (r,), _ = session([req(1, 'prompts/list')])
    listed = r['result']['prompts']
    assert [p['name'] for p in listed] == ['start-session', 'handoff']
    assert all(isinstance(p['description'], str) and p['description'] for p in listed)
    assert 'arguments' not in listed[0]
    assert listed[1]['arguments'] == [{'name': 'note', 'description': 'what the next agent must know',
                                       'required': False}]


def test_start_session_is_the_prime_block_then_the_discover_first_line():
    (r,), _ = session([prompt('start-session')])
    res = r['result']
    assert isinstance(res['description'], str) and res['description']
    assert res['messages'] == [{'role': 'user', 'content': {
        'type': 'text', 'text': prime_of() + mcp.START_SESSION_LINE + '\n'}}]
    assert mcp.START_SESSION_LINE == "Discover first, as the server's instructions say."


def test_the_start_session_text_fits_the_prime_budget_in_the_worst_world():
    from rtl8814au import prime
    w, _, _ = fake.with_second_adapter(fake.world(caps=()))
    first = w['ifaces']['wlan0']
    for k in range(20):
        w['ifaces']['wlx%012d' % k] = dict(first, ifindex=1000 + k, mac='02:00:00:00:20:%02x' % k)
    (r,), _ = session([prompt('start-session')], w=w)
    text = r['result']['messages'][0]['content']['text']
    assert len(text.encode('utf-8')) <= prime.MAX_BYTES


def test_handoff_asks_for_the_handoff_with_the_prime_and_the_note():
    (r, r2), _ = session([prompt('handoff', {'note': 'x'}), prompt('handoff', i=2)])
    ask = ('Write a handoff for the next agent: what you changed on which interface, what you left running, and '
           'what to restore.')
    assert mcp.HANDOFF_ASK == ask
    assert r['result']['messages'] == [{'role': 'user', 'content': {
        'type': 'text', 'text': ask + '\n\n' + prime_of() + 'note: x\n'}}]
    assert r2['result']['messages'][0]['content']['text'] == ask + '\n\n' + prime_of()


@pytest.mark.parametrize('msg,why', [
    (prompt('handoff', {'note': 3}), 'note'),
    (prompt('nope'), 'nope'),
    (prompt(None), 'name'),
    (prompt('handoff', {'other': 'x'}), 'other'),
    (prompt('start-session', ['x']), 'arguments'),
])
def test_a_bad_prompt_request_is_invalid_params_naming_the_problem(msg, why):
    (r,), _ = session([msg])
    assert r['error']['code'] == mcp.INVALID_PARAMS and why in r['error']['message'], r


def test_the_prompts_leave_the_tools_list_as_it_was():
    (r,), _ = session([req(1, 'tools/list')], profile='core')
    assert hashlib.sha256(mcp.head_bytes(r['result']['tools'])).hexdigest() == CORE_HEAD_SHA256_PIN()


def CORE_HEAD_SHA256_PIN():
    import test_mcp_surface
    return test_mcp_surface.CORE_HEAD_SHA256
