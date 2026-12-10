# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The runtime under the generated object API (rtl8814au._objects): the client, the subject bases, Reply.

No op logic lives here or in the generated layer: every method ends in ClientBase._run, which hands the op and its
arguments to Caller.call (the one call path) and turns the envelope into a Reply, or raises the error class of the
envelope's error code. Discovery (adapters(), interfaces()) is two catalog ops, adapter.list and iface.list.
"""
import sys

from .ops import DEFAULT_TIMEOUT_MS


class Reply(dict):
    """The result of an op (a dict, as in the envelope), with the rest of the envelope as attributes. A dry run
    answers no result: its Reply is empty and .result is None, while .would_send, .changed and .previous say what
    the write would do."""

    __slots__ = ('envelope',)

    def __init__(self, envelope):
        result = envelope.get('result')
        dict.__init__(self, result if result is not None else {})
        self.envelope = envelope

    @property
    def result(self):
        """The envelope's result as it is (None for a dry run)."""
        return self.envelope.get('result')

    @property
    def changed(self):
        """For a set op: whether it changed anything (None for a read op)."""
        return self.envelope.get('changed')

    @property
    def previous(self):
        """For a set op: the value before the call (None for a read op)."""
        return self.envelope.get('previous')

    @property
    def warnings(self):
        return list(self.envelope.get('warnings', []))

    @property
    def api(self):
        """The API ids of this SDK and of the loaded module, and how they match."""
        return self.envelope.get('api')

    @property
    def dry_run(self):
        return bool(self.envelope.get('dry_run', False))

    @property
    def would_send(self):
        """Under dry_run: the requests the op would have sent (it sent none); else None."""
        return self.envelope.get('would_send')


def raise_for(envelope):
    """Raise the error of an error ENVELOPE as the class of its code (rtl8814au._objects.ERRORS)."""
    from ._objects import ERRORS
    e = envelope['error']
    err = ERRORS[e['code']](e.get('message'), errno=e.get('errno'), extack=e.get('extack'), hint=e.get('hint'),
                            retryable=e.get('retryable', False), transport=e.get('transport'))
    err.envelope = envelope
    raise err


class ClientBase(object):
    """A caller plus the call options every object method uses (timeout_ms, strict)."""

    def __init__(self, caller=None, *, timeout_ms=None, strict=True):
        self._caller = caller
        self._timeout_ms = DEFAULT_TIMEOUT_MS if timeout_ms is None else timeout_ms
        self._strict = strict

    @property
    def caller(self):
        """The Caller every op goes through (the process's default one unless the client was given another)."""
        if self._caller is None:
            from . import default_caller
            self._caller = default_caller()
        return self._caller

    @property
    def options(self):
        return {'timeout_ms': self._timeout_ms, 'strict': self._strict}

    def call(self, op, args=None, *, dry_run=False, allow=(), timeout_ms=None):
        """The envelope of OP with ARGS (dict), with this client's options; never raises for an op error. ALLOW is
        one safety class name or several; TIMEOUT_MS None means the client's."""
        return self.caller.call(op, args, dry_run=dry_run, strict=self._strict,
                                timeout_ms=self._timeout_ms if timeout_ms is None else timeout_ms,
                                allow=_classes(allow))

    def _run(self, op, args, dry_run=False, allow=(), timeout_ms=None):
        caller = self.caller
        required = dict((p['name'], p.get('required', False)) for p in caller.m.methods[op]['params'])
        sent = {}
        for k, v in args.items():
            if v is None and not required.get(k):
                continue
            sent[k] = list(v) if isinstance(v, tuple) else v
        env = caller.call(op, sent, dry_run=dry_run, strict=self._strict,
                          timeout_ms=self._timeout_ms if timeout_ms is None else timeout_ms, allow=_classes(allow))
        if not env['ok']:
            raise_for(env)
        return Reply(env)

    def adapters(self):
        """The adapters of this driver (adapter.list), as Adapter objects."""
        from ._objects import Adapter
        return [Adapter(a['phy'], client=self) for a in self._run('adapter.list', {})['adapters']]

    def interfaces(self, adapter=None):
        """The interfaces of this driver (iface.list), as Interface objects; ADAPTER limits them to one adapter."""
        from ._objects import Interface
        return [Interface(i['ifname'], client=self)
                for i in self._run('iface.list', {'adapter': adapter})['interfaces']]

    def __repr__(self):
        return '%s(timeout_ms=%r, strict=%r)' % (type(self).__name__, self._timeout_ms, self._strict)


def _classes(allow):
    """allow as call() takes it: one class name, or a list or tuple of them. Anything else goes on as it is, so the
    Caller answers it with invalid_argument (an envelope, or InvalidArgument from a method) instead of a TypeError."""
    if isinstance(allow, str):
        return (allow,)
    return tuple(allow) if isinstance(allow, (list, tuple)) else allow


def _client(c):
    if c is None:
        from . import client
        return client()
    return c


class Namespace(object):
    """The ops of one group, on a client (subject None) or bound to a subject."""

    def __init__(self, client, subject):
        self._client = client
        self._subject = subject

    def _run(self, op, args, dry_run=False, allow=(), timeout_ms=None):
        return _client(self._client)._run(op, args, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def __repr__(self):
        return '<%s%s>' % (type(self).__name__, '' if self._subject is None else ' of %r' % self._subject)


class Subject(Namespace):
    """An object named by one argument of its ops (an interface name, an adapter reference)."""

    def __init__(self, subject, client):
        if not isinstance(subject, str) or not subject:
            raise TypeError('%s takes a non-empty name, not %r' % (type(self).__name__, subject))
        if client is not None and client is getattr(sys.modules[__package__], '_client', None):
            client = None  # the default client, however it was named: objects of it compare equal
        Namespace.__init__(self, client, subject)

    @property
    def client(self):
        """The client this object's ops go through."""
        return _client(self._client)

    def __repr__(self):
        return '%s(%r)' % (type(self).__name__, self._subject)

    def __eq__(self, other):
        """The same subject through the same client (None and rtl8814au.client() are the same, the default)."""
        return type(self) is type(other) and self._subject == other._subject and self._client is other._client

    def __ne__(self, other):
        return not self.__eq__(other)

    def __hash__(self):
        return hash((type(self).__name__, self._subject, id(self._client)))


class InterfaceBase(Subject):
    @property
    def ifname(self):
        return self._subject


class MonitorBase(Subject):
    @property
    def ifname(self):
        return self._subject

    @property
    def interface(self):
        """The Interface of the same name (its non-monitor ops)."""
        from ._objects import Interface
        return Interface(self._subject, client=self._client)


class AdapterBase(Subject):
    @property
    def ref(self):
        """The adapter reference: a phy name or the name of one of its interfaces."""
        return self._subject

    def interfaces(self):
        """The interfaces of this adapter (iface.list), as Interface objects."""
        return _client(self._client).interfaces(adapter=self._subject)
