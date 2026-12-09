# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
# Generated from api/openrpc.json by tools/api-manifest/objgen.py --write; rule C11 of make check compares it. Do not edit.
"""The object API of rtl8814au, generated from the catalog (see tools/api-manifest/objgen.py for the rule).

Client mirrors every op under its group; Interface, Monitor and Adapter bind the ops that take their
subject. Every method goes through Caller.call (rtl8814au.objects); none holds op logic.
"""
from __future__ import annotations

from typing import Any, Literal  # noqa: F401

from .errors import Rtl8814auError
from .objects import AdapterBase, ClientBase, InterfaceBase, MonitorBase, Namespace, Reply


class NotFound(Rtl8814auError):
    """the interface, adapter or name does not exist. Hint: Run iface.list or adapter.list and use a name they return; names change when an adapter is replugged."""

    code = 'not_found'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'not_found', message, **fields)


class NotOurDriver(Rtl8814auError):
    """the interface or wiphy is not bound to this driver (the module api/params.json names). Hint: Use an interface of this driver (iface.list lists only those); the SDK does not manage other drivers' adapters."""

    code = 'not_our_driver'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'not_our_driver', message, **fields)


class Permission(Rtl8814auError):
    """the process lacks the capability the error names. Hint: Run with the capability the error names (the op's x-privilege; driver.doctor shows what this process has)."""

    code = 'permission'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'permission', message, **fields)


class Unsupported(Rtl8814auError):
    """the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused). Hint: Do not retry unchanged. The message names what is missing; ops.list and monitor.profile show what the loaded module and this build offer. Off Linux, run on the adapter's Linux host."""

    code = 'unsupported'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'unsupported', message, **fields)


class InvalidArgument(Rtl8814auError):
    """an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached). Hint: Fix the argument the message or extack names (the op's parameter schemas are in docs/API.md). Do not retry unchanged."""

    code = 'invalid_argument'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'invalid_argument', message, **fields)


class Busy(Rtl8814auError):
    """the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif). Hint: The adapter is in a state that refuses this (it has every monitor vif the build takes, or another program holds it); change that state (iface.del for a vif), then call again."""

    code = 'busy'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'busy', message, **fields)


class NoDevice(Rtl8814auError):
    """the device went away (ENODEV). Hint: The adapter or interface went away (unplugged, module reloaded). Run adapter.list again before any other call."""

    code = 'no_device'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'no_device', message, **fields)


class Timeout(Rtl8814auError):
    """the op did not finish within its timeout. Hint: Read the state back before retrying; writes are idempotent, so repeating the call is safe."""

    code = 'timeout'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'timeout', message, **fields)


class Drift(Rtl8814auError):
    """strict mode: the module's API MAJOR differs from the SDK's, writes refused. Hint: The module was built from another API major than this SDK. Use the SDK from the module's source tree; reads still work."""

    code = 'drift'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'drift', message, **fields)


class Kernel(Rtl8814auError):
    """any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which. Hint: An errno the SDK does not classify; errno, errno_name and extack say which. Report it with the output of driver.identity."""

    code = 'kernel'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'kernel', message, **fields)


class WrongState(Rtl8814auError):
    """the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it. Hint: Nothing was sent. Run the op this error's own hint names (the fixed_by of the op's x-preconditions, such as iface.set_type), then repeat the call."""

    code = 'wrong_state'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'wrong_state', message, **fields)


ERRORS = {'not_found': NotFound, 'not_our_driver': NotOurDriver, 'permission': Permission, 'unsupported': Unsupported, 'invalid_argument': InvalidArgument, 'busy': Busy, 'no_device': NoDevice, 'timeout': Timeout, 'drift': Drift, 'kernel': Kernel, 'wrong_state': WrongState}


