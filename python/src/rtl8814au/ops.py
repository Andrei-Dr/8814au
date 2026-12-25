# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The op registry and the one call path.

Each op is a function registered with @op("name") under the name of its
method in api/openrpc.json (rule C4 keeps the two sets equal). call() runs,
in order: argument check against the catalog's params, the privilege the
method names, strict mode across API majors, the method's x-requires against
the live module, the method's x-preconditions against the interface's live
state (wrong_state), then the op; nothing is sent before every check passed. A
disruptive, transmit or persistent op runs only when its class is in `allow`. With
dry_run a write op records the requests it would send and sends none. The
answer is always an envelope dict, never an exception.
"""
import errno
import time

from . import _schema
from .discovery import Live
from .errors import Rtl8814auError, from_errno
from .transport import TransportError

CAPS = ('CAP_NET_ADMIN', 'CAP_NET_RAW')
# long enough for the slowest board the SDK supports: on a Raspberry Pi 1 driver.identity takes about 8 s
DEFAULT_TIMEOUT_MS = 30000
# safety classes a caller must allow by name before the op runs (a dry run needs no allow)
GUARDED = ('disruptive', 'transmit', 'persistent')
# How each surface spells a call option, for a hint: the CLI flag, the Python keyword, the tool argument (MCP).
DRY_RUN_SPELLINGS = 'CLI --dry-run, Python dry_run=True, MCP "dry_run": true'


# what every surface shows in place of a param marked x-secret (a passphrase): its value never leaves the call
REDACTED = '<redacted>'


def secret_params(method):
    """The names of METHOD's params marked x-secret."""
    return set(p['name'] for p in (method or {}).get('params', []) if p.get('x-secret'))


def redacted_args(method, args):
    """ARGS with the value of each x-secret param of METHOD replaced by REDACTED (a copy)."""
    hide = secret_params(method)
    return dict((k, REDACTED if k in hide else v) for k, v in (args or {}).items())


def allow_spellings(safety):
    """How each surface allows SAFETY, for a hint: the CLI flag, the Python keyword, the tool argument (MCP)."""
    return 'CLI --allow %s, Python allow=[%r], MCP "allow": ["%s"]' % (safety, safety, safety)


class Result(object):
    """What an op returns: the result, and for a set op whether it changed anything and the value before."""

    def __init__(self, value, changed=None, previous=None, warnings=None):
        self.value = value
        self.changed = changed
        self.previous = previous
        self.warnings = list(warnings or [])


class Registry(object):
    def __init__(self):
        self.ops = {}

    def op(self, name):
        def deco(fn):
            if name in self.ops:
                raise ValueError('op %s registered twice' % name)
            self.ops[name] = fn
            return fn
        return deco


REGISTRY = Registry()


def op(name):
    """Register the decorated function as the implementation of catalog method NAME."""
    return REGISTRY.op(name)


# op name -> the check of its bound args that the catalog's schema cannot state (args_check)
ARGS_CHECKS = {}


def args_check(*names):
    """Register the decorated function, f(op, bound args), as the check of catalog methods NAMES that reads
    nothing but the args: it raises Rtl8814auError for args the op refuses, and answers what it computed from
    them (or None). bind_call runs it, so every caller (Caller.call, and the relay on the args it sends) refuses
    those args before the op runs and before any file step, in the same words, and takes what it computed from
    there: the op reads it as ctx.checked, so no input is parsed twice. One check per op: an op's refusals that
    read only its args belong in it."""
    def deco(fn):
        for name in names:
            if name in ARGS_CHECKS:
                raise ValueError('args check of %s registered twice' % name)
            ARGS_CHECKS[name] = fn
        return fn
    return deco


def allow_clause(manifest, name):
    """', which is SAFETY: allow it (...)' when op NAME is guarded, else '': the tail of a hint that names it."""
    safety = manifest.methods[name]['x-safety']
    return ', which is %s: allow it (%s)' % (safety, allow_spellings(safety)) if safety in GUARDED else ''


