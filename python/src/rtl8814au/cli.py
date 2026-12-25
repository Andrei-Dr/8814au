# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The JSON command line: python -m rtl8814au (or rtl8814au) over call().

  rtl8814au <op> [--args JSON | --<param> VALUE ...] [--<secret>-env NAME] [--dry-run] [--timeout-ms N] [--no-strict]
                 [--allow CLASS ...]
  rtl8814au ops [--available] [--safety CLASS] [--timeout-ms N]
  rtl8814au describe <op>
  rtl8814au tools --format anthropic|openai|mcp [--safety CLASS]
  rtl8814au mcp [--profile core|full] [--timeout-ms N] [--remote TARGET] [--remote-python PATH]
  rtl8814au prime
  rtl8814au serve
  rtl8814au skill --path | --install DIR
  rtl8814au --version

mcp serves the ops as an MCP server on stdin and stdout (mcp.py) until stdin ends: profile core (the default)
lists the discovery ops plus find, describe and do, which reach every op; full lists one tool per op as well.
With --remote TARGET it is the relay (mcp_relay.py): the same server runs here and sends each op over one
long-lived `ssh TARGET PATH -m rtl8814au serve` session to the radio host, which runs only the ops.
serve is the radio-host endpoint the relay sends ops to (serve.py): JSON-RPC over stdin and stdout until stdin
ends; it serves no MCP itself.
prime prints the session prime (prime.py): the discovery calls in one plain-text block, exit 0 even when one of
them answered an error (the block names it). skill --path prints the directory of the skill this install carries;
skill --install DIR copies it into DIR/rtl8814au for a host without MCP, never overwriting (skill.py).
Otherwise stdout is always one JSON document with sorted keys; no prompts, no color. Exit 0: ok; 1: the op answered an
error (the envelope says which); 2: usage (an error envelope with code invalid_argument).
"""
import json
import os
import sys

from . import __url__, __version__, _jsonline, export, manifest
from .errors import Rtl8814auError
from .ops import DEFAULT_TIMEOUT_MS, error_envelope


class Usage(Exception):
    pass


def _emit(out, doc):
    out.write(json.dumps(doc, sort_keys=True) + '\n')


def _caller():
    from . import default_caller
    return default_caller()


def _schema_of(m, schema):
    return export.inline(schema, m.schemas)


def _value(m, name, schema, text):
    s = _schema_of(m, schema)
    if s.get('type') == 'array':
        return [_value(m, name, s.get('items', {}), x) for x in text.split(',') if x != '']
    t = s.get('type')
    if t == 'boolean' or (t is None and s.get('enum') and all(isinstance(e, bool) for e in s['enum'])):
        if text not in ('true', 'false'):
            raise Usage('--%s takes true or false, not %r' % (name, text))
        return text == 'true'
    if t == 'integer' or (t is None and s.get('enum') and all(isinstance(e, int) for e in s['enum'])):
        try:
            return int(text)
        except ValueError:
            raise Usage('--%s takes an integer, not %r' % (name, text))
    return text


def _timeout(text):
    """The value of --timeout-ms: an integer of 1 or more."""
    try:
        v = int(text)
    except ValueError:
        raise Usage('--timeout-ms takes an integer')
    if v < 1:
        raise Usage('--timeout-ms takes an integer of 1 or more')
    return v


def _secret_usage(name):
    flag = '--' + name.replace('_', '-')
    return Usage('%s is a secret: the command line shows it to every process of this host, so the CLI does not take '
                 'it there (nor in --args); give %s-env NAME, the name of an environment variable that holds it'
                 % (flag, flag))


def _op_args(m, method, argv):
    opts = {'dry_run': False, 'strict': True, 'timeout_ms': DEFAULT_TIMEOUT_MS, 'allow': []}
    params = dict((p['name'], p) for p in method['params'])
    secret = set(n for n, p in params.items() if p.get('x-secret'))
    env_flags = dict(('--%s-env' % n.replace('_', '-'), n) for n in secret)
    args, flags, secrets, i = None, {}, {}, 0
    while i < len(argv):
        a = argv[i]
        if a.startswith('--') and '=' in a:  # --name=VALUE: the value never shows in a message
            key, val = a.split('=', 1)
            if key[2:].replace('-', '_') in secret:
                raise _secret_usage(key[2:].replace('-', '_'))
            if not (key in env_flags or key in ('--timeout-ms', '--allow', '--args')
                    or key[2:].replace('-', '_') in params):
                raise Usage('%s: no such option or parameter of %s (describe %s lists them)'
                            % (key, method['name'], method['name']))
            argv = argv[:i] + [key, val] + argv[i + 1:]
            a = key
        if a in env_flags:
            if i + 1 >= len(argv):
                raise Usage('%s needs the name of an environment variable' % a)
            var = argv[i + 1]
            i += 2
            if var not in os.environ:
                # not named: what was typed there may be the secret itself
                raise Usage('%s: the environment has no variable of the name given (not shown: it may be the '
                            'secret itself)' % a)
            secrets[env_flags[a]] = os.environ[var]
            continue
        if a.startswith('--') and a[2:].replace('-', '_') in secret:
            raise _secret_usage(a[2:].replace('-', '_'))
        if a == '--dry-run':
            opts['dry_run'] = True
        elif a == '--no-strict':
            opts['strict'] = False
        elif a in ('--timeout-ms', '--allow', '--args') or (a.startswith('--') and a[2:].replace('-', '_') in params):
            if i + 1 >= len(argv):
                raise Usage('%s needs a value' % a)
            v = argv[i + 1]
            i += 1
            if a == '--timeout-ms':
                try:
                    opts['timeout_ms'] = int(v)
                except ValueError:
                    raise Usage('--timeout-ms takes an integer')
            elif a == '--allow':
                opts['allow'].append(v)
            elif a == '--args':
                try:
                    args = _jsonline.loads(v)
                except ValueError as e:
                    raise Usage('--args is not JSON: %s' % e)
                if not isinstance(args, dict):
                    raise Usage('--args must be a JSON object')
                for name in sorted(secret & set(args)):
                    raise _secret_usage(name)
            else:
                name = a[2:].replace('-', '_')
                val = _value(m, name, params[name]['schema'], v)
                if isinstance(val, list) and name in flags:
                    flags[name] = flags[name] + val
                else:
                    flags[name] = val
        elif secret and not a.startswith('--'):
            # a stray value of an op that takes a secret may be the secret itself: never shown
            raise Usage('an argument that is not an option (not shown: it may be a secret); %s takes --<param> VALUE '
                        '(describe %s lists them)' % (method['name'], method['name']))
        else:
            raise Usage('%s: no such option or parameter of %s (describe %s lists them)'
                        % (a, method['name'], method['name']))
        i += 1
    if args is not None and flags:
        raise Usage('give the parameters either as --args JSON or as flags, not both')
    out = dict(args if args is not None else flags)
    out.update(secrets)  # a secret from the environment goes beside either form
    return out, opts


def main(argv=None, caller=None, stdout=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    out = stdout or sys.stdout
    try:
        caller = caller or _caller()
        m = caller.m
        if not argv:
            raise Usage('an op, or one of: ops, describe, tools, mcp, prime, skill, --version')
        cmd = argv[0]
        if cmd == '--version':
            _emit(out, {'package': __version__, 'rtw_api': m.rtw_api, 'url': __url__})
            return 0
        if cmd == 'describe':
            if len(argv) != 2 or argv[1] not in m.methods:
                raise Usage('describe takes one op of the catalog')
            _emit(out, export.inline(m.methods[argv[1]], m.schemas))
            return 0
        if cmd == 'tools':
            fmt, safety, rest = None, None, argv[1:]
            while rest:
                if rest[0] == '--format' and len(rest) > 1:
                    fmt, rest = rest[1], rest[2:]
                elif rest[0] == '--safety' and len(rest) > 1:
                    safety, rest = rest[1], rest[2:]
                else:
                    raise Usage('tools takes --format anthropic|openai|mcp [--safety CLASS]')
            if fmt not in export.FORMATS:
                raise Usage('tools --format: one of %s' % ', '.join(export.FORMATS))
            try:
                tools = export.tools(m, fmt, safety)
            except ValueError as e:  # export.tools checks its arguments (a safety class the catalog names)
                raise Usage('tools --%s' % e)
            _emit(out, tools)
            return 0
        if cmd == 'mcp':
            from . import mcp
            timeout_ms, profile, remote, remote_python, rest = DEFAULT_TIMEOUT_MS, 'core', None, None, argv[1:]
            while rest:
                if rest[0] == '--timeout-ms' and len(rest) > 1:
                    timeout_ms, rest = _timeout(rest[1]), rest[2:]
                elif rest[0] == '--profile' and len(rest) > 1 and rest[1] in mcp.PROFILES:
                    profile, rest = rest[1], rest[2:]
                elif rest[0] == '--remote' and len(rest) > 1 and rest[1]:
                    remote, rest = rest[1], rest[2:]
                elif rest[0] == '--remote-python' and len(rest) > 1 and rest[1]:
                    remote_python, rest = rest[1], rest[2:]
                else:
                    raise Usage('mcp takes [--profile %s] [--timeout-ms N] [--remote TARGET] '
                                '[--remote-python PATH]' % '|'.join(mcp.PROFILES))
            if remote is None and remote_python is not None:
                raise Usage('mcp --remote-python needs --remote TARGET')
            if remote is not None and remote.startswith('-'):
                raise Usage('mcp --remote must not start with "-": ssh would read the target as an option of '
                            'its own (an option like -oProxyCommand); give a ssh destination, user@host or host')
            if remote is not None:
                from . import mcp_relay
                return mcp_relay.run(remote, remote_python or mcp_relay.DEFAULT_REMOTE_PYTHON, profile,
                                     timeout_ms)
            return mcp.run(caller, timeout_ms, profile)
        if cmd == 'serve':
            if len(argv) != 1:
                raise Usage('serve takes no argument')
            from . import serve
            return serve.run(caller)
        if cmd == 'skill':
            from . import skill
            rest = argv[1:]
            if rest == ['--path']:
                _emit(out, {'path': skill.skill_dir()})
                return 0
            if len(rest) == 2 and rest[0] == '--install' and rest[1] and not rest[1].startswith('--'):
                try:
                    _emit(out, skill.install(rest[1]))
                except skill.Refused as e:
                    raise Usage('skill --install: %s' % e)
                return 0
            raise Usage('skill takes --path or --install DIR (a skills directory; the skill goes in DIR/rtl8814au)')
        if cmd == 'prime':
            if len(argv) != 1:
                raise Usage('prime takes no argument')
            from . import prime
            out.write(prime.prime(caller))
            return 0
        if cmd == 'ops':
            args, timeout_ms, rest = {}, DEFAULT_TIMEOUT_MS, argv[1:]
            while rest:
                if rest[0] == '--available':
                    args['available_only'], rest = True, rest[1:]
                elif rest[0] == '--safety' and len(rest) > 1:
                    args['safety'], rest = rest[1], rest[2:]
                elif rest[0] == '--timeout-ms' and len(rest) > 1:
                    timeout_ms, rest = _timeout(rest[1]), rest[2:]
                else:
                    raise Usage('ops takes [--available] [--safety CLASS] [--timeout-ms N]')
            # --available reads the loaded module (ops.list), so it takes a timeout as an op does
            env = caller.call('ops.list', args, timeout_ms=timeout_ms)
            _emit(out, env)
            return 0 if env['ok'] else 1
        if cmd not in m.methods:
            raise Usage('%s is not an op of the catalog (ops lists them)' % cmd)
        args, opts = _op_args(m, m.methods[cmd], argv[1:])
        env = caller.call(cmd, args, **opts)
        _emit(out, env)
        return 0 if env['ok'] else 1
    except Usage as e:
        # still an Envelope (invalid_argument, nothing sent); exit 2 tells a usage error from an op's
        _emit(out, error_envelope(manifest.load(), argv[0] if argv else '', Rtl8814auError(
            'invalid_argument', str(e), hint='python -m rtl8814au describe <op> shows an op\'s parameters; '
                                            'python -m rtl8814au ops lists the ops')))
        return 2


if __name__ == '__main__':
    sys.exit(main())