class ClientDriver(Namespace):
    """The driver ops, every parameter explicit."""

    def identity(self, *, timeout_ms: int | None = None) -> Reply:
        """Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity.

        Op driver.identity. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Identity; describe driver.identity shows it).

        Raises:
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the module, loaded: rtl8814au.client().driver.identity()
                -> {'module': {'loaded': True, 'version': 'v5.8.5.1_35583.20191029', 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.0+499a6a11d726'}, 'kernel': '6.1.21+', 'match': 'exact', 'adapters': [{'phy': 'phy0', 'wiphy': 85, 'usb': {'id_vendor': '0bda', 'id_product': '8813', 'bcd_device': '0000', 'speed_mbps': 5000, 'busnum': 2, 'devnum': 3}, 'firmware': None, 'chip_cut': None}], 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
        """
        return self._run('driver.identity', {}, timeout_ms=timeout_ms)

    def doctor(self, *, timeout_ms: int | None = None) -> Reply:
        """What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.

        Op driver.doctor. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Doctor; describe driver.doctor shows it).

        Raises:
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            a process without privileges: rtl8814au.client().driver.doctor()
                -> {'capabilities': {'CAP_NET_ADMIN': False, 'CAP_NET_RAW': False}, 'module': {'loaded': True, 'rtw_api': '1.0+499a6a11d726', 'match': 'exact'}, 'ops': {'driver.identity': {'may_run': True, 'reason': None}, 'driver.doctor': {'may_run': True, 'reason': None}, 'ops.list': {'may_run': True, 'reason': None}, 'manifest.get': {'may_run': True, 'reason': None}, 'adapter.list': {'may_run': True, 'reason': None}, 'adapter.capabilities': {'may_run': True, 'reason': None}, 'iface.list': {'may_run': True, 'reason': None}, 'iface.info': {'may_run': True, 'reason': None}, 'counters.read': {'may_run': True, 'reason': None}, 'params.read': {'may_run': True, 'reason': None}, 'monitor.profile': {'may_run': True, 'reason': None}, 'monitor.sample': {'may_run': False, 'reason': 'this process lacks CAP_NET_RAW'}, 'monitor.capture': {'may_run': False, 'reason': 'not implemented in this SDK build: the catalog lists it ahead of its code (api/pending.json); nothing was sent'}, 'link.set_state': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_type': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_monitor_flags': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_channel': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.add_monitor': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.del': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}}, 'problems': ['this process lacks CAP_NET_ADMIN: the ops that need it are refused (run them with it, or as root)', 'this process lacks CAP_NET_RAW: the ops that need it are refused (run them with it, or as root)']}
        """
        return self._run('driver.doctor', {}, timeout_ms=timeout_ms)


class ClientOps(Namespace):
    """The ops ops, every parameter explicit."""

    def list(self, *, available_only: bool = False, safety: Literal['read', 'reversible', 'disruptive', 'transmit', 'persistent'] | None = None, timeout_ms: int | None = None) -> Reply:
        """Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not.

        Op ops.list. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            available_only: boolean; default false.
            safety: Only ops of this safety class. Safety, set by the SDK (the SDK's safety classes): one of \"read\", \"reversible\", \"disruptive\", \"transmit\", \"persistent\".
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema OpsList; describe ops.list shows it).

        Raises:
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the read ops, for a process without privileges: rtl8814au.client().ops.list(safety='read')
                -> {'ops': [{'name': 'driver.identity', 'summary': 'Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'driver.doctor', 'summary': 'What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'ops.list', 'summary': 'Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'manifest.get', 'summary': 'The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog).', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'adapter.list', 'summary': 'The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'adapter.capabilities', 'summary': 'What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'iface.list', 'summary': \"The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'iface.info', 'summary': 'One interface: type, MAC, operating frequency and width, TX power level, link state.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'counters.read', 'summary': \"The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'params.read', 'summary': 'The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'monitor.profile', 'summary': 'The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'monitor.sample', 'summary': \"Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.\", 'safety': 'read', 'privilege': 'CAP_NET_RAW', 'available': False, 'reason': 'this process lacks CAP_NET_RAW'}, {'name': 'monitor.capture', 'summary': \"Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.\", 'safety': 'read', 'privilege': 'CAP_NET_RAW', 'available': False, 'reason': 'not implemented in this SDK build: the catalog lists it ahead of its code (api/pending.json); nothing was sent'}]}
        """
        return self._run('ops.list', {'available_only': available_only, 'safety': safety}, timeout_ms=timeout_ms)


class ClientManifest(Namespace):
    """The manifest ops, every parameter explicit."""

    def get(self, *, part: Literal['versions', 'params', 'counters', 'nl80211', 'radiotap', 'catalog'] = 'versions', timeout_ms: int | None = None) -> Reply:
        """The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog).

        Op manifest.get. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            part: set by the SDK (the manifest's own parts): one of \"versions\", \"params\", \"counters\", \"nl80211\", \"radiotap\", \"catalog\"; default \"versions\".
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema manifest; describe manifest.get shows it).

        Raises:
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Timeout: the op did not finish within its timeout

        Examples:
            the versions: rtl8814au.client().manifest.get()
                -> {'rtw_api': '1.0+499a6a11d726', 'major': 1, 'minor': 0, 'catalog': '1.0', 'package': '1.0.0.dev0'}
        """
        return self._run('manifest.get', {'part': part}, timeout_ms=timeout_ms)