class _Deadline(object):
    """The transport as an op sees it: every kernel call first checks the op's deadline, so an op past its
    timeout_ms sends nothing more and answers timeout. A call already in the kernel is not interrupted."""

    def __init__(self, transport, deadline, timeout_ms, sent):
        self._t = transport
        self._deadline = deadline
        self._timeout_ms = timeout_ms
        self._sent = sent  # the writes already sent (Context.sent), named by a timeout

    def __getattr__(self, name):
        fn = getattr(self._t, name)
        if not callable(fn):
            return fn

        def checked(*a, **kw):
            if time.monotonic() > self._deadline:
                done = ('; %s was sent before it' % ', '.join(r.get('cmd') or r.get('msg') or r['kind']
                                                               for r in self._sent)) if self._sent else ''
                raise Rtl8814auError('timeout', 'the op ran past its timeout of %d ms; nothing more was sent%s'
                                     % (self._timeout_ms, done), retryable=True,
                                     hint='retry (every write op is idempotent), or give the op more time '
                                     '(timeout_ms, --timeout-ms)')
            return fn(*a, **kw)
        return checked


NOT_BUILT = ('not implemented in this SDK build: the catalog lists it ahead of its code (api/pending.json); '
             'nothing was sent')


def error_envelope(manifest, op, err):
    """The Envelope of ERR (an Rtl8814auError) for OP when no call reached the module (usage, an unknown tool)."""
    return {'ok': False, 'op': op, 'api': {'sdk': manifest.rtw_api, 'driver': None, 'match': None},
            'error': err.to_json()}


class Context(object):
    def __init__(self, manifest, transport, dry_run, timeout_ms, registry=None, checked=None):
        self.manifest = manifest
        self.checked = checked  # what the op's own check of its args computed from them (args_check), or None
        self.registry = registry if registry is not None else REGISTRY
        self.deadline = time.monotonic() + timeout_ms / 1000.0
        self.sent = []          # the writes sent so far (a timeout names them)
        self.in_flight = None   # the write being sent (a kernel error names it as its transport)
        self.transport = _Deadline(transport, self.deadline, timeout_ms, self.sent)
        self.warnings = []
        self.live = Live(self.transport, manifest, self.warnings)
        self.dry_run = dry_run
        self.would_send = []

    def write(self, kind, request, thunk):
        """Run the write THUNK, or under dry_run only record REQUEST (a JSON description of it)."""
        req = dict(request)
        req['kind'] = kind
        if self.dry_run:
            self.would_send.append(req)
            return None
        self.in_flight = req
        try:
            out = thunk()
        finally:
            # sent or failed half way, the kernel's state may have moved: the next read of an interface is fresh
            self.live.forget()
        self.sent.append(req)
        self.in_flight = None
        return out

    def nl80211(self, cmd, attrs):
        """An nl80211 write (set, new, del)."""
        return self.write('nl80211', {'cmd': cmd, 'attrs': attrs},
                          lambda: self.transport.nl80211(cmd, attrs))


def on_module(method):
    """True for an op that acts on no interface or adapter (params.set): its x-requires are of the loaded module
    itself, so they are judged without a wiphy."""
    return not set(p['name'] for p in method.get('params', [])) & {'ifname', 'adapter'}


def _target(live, args):
    """(wiphy, ifname) an op acts on, from its ifname or adapter argument; (None, None) when there is none or
    the interface is missing (the op itself then answers)."""
    if args.get('ifname'):
        if args['ifname'] not in live.ifaces():
            return None, None
        return live.iface(args['ifname'])['wiphy'], args['ifname']
    if args.get('adapter'):
        return live.adapter(args['adapter']), None
    return None, None


