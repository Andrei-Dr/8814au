# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A param marked x-secret (a passphrase) is never echoed: not by the argument check, the tool export or the CLI."""
import copy
import io
import json

import fake
from rtl8814au import _schema, cli, export, ops
from rtl8814au.manifest import load

SECRET = 'zq7-made-up-passphrase'
SHORT = 'zq7made'  # 7 characters: fails the pattern below


def secret_world():
    """A manifest with x.login (a read on the SDK alone) whose passphrase is x-secret, and a registry running it."""
    m = copy.copy(load())
    meth = dict(m.methods['manifest.get'], name='x.login', params=[
        {'name': 'user', 'required': True, 'schema': {'type': 'string'}},
        {'name': 'passphrase', 'required': True, 'x-secret': True,
         'schema': {'type': 'string', 'pattern': '^[ -~]{8,63}$'}}])
    m.methods = dict(m.methods, **{'x.login': meth})
    reg = ops.Registry()
    got = []
    reg.ops['x.login'] = lambda ctx, **kw: got.append(kw) or {'user': kw['user']}
    return m, reg, got


def caller():
    m, reg, got = secret_world()
    return ops.Caller(m, reg, fake.FakeTransport()), got


def test_redacted_args_hides_only_the_secret_params():
    m, _, _ = secret_world()
    assert ops.secret_params(m.methods['x.login']) == {'passphrase'}
    assert ops.redacted_args(m.methods['x.login'], {'user': 'u', 'passphrase': SECRET}) == {
        'user': 'u', 'passphrase': ops.REDACTED}
    assert ops.REDACTED == '<redacted>'
    assert ops.redacted_args(None, {'passphrase': SECRET}) == {'passphrase': SECRET}  # no method: nothing to know


def test_a_secret_that_fails_its_schema_is_refused_without_its_value():
    c, got = caller()
    for bad in (SHORT, 12345678, [SECRET], {'v': SECRET}):
        env = c.call('x.login', {'user': 'u', 'passphrase': bad})
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
        text = json.dumps(env)
        assert '$.passphrase' in env['error']['message']
        assert SHORT not in text and '12345678' not in text and SECRET not in text, text
    assert got == []


def test_bind_params_names_the_secret_param_but_not_its_value():
    m, _, _ = secret_world()
    _, errs = _schema.bind_params(m.methods['x.login'], {'user': 'u', 'passphrase': SHORT}, m.schemas)
    assert errs and all('passphrase' in e and SHORT not in e for e in errs), errs
    # a param that is not secret still shows its value
    _, errs = _schema.bind_params(m.methods['x.login'], {'user': 5, 'passphrase': SECRET}, m.schemas)
    assert errs == ['$.user: 5 is not of type string'], errs


def test_a_good_secret_reaches_the_op_and_is_absent_from_the_answer():
    c, got = caller()
    env = c.call('x.login', {'user': 'u', 'passphrase': SECRET})
    assert env['ok'] is True and got == [{'user': 'u', 'passphrase': SECRET}]
    assert SECRET not in json.dumps(env)


def test_every_export_format_marks_the_secret_write_only():
    m, _, _ = secret_world()
    meth = m.methods['x.login']
    for schema in (export.input_schema(meth, m.schemas), export.mcp_tool(meth, m.schemas)['inputSchema']):
        p = schema['properties']['passphrase']
        assert p['writeOnly'] is True
        assert 'secret' in p['description'] and 'never' in p['description']
        assert 'writeOnly' not in schema['properties']['user']
    # the mark is an annotation the SDK's own validator accepts
    assert _schema.validate(SECRET, export.input_schema(meth, m.schemas)['properties']['passphrase'], m.schemas) == []


def cli_run(argv, env=None, monkeypatch=None):
    c, got = caller()
    out = io.StringIO()
    if monkeypatch is not None:
        for k, v in (env or {}).items():
            monkeypatch.setenv(k, v)
    rc = cli.main(argv, caller=c, stdout=out)
    return rc, out.getvalue(), got


def test_the_cli_refuses_a_secret_given_on_the_command_line_without_echoing_it():
    rc, out, got = cli_run(['x.login', '--user', 'u', '--passphrase', SECRET])
    assert rc == 2 and got == []
    assert SECRET not in out
    env = json.loads(out)
    assert env['error']['code'] == 'invalid_argument'
    assert '--passphrase-env' in env['error']['message']


def test_the_cli_refuses_a_secret_inside_args_json_without_echoing_it():
    rc, out, got = cli_run(['x.login', '--args', json.dumps({'user': 'u', 'passphrase': SECRET})])
    assert rc == 2 and got == [] and SECRET not in out
    assert '--passphrase-env' in json.loads(out)['error']['message']


def test_the_cli_reads_a_secret_from_the_environment_variable_it_names(monkeypatch):
    rc, out, got = cli_run(['x.login', '--user', 'u', '--passphrase-env', 'X_LOGIN_PASS'],
                           {'X_LOGIN_PASS': SECRET}, monkeypatch)
    assert rc == 0, out
    assert got == [{'user': 'u', 'passphrase': SECRET}] and SECRET not in out


def test_the_cli_takes_a_secret_from_the_environment_beside_args_json(monkeypatch):
    rc, out, got = cli_run(['x.login', '--args', '{"user": "u"}', '--passphrase-env', 'X_LOGIN_PASS'],
                           {'X_LOGIN_PASS': SECRET}, monkeypatch)
    assert rc == 0, out
    assert got == [{'user': 'u', 'passphrase': SECRET}]


def test_the_cli_refuses_a_missing_environment_variable_without_echoing_its_name(monkeypatch):
    # the name may be the secret itself, typed where its variable's name belongs
    monkeypatch.delenv('X_LOGIN_NOPE', raising=False)
    rc, out, got = cli_run(['x.login', '--user', 'u', '--passphrase-env', 'X_LOGIN_NOPE'])
    assert rc == 2 and got == []
    msg = json.loads(out)['error']['message']
    assert 'X_LOGIN_NOPE' not in out and '--passphrase-env' in msg and 'no variable' in msg


def test_a_secret_that_fails_its_schema_from_the_environment_is_refused_without_its_value(monkeypatch):
    rc, out, got = cli_run(['x.login', '--user', 'u', '--passphrase-env', 'X_LOGIN_PASS'], {'X_LOGIN_PASS': SHORT},
                           monkeypatch)
    assert rc == 1 and got == [] and SHORT not in out