class ClientAdapter(Namespace):
    """The adapter ops, every parameter explicit."""

    def list(self, *, timeout_ms: int | None = None) -> Reply:
        """The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described.

        Op adapter.list. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema AdapterList; describe adapter.list shows it).

        Raises:
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            an adapter of this driver beside one of another: rtl8814au.client().adapter.list()
                -> {'adapters': [{'wiphy': 85, 'phy': 'phy0', 'interfaces': ['wlan0']}], 'other_drivers': 1}
        """
        return self._run('adapter.list', {}, timeout_ms=timeout_ms)

    def capabilities(self, adapter: str, *, timeout_ms: int | None = None) -> Reply:
        """What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.

        Op adapter.capabilities. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            adapter: AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Capabilities; describe adapter.capabilities shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            what the adapter offers now: rtl8814au.client().adapter.capabilities('phy0')
                -> {'wiphy': 85, 'phy': 'phy0', 'iftypes': ['adhoc', 'station', 'ap', 'monitor', 'p2p_client', 'p2p_go'], 'software_iftypes': ['monitor'], 'commands': ['NL80211_CMD_CONNECT', 'NL80211_CMD_DEL_PMKSA', 'NL80211_CMD_DISCONNECT', 'NL80211_CMD_FLUSH_PMKSA', 'NL80211_CMD_FRAME', 'NL80211_CMD_JOIN_IBSS', 'NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_NEW_KEY', 'NL80211_CMD_NEW_STATION', 'NL80211_CMD_REMAIN_ON_CHANNEL', 'NL80211_CMD_SET_BSS', 'NL80211_CMD_SET_CHANNEL', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_PMKSA', 'NL80211_CMD_SET_WIPHY_NETNS', 'NL80211_CMD_START_AP'], 'ciphers': ['WEP40', 'WEP104', 'TKIP', 'CCMP', 'AES_CMAC'], 'features': ['SAE', 'SCAN_FLUSH', 'ADVERTISE_CHAN_LIMITS'], 'bands': {'2ghz': {'freqs': [2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484], 'disabled': [], 'widths': [20, 40], 'flags': {}}, '5ghz': {'freqs': [5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885], 'disabled': [], 'widths': [20, 40, 80], 'flags': {}}}}
        """
        return self._run('adapter.capabilities', {'adapter': adapter}, timeout_ms=timeout_ms)


