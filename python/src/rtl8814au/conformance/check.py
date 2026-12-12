# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""What a conformance case sees: the SDK call, the kernel's own files, and its verdict exceptions.

A case is a function `case_<name>(ctx)` in a module of conformance/cases/ that
declares `OP`. It returns to pass, raises Fail when the SDK and the kernel
disagree, Skip when a precondition is missing so the op stays unproven (the
reason says which), and NotApplicable when the case does not belong to this
run at all (a refusal case in a root run, a privileged case in the
unprivileged pass, a case about another driver's wiphy where there is none).
Any other exception is an error of the case itself. State a case changes is
put back by the cleanups it registers with ctx.defer(), which run after the
case in reverse order, whatever its verdict.
"""
import os


class Fail(AssertionError):
    """The SDK's answer and the independent readback disagree."""


class Skip(Exception):
    """A precondition is missing; the reason names it. The op is not proven by this case."""


class NotApplicable(Exception):
    """The case does not belong to this run (its privileges, the machine); it proves and costs nothing."""


CAP_NET_ADMIN = 12
CAP_NET_RAW = 13


class RealFS:
    """The kernel's files under ROOT ("/" on a rig; a scratch tree in tests). Paths are absolute."""

    def __init__(self, root='/'):
        self.root = root

    def _p(self, path):
        return os.path.join(self.root, path.lstrip('/'))

    def read(self, path):
        try:
            with open(self._p(path), encoding='utf-8', errors='replace') as f:
                return f.read()
        except (FileNotFoundError, NotADirectoryError):
            return None

    def realpath(self, path):
        p = self._p(path)
        if not os.path.lexists(p):
            return None
        r = os.path.realpath(p)
        root = os.path.realpath(self.root)
        return '/' + os.path.relpath(r, root) if root != '/' else r

    def listdir(self, path):
        try:
            return sorted(os.listdir(self._p(path)))
        except (FileNotFoundError, NotADirectoryError):
            return None


class Ctx:
    def __init__(self, call, fs, args, op=None, second=None):
        self._call = call
        self._second, self._second_call = second, None
        self.fs = fs
        self.args = args
        self.op = op
        self.ifname = getattr(args, 'ifname', None)
        capeff = self.status_field('CapEff')
        caps = int(capeff, 16) if capeff else 0
        self.cap_net_admin = bool(caps >> CAP_NET_ADMIN & 1)
        self.cap_net_raw = bool(caps >> CAP_NET_RAW & 1)
        self._cleanups = []

    # -- the kernel's own files (the independent readback) --------------------
    def read(self, path, default=None):
        """The stripped text of a kernel file, or default when it does not exist."""
        v = self.fs.read('/' + path.lstrip('/'))
        return default if v is None else v.strip()

    def exists(self, path):
        p = '/' + path.lstrip('/')
        return self.fs.read(p) is not None or self.fs.listdir(p) is not None or self.fs.realpath(p) is not None

    def listdir(self, path):
        return self.fs.listdir('/' + path.lstrip('/')) or []

    def realpath(self, path):
        return self.fs.realpath('/' + path.lstrip('/'))

    def status_field(self, name):
        text = self.read('proc/self/status', '')
        for line in text.splitlines():
            k, _, v = line.partition(':')
            if k == name:
                return v.strip()
        return None

    # -- the SDK ----------------------------------------------------------------
    def call(self, op, args=None, **kw):
        return self._call(op, dict(args or {}), **kw)

    def second_call(self, op, args=None, **kw):
        """call() for a second thread of the case (a watch running while the case goes on): through a caller of
        its own when the run made one (SECOND, made once per case, when first asked for), else through the
        case's call."""
        if self._second is not None and self._second_call is None:
            self._second_call = self._second()
            close = getattr(self._second_call, 'close', None)
            if close is not None:
                self.defer(close)  # the transport of the second thread is the case's to close
        return (self._second_call or self._call)(op, dict(args or {}), **kw)

    def ok(self, op, args=None, **kw):
        """The result of a call that must succeed; Fail with the error envelope otherwise."""
        env = self.call(op, args, **kw)
        if not isinstance(env, dict) or env.get('ok') is not True:
            raise Fail('%s %s failed: %s' % (op, _shown(op, args or {}), _brief(env)))
        return env

    def result(self, op, args=None):
        return self.ok(op, args)['result']

    def need_admin(self):
        """Skip unless this process holds CAP_NET_ADMIN (the unprivileged pass checks `permission` instead)."""
        self.only_when(self.cap_net_admin, 'needs CAP_NET_ADMIN (the unprivileged case checks the refusal)')

    def need_iface(self):
        self.require(self.ifname, 'no interface of an 8814au adapter (--ifname)')
        return self.ifname

    def error(self, op, args, code, **kw):
        """The error envelope of a call that must fail with `code`; Fail otherwise."""
        env = self.call(op, args, **kw)
        if not isinstance(env, dict) or env.get('ok') is not False:
            raise Fail('%s %s: expected error %s, got %s' % (op, _shown(op, args), code, _brief(env)))
        got = (env.get('error') or {}).get('code')
        if got != code:
            raise Fail('%s %s: expected error %s, got %s' % (op, _shown(op, args), code, _brief(env)))
        return env

    def only_when(self, cond, why):
        if not cond:
            raise NotApplicable(why)

    def require(self, cond, why):
        if not cond:
            raise Skip(why)

    def expect(self, cond, why):
        if not cond:
            raise Fail(why)

    # -- state ------------------------------------------------------------------
    def defer(self, fn):
        self._cleanups.append(fn)

    def run_cleanups(self):
        errors = []
        while self._cleanups:
            fn = self._cleanups.pop()
            try:
                fn()
            except Exception as e:  # noqa: BLE001 - every cleanup runs; each failure is reported
                errors.append('%s: %s' % (type(e).__name__, e))
        return errors


def _shown(op, args):
    """ARGS as a row may show them: the value of each x-secret param of OP (a passphrase) is redacted."""
    from ..manifest import load
    from ..ops import redacted_args
    return redacted_args(load().methods.get(op), args) if isinstance(args, dict) else args


def _brief(env):
    if isinstance(env, dict) and env.get('ok') is False:
        e = env.get('error') or {}
        return '%s (%s) %s' % (e.get('code'), e.get('errno_name'), e.get('message') or '')
    return repr(env)[:300]