def bind_call(m, op, method, args, *, dry_run=False, strict=True, timeout_ms=DEFAULT_TIMEOUT_MS, allow=()):
    """The checks of a call of OP (METHOD, of the catalog M) that read nothing but its ARGS and options, in the
    order Caller.call makes them, before its op runs: (the bound args (a null for an optional param is the param
    left out, the catalog's defaults filled in), what the op's own check of its args computed from them), or
    Rtl8814auError invalid_argument; the op's own check of its args (args_check) runs last. The relay makes the
    same checks with this same function on the args and options it sends, so it holds a radio host to the
    arguments that host binds, and takes no file step for a call that host refuses here."""
    bound, errs = _schema.bind_params(method, args, m.schemas)
    if errs:
        raise Rtl8814auError('invalid_argument', '; '.join(errs),
                             hint='describe %s shows its parameters' % op)
    if isinstance(timeout_ms, bool) or not isinstance(timeout_ms, int) or timeout_ms < 1:
        raise Rtl8814auError('invalid_argument', 'timeout_ms must be an integer of 1 or more, not %r'
                             % (timeout_ms,), hint='the default is %d' % DEFAULT_TIMEOUT_MS)
    if not isinstance(dry_run, bool):
        raise Rtl8814auError('invalid_argument', 'dry_run must be True or False, not %r' % (dry_run,),
                             hint='dry_run=True records the requests and sends none')
    if not isinstance(allow, (list, tuple)) or not all(isinstance(a, str) for a in allow):
        raise Rtl8814auError('invalid_argument', 'allow must be a list of safety class names, not %r'
                             % (allow,), hint='allow takes %s' % ', '.join(GUARDED))
    bad = [a for a in allow if a not in GUARDED]
    if bad:
        raise Rtl8814auError('invalid_argument', 'allow names no safety class that needs it: %s' % ', '.join(bad),
                             hint='allow takes %s' % ', '.join(GUARDED))
    safety = method['x-safety']
    if safety in GUARDED and safety not in allow and not dry_run:
        raise Rtl8814auError('invalid_argument',
                             '%s is %s: it runs only when the call allows %s (nothing was sent)'
                             % (op, safety, safety),
                             hint='allow it (%s), or try it first as a dry run (%s)'
                             % (allow_spellings(safety), DRY_RUN_SPELLINGS))
    check = ARGS_CHECKS.get(op)
    # last: every check above keeps the words it answered before
    return bound, (check(op, bound) if check is not None else None)