class ClientIface(Namespace):
    """The iface ops, every parameter explicit."""

    def list(self, *, adapter: str | None = None, timeout_ms: int | None = None) -> Reply:
        """The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.

        Op iface.list. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            adapter: AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceList; describe iface.list shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the adapter's interface: rtl8814au.client().iface.list()
                -> {'interfaces': [{'ifname': 'wlan0', 'ifindex': 152, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}]}
        """
        return self._run('iface.list', {'adapter': adapter}, timeout_ms=timeout_ms)

    def info(self, ifname: str, *, timeout_ms: int | None = None) -> Reply:
        """One interface: type, MAC, operating frequency and width, TX power level, link state.

        Op iface.info. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceInfo; describe iface.info shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            a monitor interface: rtl8814au.client().iface.info('wlan0')
                -> {'ifname': 'wlan0', 'ifindex': 152, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01', 'freq': 2437, 'width': '20_noht', 'center_freq1': 2437, 'tx_power_mbm': 1800, 'up': True}
        """
        return self._run('iface.info', {'ifname': ifname}, timeout_ms=timeout_ms)

    def set_type(self, ifname: str, iftype: Literal['unspecified', 'adhoc', 'station', 'ap', 'ap_vlan', 'wds', 'monitor', 'mesh_point', 'p2p_client', 'p2p_go', 'p2p_device', 'ocb', 'nan'], *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Change an interface's type (station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.

        Op iface.set_type. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            iftype: Iftype: nl80211's interface types; which ones an adapter takes is its own to say (adapter.capabilities iftypes, checked at call time), one of nl80211_iftype's names: unspecified, adhoc, station, ap, ap_vlan, wds, monitor, mesh_point, p2p_client, p2p_go, p2p_device, ocb, nan.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceType; describe iface.set_type shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            make a station interface a monitor (its link down first): rtl8814au.client().iface.set_type('wlan0', 'monitor', allow='disruptive')
                -> {'ifname': 'wlan0', 'ifindex': 152, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}
        """
        return self._run('iface.set_type', {'ifname': ifname, 'iftype': iftype}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_monitor_flags(self, ifname: str, flags: list[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']] | tuple[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active'], ...], *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface).

        Op iface.set_monitor_flags. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type).

        Args:
            ifname: Ifname, string.
            flags: array; of MonitorFlag: nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time), one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema MonitorFlagsState; describe iface.set_monitor_flags shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which
            WrongState: the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it

        Examples:
            ask for frames with a bad FCS: rtl8814au.client().iface.set_monitor_flags('wlan0', ['fcsfail'])
                -> raises Unsupported (hint: monitor.profile and ops.list show what holds)
            clear the flags of a station interface: rtl8814au.client().iface.set_monitor_flags('wlan0', [])
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive))
        """
        return self._run('iface.set_monitor_flags', {'ifname': ifname, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_channel(self, ifname: str, freq: int, *, width: int | Literal['20_noht', '20', '40', '80', '80p80', '160', '5', '10', '1', '2', '4', '8', '16', '320'] = 20, center_freq1: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending (a disabled channel with wrong_state). The result is the channel read back from the driver.

        Op iface.set_channel. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs at least one interface of the adapter up and every up one a monitor, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            ifname: Ifname, string.
            freq: Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            width: valid values: the widths this adapter offers on the band: adapter.capabilities bands.<band>.widths; default 20.
            center_freq1: Needed for 40 MHz on 2.4 GHz; on 5 GHz the SDK takes the standard 40, 80 and 160 MHz blocks (IEEE 802.11 channelization). Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Channel; describe iface.set_channel shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which
            WrongState: the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it

        Examples:
            the widest width the adapter offers on a free channel: rtl8814au.client().iface.set_channel('wlan0', 5180, width=80)
                -> {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'ifname': 'wlan0'}
            a frequency the adapter does not list: rtl8814au.client().iface.set_channel('wlan0', 5181, width=80)
                -> raises InvalidArgument (hint: its channels now (adapter.capabilities): 2ghz: 2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484; 5ghz: 5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885)
            a width wider than the band offers: rtl8814au.client().iface.set_channel('wlan0', 5180, width=160)
                -> raises InvalidArgument (hint: it offers 20, 40, 80 MHz there)
            on a station interface: rtl8814au.client().iface.set_channel('wlan0', 5180, width=80)
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive))
            a monitor interface whose link is down: rtl8814au.client().iface.set_channel('wlan0', 5180, width=80)
                -> raises WrongState (hint: bring wlan0 up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow=['disruptive'] (--allow disruptive))
        """
        return self._run('iface.set_channel', {'ifname': ifname, 'freq': freq, 'width': width, 'center_freq1': center_freq1}, dry_run=dry_run, timeout_ms=timeout_ms)

    def add_monitor(self, adapter: str, name: str, *, flags: list[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']] | tuple[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active'], ...] = (), dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other.

        Op iface.add_monitor. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            adapter: AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            name: Ifname, string.
            flags: array; of MonitorFlag: nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time), one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active; default [].
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceType; describe iface.add_monitor shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            a monitor vif beside the interface: rtl8814au.client().iface.add_monitor('phy0', 'mon0')
                -> {'ifname': 'mon0', 'ifindex': 153, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}
            a second monitor vif on the same adapter: rtl8814au.client().iface.add_monitor('phy0', 'mon1')
                -> raises Busy (hint: use mon0, or remove it first with iface.del {\"ifname\": \"mon0\"})
        """
        return self._run('iface.add_monitor', {'adapter': adapter, 'name': name, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)

    def del_(self, ifname: str, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false.

        Op iface.del. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceDeleted; describe iface.del shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            delete the monitor vif: rtl8814au.client().iface.del_('mon0', allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': True}
            it is already gone: rtl8814au.client().iface.del_('mon0', allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': False}
        """
        return self._run('iface.del', {'ifname': ifname}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class ClientCounters(Namespace):
    """The counters ops, every parameter explicit."""

    def read(self, ifname: str, *, names: list[str] | tuple[str, ...] | None = None, domain: str | None = None, timeout_ms: int | None = None) -> Reply:
        """The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.

        Op counters.read. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            names: Only these counters (default all). array; of string.
            domain: Only counters of this domain (needs the stat table: kind columns). string; valid values: a domain api/counters.json labels a counter with (the driver's stat table); counters.read refuses any other.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Counters; describe counters.read shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the counters of an interface: rtl8814au.client().counters.read('wlan0')
                -> {'read_from': 'wlan0', 'labeled': True, 'counters': [{'name': 'rx_drop_agg_chain', 'value': 1, 'kind': None, 'scope': None, 'unit': None, 'domain': None}, {'name': 'rx_skip_crc_err', 'value': 2, 'kind': None, 'scope': None, 'unit': None, 'domain': None}, {'name': 'tx_acked', 'value': 3, 'kind': None, 'scope': None, 'unit': None, 'domain': None}], 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 152, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.0+499a6a11d726', 'usb_devnum': 3}}
        """
        return self._run('counters.read', {'ifname': ifname, 'names': names, 'domain': domain}, timeout_ms=timeout_ms)


class ClientParams(Namespace):
    """The params ops, every parameter explicit."""

    def read(self, *, names: list[str] | tuple[str, ...] | None = None, timeout_ms: int | None = None) -> Reply:
        """The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest.

        Op params.read. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            names: array; of string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Params; describe params.read shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            one parameter: rtl8814au.client().params.read(names=['rtw_inject_hold_us'])
                -> {'labeled': True, 'params': [{'name': 'rtw_inject_hold_us', 'value': '0', 'type': 'uint', 'perm': '0644', 'live': True, 'read_after_load': True, 'default': '0', 'text': 'Monitor injection: hold a frame up to this many us so that the next ones share its USB transfer (see above)'}]}
        """
        return self._run('params.read', {'names': names}, timeout_ms=timeout_ms)


class ClientMonitor(Namespace):
    """The monitor ops, every parameter explicit."""

    def profile(self, ifname: str, *, timeout_ms: int | None = None) -> Reply:
        """The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.

        Op monitor.profile. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema MonitorProfile; describe monitor.profile shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the module of this tree: rtl8814au.client().monitor.profile('wlan0')
                -> {'flags': {'fcsfail': 'accepted_ignored', 'plcpfail': 'accepted_ignored', 'control': 'accepted_ignored', 'other_bss': 'accepted_ignored', 'cook_frames': 'accepted_ignored', 'active': 'refused'}, 'active': {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}, 'radiotap_rx': {'always': ['it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rx_flags'], 'conditional': [{'field': 'rate_kbps', 'condition': 'in->rate <= RTW_RTAP_RATE_OFDM_LAST'}, {'field': 'mcs', 'condition': 'in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST'}, {'field': 'vht', 'condition': 'in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST'}, {'field': 'signal_dbm', 'condition': 'in->have_signal'}, {'field': 'antenna', 'condition': '!chains'}, {'field': 'chains', 'condition': 'per-chain words present'}, {'field': 'ampdu_ref', 'condition': 'in->in_ampdu'}], 'never': []}, 'radiotap_tx': {'fields': ['flags', 'tx_flags', 'data_retries', 'rate', 'mcs', 'vht']}, 'tx_status': 'absent', 'tsft': 'absent', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
            a module that reports no rtw_api: rtl8814au.client().monitor.profile('wlan0')
                -> {'flags': {'fcsfail': 'unknown', 'plcpfail': 'unknown', 'control': 'unknown', 'other_bss': 'unknown', 'cook_frames': 'unknown', 'active': 'refused'}, 'active': {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}, 'radiotap_rx': {'always': ['it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rx_flags'], 'conditional': [{'field': 'rate_kbps', 'condition': 'in->rate <= RTW_RTAP_RATE_OFDM_LAST'}, {'field': 'mcs', 'condition': 'in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST'}, {'field': 'vht', 'condition': 'in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST'}, {'field': 'signal_dbm', 'condition': 'in->have_signal'}, {'field': 'antenna', 'condition': '!chains'}, {'field': 'chains', 'condition': 'per-chain words present'}, {'field': 'ampdu_ref', 'condition': 'in->in_ampdu'}], 'never': []}, 'radiotap_tx': {'fields': ['flags', 'tx_flags', 'data_retries', 'rate', 'mcs', 'vht']}, 'tx_status': 'absent', 'tsft': 'absent', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
        """
        return self._run('monitor.profile', {'ifname': ifname}, timeout_ms=timeout_ms)

    def sample(self, ifname: str, *, max_frames: int = 16, wait_ms: int = 2000, payload: bool = False, timeout_ms: int | None = None) -> Reply:
        """Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.

        Op monitor.sample. Safety: read. Privilege: CAP_NET_RAW. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type).

        Args:
            ifname: Ifname, string.
            max_frames: integer; set by the SDK (an SDK bound on one call's work): 1..1000; default 16.
            wait_ms: How long to wait for max_frames frames; the sample ends with capture.ended timeout after it. integer; set by the SDK (an SDK bound on one call's wait): 1..60000; default 2000.
            payload: Also return rtap_raw, dot11 (hex) and fcs_len per frame. boolean; default false.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Sample; describe monitor.sample shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which
            WrongState: the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it

        Examples:
            on a station interface: rtl8814au.client().monitor.sample('wlan0')
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive))
        """
        return self._run('monitor.sample', {'ifname': ifname, 'max_frames': max_frames, 'wait_ms': wait_ms, 'payload': payload}, timeout_ms=timeout_ms)


class ClientLink(Namespace):
    """The link ops, every parameter explicit."""

    def set_state(self, ifname: str, up: bool, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Bring an interface up or down (rtnetlink, as ip link set up/down).

        Op link.set_state. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            up: boolean.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema LinkState; describe link.set_state shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            take the link down: rtl8814au.client().link.set_state('wlan0', False, allow='disruptive')
                -> {'ifname': 'wlan0', 'up': False}
        """
        return self._run('link.set_state', {'ifname': ifname, 'up': up}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class Client(ClientBase):
    """Every op of the catalog under its group (client.iface.info('wlan0')); call() for the envelope."""

    def __init__(self, caller=None, *, timeout_ms=None, strict=True):
        ClientBase.__init__(self, caller, timeout_ms=timeout_ms, strict=strict)
        self.driver = ClientDriver(self, None)
        self.ops = ClientOps(self, None)
        self.manifest = ClientManifest(self, None)
        self.adapter = ClientAdapter(self, None)
        self.iface = ClientIface(self, None)
        self.counters = ClientCounters(self, None)
        self.params = ClientParams(self, None)
        self.monitor = ClientMonitor(self, None)
        self.link = ClientLink(self, None)


class Monitor(MonitorBase):
    """The monitor-mode ops of one interface (Monitor('mon0'), or Interface('mon0').monitor)."""

    def __init__(self, ifname, *, client=None):
        MonitorBase.__init__(self, ifname, client)

    def profile(self, *, timeout_ms: int | None = None) -> Reply:
        """The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.

        Op monitor.profile. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema MonitorProfile; describe monitor.profile shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the module of this tree: Monitor('wlan0').profile()
                -> {'flags': {'fcsfail': 'accepted_ignored', 'plcpfail': 'accepted_ignored', 'control': 'accepted_ignored', 'other_bss': 'accepted_ignored', 'cook_frames': 'accepted_ignored', 'active': 'refused'}, 'active': {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}, 'radiotap_rx': {'always': ['it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rx_flags'], 'conditional': [{'field': 'rate_kbps', 'condition': 'in->rate <= RTW_RTAP_RATE_OFDM_LAST'}, {'field': 'mcs', 'condition': 'in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST'}, {'field': 'vht', 'condition': 'in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST'}, {'field': 'signal_dbm', 'condition': 'in->have_signal'}, {'field': 'antenna', 'condition': '!chains'}, {'field': 'chains', 'condition': 'per-chain words present'}, {'field': 'ampdu_ref', 'condition': 'in->in_ampdu'}], 'never': []}, 'radiotap_tx': {'fields': ['flags', 'tx_flags', 'data_retries', 'rate', 'mcs', 'vht']}, 'tx_status': 'absent', 'tsft': 'absent', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
            a module that reports no rtw_api: Monitor('wlan0').profile()
                -> {'flags': {'fcsfail': 'unknown', 'plcpfail': 'unknown', 'control': 'unknown', 'other_bss': 'unknown', 'cook_frames': 'unknown', 'active': 'refused'}, 'active': {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}, 'radiotap_rx': {'always': ['it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rx_flags'], 'conditional': [{'field': 'rate_kbps', 'condition': 'in->rate <= RTW_RTAP_RATE_OFDM_LAST'}, {'field': 'mcs', 'condition': 'in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST'}, {'field': 'vht', 'condition': 'in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST'}, {'field': 'signal_dbm', 'condition': 'in->have_signal'}, {'field': 'antenna', 'condition': '!chains'}, {'field': 'chains', 'condition': 'per-chain words present'}, {'field': 'ampdu_ref', 'condition': 'in->in_ampdu'}], 'never': []}, 'radiotap_tx': {'fields': ['flags', 'tx_flags', 'data_retries', 'rate', 'mcs', 'vht']}, 'tx_status': 'absent', 'tsft': 'absent', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
        """
        return self._run('monitor.profile', {'ifname': self._subject}, timeout_ms=timeout_ms)

    def sample(self, *, max_frames: int = 16, wait_ms: int = 2000, payload: bool = False, timeout_ms: int | None = None) -> Reply:
        """Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.

        Op monitor.sample. Safety: read. Privilege: CAP_NET_RAW. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type).

        Args:
            max_frames: integer; set by the SDK (an SDK bound on one call's work): 1..1000; default 16.
            wait_ms: How long to wait for max_frames frames; the sample ends with capture.ended timeout after it. integer; set by the SDK (an SDK bound on one call's wait): 1..60000; default 2000.
            payload: Also return rtap_raw, dot11 (hex) and fcs_len per frame. boolean; default false.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Sample; describe monitor.sample shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which
            WrongState: the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it

        Examples:
            on a station interface: Monitor('wlan0').sample()
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive))
        """
        return self._run('monitor.sample', {'ifname': self._subject, 'max_frames': max_frames, 'wait_ms': wait_ms, 'payload': payload}, timeout_ms=timeout_ms)


class InterfaceCounters(Namespace):
    """The counters ops of one Interface."""

    def read(self, *, names: list[str] | tuple[str, ...] | None = None, domain: str | None = None, timeout_ms: int | None = None) -> Reply:
        """The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.

        Op counters.read. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            names: Only these counters (default all). array; of string.
            domain: Only counters of this domain (needs the stat table: kind columns). string; valid values: a domain api/counters.json labels a counter with (the driver's stat table); counters.read refuses any other.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Counters; describe counters.read shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the counters of an interface: Interface('wlan0').counters.read()
                -> {'read_from': 'wlan0', 'labeled': True, 'counters': [{'name': 'rx_drop_agg_chain', 'value': 1, 'kind': None, 'scope': None, 'unit': None, 'domain': None}, {'name': 'rx_skip_crc_err', 'value': 2, 'kind': None, 'scope': None, 'unit': None, 'domain': None}, {'name': 'tx_acked', 'value': 3, 'kind': None, 'scope': None, 'unit': None, 'domain': None}], 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 152, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.0+499a6a11d726', 'usb_devnum': 3}}
        """
        return self._run('counters.read', {'ifname': self._subject, 'names': names, 'domain': domain}, timeout_ms=timeout_ms)


class InterfaceLink(Namespace):
    """The link ops of one Interface."""

    def set_state(self, up: bool, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Bring an interface up or down (rtnetlink, as ip link set up/down).

        Op link.set_state. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            up: boolean.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema LinkState; describe link.set_state shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            take the link down: Interface('wlan0').link.set_state(False, allow='disruptive')
                -> {'ifname': 'wlan0', 'up': False}
        """
        return self._run('link.set_state', {'ifname': self._subject, 'up': up}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class Interface(InterfaceBase):
    """A network interface of this driver, by name (Interface('wlan0')): the ops that take an ifname."""

    def __init__(self, ifname, *, client=None):
        InterfaceBase.__init__(self, ifname, client)
        self.monitor = Monitor(self._subject, client=self._client)
        self.counters = InterfaceCounters(self._client, self._subject)
        self.link = InterfaceLink(self._client, self._subject)

    def info(self, *, timeout_ms: int | None = None) -> Reply:
        """One interface: type, MAC, operating frequency and width, TX power level, link state.

        Op iface.info. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceInfo; describe iface.info shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            a monitor interface: Interface('wlan0').info()
                -> {'ifname': 'wlan0', 'ifindex': 152, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01', 'freq': 2437, 'width': '20_noht', 'center_freq1': 2437, 'tx_power_mbm': 1800, 'up': True}
        """
        return self._run('iface.info', {'ifname': self._subject}, timeout_ms=timeout_ms)

    def set_type(self, iftype: Literal['unspecified', 'adhoc', 'station', 'ap', 'ap_vlan', 'wds', 'monitor', 'mesh_point', 'p2p_client', 'p2p_go', 'p2p_device', 'ocb', 'nan'], *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Change an interface's type (station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.

        Op iface.set_type. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            iftype: Iftype: nl80211's interface types; which ones an adapter takes is its own to say (adapter.capabilities iftypes, checked at call time), one of nl80211_iftype's names: unspecified, adhoc, station, ap, ap_vlan, wds, monitor, mesh_point, p2p_client, p2p_go, p2p_device, ocb, nan.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceType; describe iface.set_type shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            make a station interface a monitor (its link down first): Interface('wlan0').set_type('monitor', allow='disruptive')
                -> {'ifname': 'wlan0', 'ifindex': 152, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}
        """
        return self._run('iface.set_type', {'ifname': self._subject, 'iftype': iftype}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_monitor_flags(self, flags: list[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']] | tuple[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active'], ...], *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface).

        Op iface.set_monitor_flags. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type).

        Args:
            flags: array; of MonitorFlag: nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time), one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema MonitorFlagsState; describe iface.set_monitor_flags shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which
            WrongState: the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it

        Examples:
            ask for frames with a bad FCS: Interface('wlan0').set_monitor_flags(['fcsfail'])
                -> raises Unsupported (hint: monitor.profile and ops.list show what holds)
            clear the flags of a station interface: Interface('wlan0').set_monitor_flags([])
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive))
        """
        return self._run('iface.set_monitor_flags', {'ifname': self._subject, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_channel(self, freq: int, *, width: int | Literal['20_noht', '20', '40', '80', '80p80', '160', '5', '10', '1', '2', '4', '8', '16', '320'] = 20, center_freq1: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending (a disabled channel with wrong_state). The result is the channel read back from the driver.

        Op iface.set_channel. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs at least one interface of the adapter up and every up one a monitor, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            freq: Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            width: valid values: the widths this adapter offers on the band: adapter.capabilities bands.<band>.widths; default 20.
            center_freq1: Needed for 40 MHz on 2.4 GHz; on 5 GHz the SDK takes the standard 40, 80 and 160 MHz blocks (IEEE 802.11 channelization). Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Channel; describe iface.set_channel shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which
            WrongState: the interface's live state does not meet the op's x-preconditions; nothing was sent; the hint names the op that fixes it

        Examples:
            the widest width the adapter offers on a free channel: Interface('wlan0').set_channel(5180, width=80)
                -> {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'ifname': 'wlan0'}
            a frequency the adapter does not list: Interface('wlan0').set_channel(5181, width=80)
                -> raises InvalidArgument (hint: its channels now (adapter.capabilities): 2ghz: 2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484; 5ghz: 5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885)
            a width wider than the band offers: Interface('wlan0').set_channel(5180, width=160)
                -> raises InvalidArgument (hint: it offers 20, 40, 80 MHz there)
            on a station interface: Interface('wlan0').set_channel(5180, width=80)
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow=['disruptive'] (--allow disruptive))
            a monitor interface whose link is down: Interface('wlan0').set_channel(5180, width=80)
                -> raises WrongState (hint: bring wlan0 up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow=['disruptive'] (--allow disruptive))
        """
        return self._run('iface.set_channel', {'ifname': self._subject, 'freq': freq, 'width': width, 'center_freq1': center_freq1}, dry_run=dry_run, timeout_ms=timeout_ms)

    def del_(self, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Delete a virtual interface (a monitor vif), as iw dev IF del. Deleting one that is not there reports changed false.

        Op iface.del. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceDeleted; describe iface.del shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            delete the monitor vif: Interface('mon0').del_(allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': True}
            it is already gone: Interface('mon0').del_(allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': False}
        """
        return self._run('iface.del', {'ifname': self._subject}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class AdapterIface(Namespace):
    """The iface ops of one Adapter."""

    def list(self, *, timeout_ms: int | None = None) -> Reply:
        """The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.

        Op iface.list. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceList; describe iface.list shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            the adapter's interface: rtl8814au.client().iface.list()
                -> {'interfaces': [{'ifname': 'wlan0', 'ifindex': 152, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}]}
        """
        return self._run('iface.list', {'adapter': self._subject}, timeout_ms=timeout_ms)

    def add_monitor(self, name: str, *, flags: list[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']] | tuple[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active'], ...] = (), dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Add a monitor vif on an adapter, as iw dev IF interface add NAME type monitor [flags]. One more vif than the driver takes per adapter (api/nl80211.json monitor_vif) is busy: refused before sending on a module this manifest describes, by the kernel on any other.

        Op iface.add_monitor. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            name: Ifname, string.
            flags: array; of MonitorFlag: nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time), one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active; default [].
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceType; describe iface.add_monitor shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Permission: the process lacks the capability the error names
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            a monitor vif beside the interface: Adapter('phy0').iface.add_monitor('mon0')
                -> {'ifname': 'mon0', 'ifindex': 153, 'wiphy': 85, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}
            a second monitor vif on the same adapter: Adapter('phy0').iface.add_monitor('mon1')
                -> raises Busy (hint: use mon0, or remove it first with iface.del {\"ifname\": \"mon0\"})
        """
        return self._run('iface.add_monitor', {'adapter': self._subject, 'name': name, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)


class Adapter(AdapterBase):
    """An adapter (wiphy) of this driver, by its phy name or any of its interface names (Adapter('phy0'))."""

    def __init__(self, ref, *, client=None):
        AdapterBase.__init__(self, ref, client)
        self.iface = AdapterIface(self._client, self._subject)

    def capabilities(self, *, timeout_ms: int | None = None) -> Reply:
        """What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.

        Op adapter.capabilities. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Capabilities; describe adapter.capabilities shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names)
            Unsupported: the op cannot run here: a requirement (x-requires) does not hold for the loaded module, the host is not Linux, or this SDK build lacks the op (nothing was sent); or the kernel answered EOPNOTSUPP (errno set: the request was sent and refused)
            InvalidArgument: an argument fails its schema or the op's rules (also a command-line usage error), or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused); errno and errno_name say which

        Examples:
            what the adapter offers now: Adapter('phy0').capabilities()
                -> {'wiphy': 85, 'phy': 'phy0', 'iftypes': ['adhoc', 'station', 'ap', 'monitor', 'p2p_client', 'p2p_go'], 'software_iftypes': ['monitor'], 'commands': ['NL80211_CMD_CONNECT', 'NL80211_CMD_DEL_PMKSA', 'NL80211_CMD_DISCONNECT', 'NL80211_CMD_FLUSH_PMKSA', 'NL80211_CMD_FRAME', 'NL80211_CMD_JOIN_IBSS', 'NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_NEW_KEY', 'NL80211_CMD_NEW_STATION', 'NL80211_CMD_REMAIN_ON_CHANNEL', 'NL80211_CMD_SET_BSS', 'NL80211_CMD_SET_CHANNEL', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_PMKSA', 'NL80211_CMD_SET_WIPHY_NETNS', 'NL80211_CMD_START_AP'], 'ciphers': ['WEP40', 'WEP104', 'TKIP', 'CCMP', 'AES_CMAC'], 'features': ['SAE', 'SCAN_FLUSH', 'ADVERTISE_CHAN_LIMITS'], 'bands': {'2ghz': {'freqs': [2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484], 'disabled': [], 'widths': [20, 40], 'flags': {}}, '5ghz': {'freqs': [5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885], 'disabled': [], 'widths': [20, 40, 80], 'flags': {}}}}
        """
        return self._run('adapter.capabilities', {'adapter': self._subject}, timeout_ms=timeout_ms)


# op -> (subject class or None, namespace attribute or None, method name)
BINDINGS = {
    'driver.identity': (None, None, 'identity'),
    'driver.doctor': (None, None, 'doctor'),
    'ops.list': (None, None, 'list'),
    'manifest.get': (None, None, 'get'),
    'adapter.list': (None, None, 'list'),
    'adapter.capabilities': ('Adapter', None, 'capabilities'),
    'iface.list': ('Adapter', 'iface', 'list'),
    'iface.info': ('Interface', None, 'info'),
    'counters.read': ('Interface', 'counters', 'read'),
    'params.read': (None, None, 'read'),
    'monitor.profile': ('Monitor', None, 'profile'),
    'monitor.sample': ('Monitor', None, 'sample'),
    'link.set_state': ('Interface', 'link', 'set_state'),
    'iface.set_type': ('Interface', None, 'set_type'),
    'iface.set_monitor_flags': ('Interface', None, 'set_monitor_flags'),
    'iface.set_channel': ('Interface', None, 'set_channel'),
    'iface.add_monitor': ('Adapter', 'iface', 'add_monitor'),
    'iface.del': ('Interface', None, 'del_'),
}
