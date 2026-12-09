# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The error of an op: one of eleven codes, with the errno and extack when the kernel gave them."""
import errno as _errno


class Rtl8814auError(Exception):
    CODES = ('not_found', 'not_our_driver', 'permission', 'unsupported', 'invalid_argument', 'busy',
             'no_device', 'timeout', 'drift', 'kernel', 'wrong_state')

    def __init__(self, code, message, errno=None, extack=None, hint=None, retryable=False, transport=None):
        if code not in self.CODES:
            raise ValueError('unknown error code %r' % code)
        Exception.__init__(self, message)
        self.code = code
        self.message = message
        self.errno = errno
        self.extack = extack
        self.hint = hint
        self.retryable = retryable
        self.transport = transport

    def to_json(self):
        return {
            'code': self.code,
            'errno': self.errno,
            'errno_name': _errno.errorcode.get(self.errno) if self.errno else None,
            'extack': self.extack,
            'message': self.message,
            'hint': self.hint,
            'retryable': self.retryable,
            'transport': self.transport,
        }


class CaptureError(Rtl8814auError):
    """A capture that could not start (rtl8814au._capture raises it; monitor.sample returns its envelope).

    Same codes and fields as any op error; the transport defaults to {"kind": "packet"} (AF_PACKET).
    """

    def __init__(self, code, message, errno=None, hint=None, retryable=False, transport=None):
        Rtl8814auError.__init__(self, code, message, errno=errno, hint=hint, retryable=retryable,
                                transport=transport if transport is not None else {'kind': 'packet'})


_BY_ERRNO = {
    _errno.EPERM: ('permission', 'run with the capability the op names (x-privilege), or as root', False),
    _errno.EACCES: ('permission', 'run with the capability the op names (x-privilege), or as root', False),
    _errno.ENODEV: ('no_device', 'the interface or adapter went away; list them again', False),
    _errno.ENOENT: ('not_found', None, False),
    _errno.EBUSY: ('busy', 'the adapter is in a state that refuses this (for one: it already has a monitor vif); '
                           'change that state, then call again', False),
    _errno.EINVAL: ('invalid_argument', 'the kernel refused an argument; extack says which when it can', False),
    _errno.ERANGE: ('invalid_argument', None, False),
    _errno.EOPNOTSUPP: ('unsupported', 'the driver does not offer this', False),
    _errno.ETIMEDOUT: ('timeout', None, True),
}


def from_errno(err, message, extack=None, transport=None):
    code, hint, retry = _BY_ERRNO.get(err, ('kernel', None, False))
    return Rtl8814auError(code, message, errno=err, extack=extack, hint=hint, retryable=retry, transport=transport)