class Caller(object):
    def __init__(self, manifest, registry, transport):
        self.m = manifest
        self.reg = registry
        self.t = transport

    def call(self, op, args=None, *, dry_run=False, strict=True, timeout_ms=DEFAULT_TIMEOUT_MS, allow=()):
        ctx = None
        method = self.m.methods.get(op)
        try:
            if method is None:
                raise Rtl8814auError('invalid_argument', 'no op %r' % op, hint='ops.list names every op')
            if op not in self.reg.ops:
                raise Rtl8814auError('unavailable', '%s is %s' % (op, NOT_BUILT),
                                     hint='ops.list shows which ops this build runs')
            bound, checked = bind_call(self.m, op, method, args, dry_run=dry_run, timeout_ms=timeout_ms,
                                       allow=allow)
            safety = method['x-safety']
            ctx = Context(self.m, self.t, dry_run, timeout_ms, self.reg, checked)
            writes = safety != 'read'
            need = method['x-privilege']
            if need in CAPS and need not in self.t.caps():
                raise Rtl8814auError('permission', '%s needs %s' % (op, need),
                                     hint='run it with %s (or as root)' % need)
            if need == 'root' and self.t.euid() != 0:
                raise Rtl8814auError('permission', '%s needs root (effective uid 0); nothing was sent' % op,
                                     hint='run it as root')
            # an op on the SDK alone (manifest.get) reads nothing of the kernel: it answers on any host
            local = all(t.get('kind') == 'local' for t in method.get('x-transport', []))
            match = None if local else ctx.live.match()
            if match == 'other_major' and writes:
                msg = ('the module was built from API %s, another MAJOR than this SDK\'s %s'
                       % (ctx.live.module()['rtw_api'], self.m.rtw_api))
                if strict:
                    raise Rtl8814auError('drift', msg + ': writes refused',
                                         hint='use the SDK of the module\'s tree, or strict=False')
                ctx.warnings.append(msg + ' (strict mode off)')
            if match == 'absent':
                ctx.warnings.append('the module reports no rtw_api: it is not a build of this tree, so counters '
                                    'and parameters come unlabeled and ops whose needs it cannot prove are refused')
            wiphy, ifname = (None, None) if local else _target(ctx.live, bound)
            # a module that is not loaded has nothing to judge: the op itself answers not_found
            if wiphy is not None or (on_module(method) and method.get('x-requires')
                                     and match not in (None, 'not_loaded')):
                ok, why = ctx.live.evaluate(method, bound, wiphy, ifname)
                if not ok:
                    raise Rtl8814auError('unsupported', why, hint='monitor.profile and ops.list show what holds')
            self._preconditions(op, method, bound, ctx)
            if dry_run and 'file' in method.get('x-effects', []):
                # a read for the radio that creates a file: the dry run names the file and runs nothing
                return {'ok': True, 'op': op, 'api': self._api(ctx), 'result': None, 'warnings': ctx.warnings,
                        'dry_run': True, 'would_send': [{'kind': 'file', 'path': bound['path']}]}
            res = self.reg.ops[op](ctx, **bound)
            if not isinstance(res, Result):
                res = Result(res)
            env = {'ok': True, 'op': op, 'api': self._api(ctx), 'result': res.value,
                   'warnings': ctx.warnings + res.warnings}
            if writes:
                env['changed'] = res.changed
                env['previous'] = res.previous
            if dry_run and writes:
                # nothing happened, so there is no result; changed and previous say what the write would do
                env['result'] = None
                env['dry_run'] = True
                env['would_send'] = ctx.would_send
            return env
        except Rtl8814auError as e:
            return self._error(op, ctx, e)
        except Exception as e:  # last resort: call() answers an envelope, never an exception
            if not isinstance(e, TransportError):
                return self._error(op, ctx, Rtl8814auError('kernel', 'internal error in the SDK: %s: %s'
                                                           % (type(e).__name__, e),
                                                           hint='a bug of the SDK: report it with this message'))
            if e.code is not None:
                err = Rtl8814auError(e.code, e.message, errno=e.errno, extack=e.extack)
            else:
                err = from_errno(e.errno, e.message, extack=e.extack)
            if err.code == 'kernel' and e.errno == errno.EOPNOTSUPP:
                # the module's x-requires held before the request went out (Live.evaluate), so this refusal is a
                # mismatch between the catalog and the driver, not "the driver cannot do this" (unsupported)
                err.hint = ('the module refused %s after its requirements (x-requires) checked out: the catalog and '
                            'the driver disagree; report it with this op and the module\'s rtw_api' % op)
            need = method['x-privilege'] if method else None
            if err.code == 'permission' and need in CAPS and ctx is not None:
                # the privilege gate passed: this is the driver's own refusal, not a missing capability
                err = Rtl8814auError('kernel', e.message, errno=e.errno, extack=e.extack,
                                     hint='the process has %s; the driver refused the request (its log says why)'
                                     % need)
            if e.hint:
                err.hint = e.hint
            if err.transport is None and ctx is not None and ctx.in_flight is not None:
                err.transport = ctx.in_flight
            return self._error(op, ctx, err)

    def _preconditions(self, op, method, args, ctx):
        """The method's x-preconditions against the interface's live state (one GET_INTERFACE); wrong_state with
        nothing sent and a hint built from the op the catalog names as the fix."""
        for pre in method.get('x-preconditions', []):
            ifname = args['ifname']
            ctx.live.iface(ifname)
            if 'up_ifaces' in pre:
                self._monitors_only(op, method, pre, ifname, ctx)
                continue
            if 'link' in pre:
                self._link_up(op, pre, ifname, ctx)
                continue
            now = ctx.live.refresh_iface(ifname)
            if now is None:
                raise Rtl8814auError('not_found', 'no interface %s' % ifname,
                                     hint='iface.list shows the interfaces of this driver')
            want = pre['iface_type']
            if now['iftype'] == want:
                continue
            name, guard = self._guard(pre)
            hint = 'make it a %s interface first with %s {"ifname": "%s", "iftype": "%s"}%s' % (
                want, name, ifname, want, guard)
            raise Rtl8814auError('wrong_state', '%s is a %s interface and %s needs a %s interface; nothing was sent'
                                 % (ifname, now['iftype'], op, want), hint=hint)

    def _guard(self, pre):
        """The fixing op's name and, when its safety class is guarded, the allow it needs (for a hint)."""
        fix = self.m.methods[pre['fixed_by']]
        return fix['name'], (', which is %s: allow it (%s)' % (fix['x-safety'], allow_spellings(fix['x-safety']))
                             if fix['x-safety'] in GUARDED else '')

    def _link_up(self, op, pre, ifname, ctx):
        """link up: IFNAME itself is up (rtnetlink); a capture on a down interface would start and hear nothing."""
        if (ctx.transport.link(ifname) or {}).get('up'):
            return
        name, guard = self._guard(pre)
        raise Rtl8814auError('wrong_state', '%s is down, and %s needs it up; nothing was sent' % (ifname, op),
                             hint='bring it up first with %s {"ifname": "%s", "up": true}%s' % (name, ifname, guard))

    def _monitors_only(self, op, method, pre, ifname, ctx):
        """up_ifaces monitors_only: at least one interface of IFNAME's adapter is up and every up one is a monitor
        (cfg80211_has_monitors_only; otherwise the kernel answers EBUSY). The second way out of an up non-monitor
        (make it a monitor) is the op the method's own iface_type monitor precondition names, when it has one."""
        live = ctx.live
        wiphy = live.iface(ifname)['wiphy']
        mine = sorted(n for n, x in live.ifaces().items() if x['wiphy'] == wiphy)
        up = [n for n in mine if (ctx.transport.link(n) or {}).get('up')]
        others = [n for n in up if live.refresh_iface(n)['iftype'] != 'monitor']
        name, guard = self._guard(pre)
        if not up:
            raise Rtl8814auError('wrong_state', 'no interface of %s\'s adapter is up (%s), and %s needs a monitor '
                                 'interface of the adapter up; nothing was sent' % (ifname, ', '.join(mine), op),
                                 hint='bring %s up first with %s {"ifname": "%s", "up": true}%s'
                                 % (ifname, name, ifname, guard))
        if others:
            hint = 'take %s down with %s {"ifname": "%s", "up": false}%s' % (others[0], name, others[0], guard)
            typed = [p for p in method.get('x-preconditions', []) if p.get('iface_type') == 'monitor']
            if typed:
                tname, tguard = self._guard(typed[0])
                hint += ', or make it a monitor with %s {"ifname": "%s", "iftype": "monitor"}%s' % (
                    tname, others[0], tguard)
            raise Rtl8814auError('wrong_state', '%s of %s\'s adapter %s up and not a monitor, and %s needs every up '
                                 'interface of the adapter to be a monitor; nothing was sent'
                                 % (', '.join(others), ifname, 'is' if len(others) == 1 else 'are', op), hint=hint)

    def _api(self, ctx):
        if ctx is None:
            return {'sdk': self.m.rtw_api, 'driver': None, 'match': None}
        try:
            return {'sdk': self.m.rtw_api, 'driver': ctx.live.module()['rtw_api'], 'match': ctx.live.match()}
        except (TransportError, Rtl8814auError):
            return {'sdk': self.m.rtw_api, 'driver': None, 'match': None}

    def _error(self, op, ctx, e):
        return {'ok': False, 'op': op, 'api': self._api(ctx), 'error': e.to_json()}
