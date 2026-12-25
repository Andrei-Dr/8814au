# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""rtl8814au: the low-level control API of the rtl8814au Wi-Fi driver.

Every operation goes through one path, call(op, args), which returns an
envelope dict; the object API (Client, Interface, Monitor, Adapter: generated
from the catalog, errors raised per code), the CLI (python -m rtl8814au) and the
LLM tool export are thin layers over it. The operations, their arguments and results are the catalog
api/openrpc.json of the driver repository, which this package carries.
"""

__version__ = '1.2.5'
__author__ = 'Andrei'
__url__ = 'https://github.com/Andrei-Dr/8814au'

# importing the op modules registers their ops with ops.REGISTRY
from . import (op_bitrates, op_counters, op_ctrl, op_driver, op_events, op_iface, op_link, op_local,  # noqa: E402,F401
               op_mac, op_frame, op_monitor, op_params, op_power_save, op_reg, op_scan, op_station,
               op_txpower, op_wiphy_params, op_write)
from .errors import CaptureError, Rtl8814auError  # noqa: E402
from .ops import DEFAULT_TIMEOUT_MS  # noqa: E402
from ._objects import ERRORS, Adapter, Client, Interface, Monitor  # noqa: E402
from ._objects import (Busy, Drift, InvalidArgument, Kernel, NoDevice, NotFound, NotOurDriver,  # noqa: E402,F401
                       Permission, Timeout, Unavailable, Unsupported, WrongState)
from .objects import Reply  # noqa: E402

__all__ = (['call', 'default_caller', 'client', 'adapters', 'interfaces', 'Client', 'Interface', 'Monitor', 'Adapter',
            'Reply', 'Rtl8814auError', 'CaptureError', '__version__'] + sorted(c.__name__ for c in ERRORS.values()))

_caller = None


def default_caller():
    """The process's Caller: the manifest this package carries, every op, the kernel of this machine."""
    global _caller
    if _caller is None:
        from .manifest import load
        from .ops import REGISTRY, Caller
        from .transport_linux import LinuxTransport
        _caller = Caller(load(), REGISTRY, LinuxTransport())
    return _caller


def call(op, args=None, *, dry_run=False, strict=True, timeout_ms=DEFAULT_TIMEOUT_MS, allow=()):
    """Run catalog op OP with ARGS; the envelope dict, never an exception (see api/openrpc.json, x-envelope)."""
    return default_caller().call(op, args, dry_run=dry_run, strict=strict, timeout_ms=timeout_ms, allow=allow)


_client = None


def client():
    """The process's default Client (over default_caller()): rtl8814au.client().iface.info('wlan0')."""
    global _client
    if _client is None:
        _client = Client()
    return _client


def adapters():
    """The adapters of this driver as Adapter objects (adapter.list on the default client)."""
    return client().adapters()


def interfaces(adapter=None):
    """The interfaces of this driver as Interface objects (iface.list on the default client)."""
    return client().interfaces(adapter)
