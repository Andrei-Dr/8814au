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
    """the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet). Hint: Use an interface of this driver (iface.list lists only those); the SDK does not manage other drivers' adapters."""

    code = 'not_our_driver'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'not_our_driver', message, **fields)


class Permission(Rtl8814auError):
    """the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP). Hint: Run with the capability the error names (the op's x-privilege; driver.doctor shows what this process has)."""

    code = 'permission'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'permission', message, **fields)


class Unsupported(Rtl8814auError):
    """a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent. Hint: Do not retry unchanged. The message names the requirement that does not hold; ops.list and monitor.profile show what the loaded module offers."""

    code = 'unsupported'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'unsupported', message, **fields)


class InvalidArgument(Rtl8814auError):
    """an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached). Hint: Fix the argument the message, the hint or extack names (the op's parameter schemas are in docs/API.md). Do not retry unchanged."""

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
    """any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which. Hint: An errno the SDK does not classify; errno, errno_name and extack say which. Report it with the output of driver.identity."""

    code = 'kernel'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'kernel', message, **fields)


class WrongState(Rtl8814auError):
    """a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it. Hint: Nothing was sent. Do what this error's own hint names (the op of the x-preconditions' fixed_by, such as iface.set_type, or a module reload with the parameter), then repeat the call."""

    code = 'wrong_state'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'wrong_state', message, **fields)


class Unavailable(Rtl8814auError):
    """this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there). Hint: Do not retry here. Off Linux, run on the adapter's Linux host; ops.list answers unavailable there too, so the host-free catalog of this build is manifest.get part=\"catalog\" (describe and tools work anywhere)."""

    code = 'unavailable'

    def __init__(self, message, **fields):
        Rtl8814auError.__init__(self, 'unavailable', message, **fields)


ERRORS = {'not_found': NotFound, 'not_our_driver': NotOurDriver, 'permission': Permission, 'unsupported': Unsupported, 'invalid_argument': InvalidArgument, 'busy': Busy, 'no_device': NoDevice, 'timeout': Timeout, 'drift': Drift, 'kernel': Kernel, 'wrong_state': WrongState, 'unavailable': Unavailable}


class ClientDriver(Namespace):
    """The driver ops, every parameter explicit."""

    def identity(self, *, timeout_ms: int | None = None) -> Reply:
        """Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity and the firmware version its chip runs.

        Op driver.identity. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Identity; describe driver.identity shows it).

        Raises:
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the module, loaded: rtl8814au.client().driver.identity()
                -> {'module': {'loaded': True, 'version': 'v5.8.5.1_35583.20191029', 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009'}, 'kernel': '6.1.21+', 'match': 'exact', 'adapters': [{'phy': 'phy0', 'wiphy': 207, 'usb': {'id_vendor': '0bda', 'id_product': '8813', 'bcd_device': '0000', 'speed_mbps': 5000, 'busnum': 2, 'devnum': 3}, 'firmware': None, 'chip_cut': None}], 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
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
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a process without privileges: rtl8814au.client().driver.doctor()
                -> {'capabilities': {'CAP_NET_ADMIN': False, 'CAP_NET_RAW': False}, 'module': {'loaded': True, 'rtw_api': '1.6+0512b244a009', 'match': 'exact'}, 'ops': {'driver.identity': {'may_run': True, 'reason': None}, 'driver.doctor': {'may_run': True, 'reason': None}, 'ops.list': {'may_run': True, 'reason': None}, 'manifest.get': {'may_run': True, 'reason': None}, 'adapter.list': {'may_run': True, 'reason': None}, 'adapter.capabilities': {'may_run': True, 'reason': None}, 'iface.list': {'may_run': True, 'reason': None}, 'iface.info': {'may_run': True, 'reason': None}, 'counters.read': {'may_run': True, 'reason': None}, 'station.list': {'may_run': True, 'reason': None}, 'scan.results': {'may_run': True, 'reason': None}, 'counters.telemetry': {'may_run': True, 'reason': None}, 'params.read': {'may_run': True, 'reason': None}, 'monitor.profile': {'may_run': True, 'reason': None}, 'monitor.sample': {'may_run': False, 'reason': 'this process lacks CAP_NET_RAW'}, 'monitor.inject': {'may_run': False, 'reason': 'this process lacks CAP_NET_RAW'}, 'monitor.capture': {'may_run': False, 'reason': 'this process lacks CAP_NET_RAW'}, 'monitor.exchange': {'may_run': False, 'reason': 'this process lacks CAP_NET_RAW'}, 'link.set_state': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_type': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_monitor_flags': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_channel': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.add_monitor': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.del': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_txpower': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'reg.get': {'may_run': True, 'reason': None}, 'reg.set': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'params.set': {'may_run': True, 'reason': None}, 'iface.set_power_save': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_mac': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'scan.run': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'sta.status': {'may_run': True, 'reason': None}, 'ap.status': {'may_run': True, 'reason': None}, 'sta.connect': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'sta.disconnect': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'events.watch': {'may_run': True, 'reason': None}, 'adapter.wiphy_params': {'may_run': True, 'reason': None}, 'adapter.set_wiphy_params': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.set_bitrates': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'iface.send_frame': {'may_run': False, 'reason': 'this process lacks CAP_NET_ADMIN'}, 'counters.watch': {'may_run': True, 'reason': None}, 'station.link': {'may_run': True, 'reason': None}}, 'problems': ['this process lacks CAP_NET_ADMIN: the ops that need it are refused (run them with it, or as root)', 'this process lacks CAP_NET_RAW: the ops that need it are refused (run them with it, or as root)']}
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
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the read ops, for a process without privileges: rtl8814au.client().ops.list(safety='read')
                -> {'ops': [{'name': 'driver.identity', 'summary': 'Which module is loaded and which manifest it was built from: version, srcversion, rtw_api, kernel release, and per adapter its USB identity and the firmware version its chip runs.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'driver.doctor', 'summary': 'What this process can do here: its capabilities, the module, the pyroute2 in use, and for each op whether it may run or why not.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'ops.list', 'summary': 'Every op of this catalog with its safety class, privilege and, against the loaded module and this process, available true or the reason it is not.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'manifest.get', 'summary': 'The manifest the SDK carries: its API id and versions, or one of its files (params, counters, nl80211, radiotap, catalog).', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'adapter.list', 'summary': 'The wiphys bound to this driver, each with its interfaces; wiphys of other drivers are counted, not described.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'adapter.capabilities', 'summary': 'What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'iface.list', 'summary': \"The network interfaces of this driver's adapters: name, index, wiphy, type, MAC.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'iface.info', 'summary': 'One interface: type, MAC, operating frequency and width, TX power level, link state.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'counters.read', 'summary': \"The driver's ethtool -S counters of an interface, each with kind, scope, unit and domain from the manifest, and the epoch they count in.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'station.list', 'summary': \"The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time, flags and, on a station's link, the AP's beacon parameters, each null when the driver did not report it.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'scan.results', 'summary': \"The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'counters.telemetry', 'summary': \"The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'params.read', 'summary': 'The module parameters of the loaded module as /sys/module/MODULE/parameters shows them, with type, perm, live, read_after_load, default and text from the manifest.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'monitor.profile', 'summary': 'The capture profile of an interface: which monitor flags the driver honors, which are active, and which radiotap fields this build always, sometimes and never delivers on receive, and honors on injection.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'monitor.sample', 'summary': \"Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.\", 'safety': 'read', 'privilege': 'CAP_NET_RAW', 'available': False, 'reason': 'this process lacks CAP_NET_RAW'}, {'name': 'monitor.capture', 'summary': \"Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.\", 'safety': 'read', 'privilege': 'CAP_NET_RAW', 'available': False, 'reason': 'this process lacks CAP_NET_RAW'}, {'name': 'reg.get', 'summary': \"The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'sta.status', 'summary': 'The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'ap.status', 'summary': 'The access point hostapd runs on an interface of this driver (its STATUS and station list over the control socket): state, the BSS (ssid, bssid, freq, channel) and every associated client with its flags (AUTH, ASSOC, AUTHORIZED, ...), AID, signal, inactivity and connected time.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'events.watch', 'summary': \"Watch one adapter for a bounded time and deliver its events: from nl80211's mlme multicast group a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; from its config group an interface added, removed or changed in type; from its regulatory group a regulatory change; from rtnetlink's link group a link going up or down; and, by polling the interfaces' channels, a channel change no message reports; each event says whether this driver or only the kernel can have sent it, or the SDK's poll observed it.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'adapter.wiphy_params', 'summary': 'Read the wiphy parameters in force, as iw phy PHY info shows them: the short and long retry limits (transmissions of a frame), the RTS and fragmentation thresholds (bytes; null is off) and the coverage class, with the raw nl80211 values beside.', 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'counters.watch', 'summary': \"Two reads of an interface's counters a window apart: their deltas, and the share of A-MPDUs that lost their first MPDU.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}, {'name': 'station.link', 'summary': \"What `iw dev IF link` prints, from nl80211 alone: the BSS the interface is linked to (BSSID, SSID, frequency, beacon interval) and that AP's own entry (signal, rates, counts); not linked is a normal answer.\", 'safety': 'read', 'privilege': 'none', 'available': True, 'reason': None}]}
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
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Timeout: the op did not finish within its timeout

        Examples:
            the versions: rtl8814au.client().manifest.get()
                -> {'rtw_api': '1.6+0512b244a009', 'major': 1, 'minor': 6, 'catalog': '2.4', 'package': '1.2.4'}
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
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            an adapter of this driver beside one of another: rtl8814au.client().adapter.list()
                -> {'adapters': [{'wiphy': 207, 'phy': 'phy0', 'interfaces': ['wlan0']}], 'other_drivers': 1}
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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            what the adapter offers now: rtl8814au.client().adapter.capabilities('phy0')
                -> {'wiphy': 207, 'phy': 'phy0', 'iftypes': ['adhoc', 'station', 'ap', 'monitor', 'p2p_client', 'p2p_go'], 'software_iftypes': ['monitor'], 'commands': ['NL80211_CMD_CONNECT', 'NL80211_CMD_DEL_PMKSA', 'NL80211_CMD_DISCONNECT', 'NL80211_CMD_FLUSH_PMKSA', 'NL80211_CMD_FRAME', 'NL80211_CMD_JOIN_IBSS', 'NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_NEW_KEY', 'NL80211_CMD_NEW_STATION', 'NL80211_CMD_REMAIN_ON_CHANNEL', 'NL80211_CMD_SET_BSS', 'NL80211_CMD_SET_CHANNEL', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_PMKSA', 'NL80211_CMD_SET_WIPHY_NETNS', 'NL80211_CMD_START_AP'], 'ciphers': ['WEP40', 'WEP104', 'TKIP', 'CCMP', 'AES_CMAC'], 'features': ['SAE', 'SCAN_FLUSH', 'ADVERTISE_CHAN_LIMITS'], 'ext_features': [], 'bands': {'2ghz': {'freqs': [2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484], 'disabled': [], 'widths': [20, 40], 'flags': {}}, '5ghz': {'freqs': [5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885], 'disabled': [], 'widths': [20, 40, 80], 'flags': {}}}}
        """
        return self._run('adapter.capabilities', {'adapter': adapter}, timeout_ms=timeout_ms)

    def wiphy_params(self, adapter: str, *, timeout_ms: int | None = None) -> Reply:
        """Read the wiphy parameters in force, as iw phy PHY info shows them: the short and long retry limits (transmissions of a frame), the RTS and fragmentation thresholds (bytes; null is off) and the coverage class, with the raw nl80211 values beside.

        Op adapter.wiphy_params. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            adapter: The adapter's phy name, or an interface on it. AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema WiphyParams; describe adapter.wiphy_params shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a module before rtw_api 1.5: cfg80211's defaults, never programmed: rtl8814au.client().adapter.wiphy_params('wlan0')
                -> {'wiphy': 207, 'phy': 'phy0', 'retry_short': 7, 'retry_long': 4, 'rts_threshold': None, 'frag_threshold': None, 'coverage_class': None, 'raw': {'retry_short': 7, 'retry_long': 4, 'rts_threshold': 4294967295, 'frag_threshold': 4294967295, 'coverage_class': None}, 'standing': 'reported'}
        """
        return self._run('adapter.wiphy_params', {'adapter': adapter}, timeout_ms=timeout_ms)

    def set_wiphy_params(self, adapter: str, *, retry_short: int | None = None, retry_long: int | None = None, rts_threshold: int | Any | None = None, frag_threshold: int | Any | None = None, coverage_class: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the wiphy parameters, as iw phy PHY set retry short N long N | rts N|off | frag N|off | coverage N: one NL80211_CMD_SET_WIPHY with what is given, taken whole or refused whole, then the values in force read back (adapter.wiphy_params).

        Op adapter.set_wiphy_params. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            adapter: The adapter's phy name, or an interface on it. AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            retry_short: Transmissions of a frame at or under the RTS threshold (nl80211 u8; the driver takes 1-63). integer; set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255.
            retry_long: Transmissions of a frame over the RTS threshold (nl80211 u8; the driver takes 1-63). integer; set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255.
            rts_threshold: Bytes: a frame longer than this goes out after RTS/CTS; off adds RTS to no frame. The threshold only adds RTS/CTS: ERP or HT protection and A-MPDU aggregation send RTS/CTS (or CTS-to-self) whatever it is. WiphyThreshold: bytes, or off (sent as (u32)-1).
            frag_threshold: Bytes: a frame longer than this is fragmented; off fragments none. WiphyThreshold: bytes, or off (sent as (u32)-1).
            coverage_class: The 802.11 coverage class (3 us of air propagation per step); this driver refuses it. integer; set by the SDK (what the nl80211 u8 carries; the driver's answer is its own): 0..255.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema WiphyParams; describe adapter.set_wiphy_params shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station's retry limits and RTS off: rtl8814au.client().adapter.set_wiphy_params('wlan0', retry_short=48, retry_long=48, rts_threshold='off')
                -> {'wiphy': 207, 'phy': 'phy0', 'retry_short': 48, 'retry_long': 48, 'rts_threshold': None, 'frag_threshold': None, 'coverage_class': None, 'raw': {'retry_short': 48, 'retry_long': 48, 'rts_threshold': 4294967295, 'frag_threshold': 4294967295, 'coverage_class': None}, 'standing': 'reported'}
        """
        return self._run('adapter.set_wiphy_params', {'adapter': adapter, 'retry_short': retry_short, 'retry_long': retry_long, 'rts_threshold': rts_threshold, 'frag_threshold': frag_threshold, 'coverage_class': coverage_class}, dry_run=dry_run, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the adapter's interface: rtl8814au.client().iface.list()
                -> {'interfaces': [{'ifname': 'wlan0', 'ifindex': 319, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}]}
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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a monitor interface: rtl8814au.client().iface.info('wlan0')
                -> {'ifname': 'wlan0', 'ifindex': 319, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01', 'freq': 2437, 'width': '20_noht', 'center_freq1': 2437, 'tx_power_mbm': None, 'channel_max_mbm': None, 'power_save': None, 'power_save_requested': False, 'up': True}
        """
        return self._run('iface.info', {'ifname': ifname}, timeout_ms=timeout_ms)

    def set_type(self, ifname: str, iftype: Literal['unspecified', 'adhoc', 'station', 'ap', 'ap_vlan', 'wds', 'monitor', 'mesh_point', 'p2p_client', 'p2p_go', 'p2p_device', 'ocb', 'nan'], *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Change an interface's type (`iftype`: station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.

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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            make a station interface a monitor (its link down first): rtl8814au.client().iface.set_type('wlan0', 'monitor', allow='disruptive')
                -> {'ifname': 'wlan0', 'ifindex': 319, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}
        """
        return self._run('iface.set_type', {'ifname': ifname, 'iftype': iftype}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_monitor_flags(self, ifname: str, flags: list[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']] | tuple[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active'], ...], *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it).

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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            ask for frames with a bad FCS: rtl8814au.client().iface.set_monitor_flags('wlan0', ['fcsfail'])
                -> {'ifname': 'wlan0', 'flags': ['fcsfail'], 'active': {'fcsfail_if': True, 'fcsfail_vif': False}}
            clear the flags of a station interface: rtl8814au.client().iface.set_monitor_flags('wlan0', [])
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('iface.set_monitor_flags', {'ifname': ifname, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_channel(self, ifname: str, freq: int, *, width: int | Literal['20_noht', '20', '40', '80', '80p80', '160', '5', '10', '1', '2', '4', '8', '16', '320'] = 20, center_freq1: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver.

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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the widest width the adapter offers on a free channel: rtl8814au.client().iface.set_channel('wlan0', 5180, width=80)
                -> {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'ifname': 'wlan0'}
            a frequency the adapter does not list: rtl8814au.client().iface.set_channel('wlan0', 5181, width=80)
                -> raises InvalidArgument (hint: its channels now (adapter.capabilities): 2ghz: 2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484; 5ghz: 5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885)
            a width wider than the band offers: rtl8814au.client().iface.set_channel('wlan0', 5180, width=160)
                -> raises InvalidArgument (hint: it offers 20, 40, 80 MHz there)
            on a station interface: rtl8814au.client().iface.set_channel('wlan0', 5180, width=80)
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: rtl8814au.client().iface.set_channel('wlan0', 5180, width=80)
                -> raises WrongState (hint: bring wlan0 up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a monitor vif beside the interface: rtl8814au.client().iface.add_monitor('phy0', 'mon0')
                -> {'ifname': 'mon0', 'ifindex': 320, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:02'}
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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            delete the monitor vif: rtl8814au.client().iface.del_('mon0', allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': True}
            it is already gone: rtl8814au.client().iface.del_('mon0', allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': False}
        """
        return self._run('iface.del', {'ifname': ifname}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_txpower(self, ifname: str, mode: Literal['automatic', 'limited', 'fixed'], *, mbm: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the TX power, as iw dev IF set txpower auto | limit MBM | fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request.

        Op iface.set_txpower. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            mode: TxPowerMode: nl80211's TX power settings (iw's auto, limit, fixed), one of nl80211_tx_power_setting's names: automatic, limited, fixed.
            mbm: The power for limited and fixed (required with them; automatic takes none). Mbm: A power in mBm (1/100 dBm) per transmit path; what the adapter may use on a channel is that channel's max_tx_power_mbm (reg.get), integer.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema TxPower; describe iface.set_txpower shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the automatic power: rtl8814au.client().iface.set_txpower('wlan0', 'automatic')
                -> {'ifname': 'wlan0', 'mode': 'automatic', 'mbm': None, 'scope': 'adapter', 'interfaces': ['wlan0'], 'tx_power_mbm': None, 'channel_max_mbm': None}
        """
        return self._run('iface.set_txpower', {'ifname': ifname, 'mode': mode, 'mbm': mbm}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_power_save(self, ifname: str, enabled: bool, *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Turn power save on or off, as iw dev IF set power_save on | off: the state cfg80211 keeps for the interface (GET_POWER_SAVE reads it back). A build of the driver with power save (LPS) enters it while the interface is a station linked to an AP; a build without it (the default) takes the request too and never sleeps: the state read back is the request, not what the radio does.

        Op iface.set_power_save. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            enabled: true turns power save on, false turns it off. boolean.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema PowerSave; describe iface.set_power_save shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            power save off on a station: rtl8814au.client().iface.set_power_save('wlan0', False)
                -> {'ifname': 'wlan0', 'enabled': False}
        """
        return self._run('iface.set_power_save', {'ifname': ifname, 'enabled': enabled}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_mac(self, ifname: str, mac: str, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Set an interface's MAC address, as ip link set IF address MAC: the driver takes it only while the interface is down, and the address is read back from GET_INTERFACE.

        Op iface.set_mac. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            mac: The new address, six colon-separated hex octets (any case; the result is lowercase). MacAddress, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceMac; describe iface.set_mac shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a new address on a down interface: rtl8814au.client().iface.set_mac('wlan0', '02:00:00:00:10:01', allow='disruptive')
                -> {'ifname': 'wlan0', 'mac': '02:00:00:00:10:01'}
        """
        return self._run('iface.set_mac', {'ifname': ifname, 'mac': mac}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_bitrates(self, ifname: str, *, bands: dict | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set or clear the TX rate mask of an interface, as iw dev IF set bitrates legacy-2.4 ... ht-mcs-5 ... vht-mcs-5 ... sgi-5 | lgi-5 (none: clear): per band, the legacy rates (Mbps), HT MCS indexes, VHT MCS per stream and the guard interval rate adaptation may pick from. A field not given keeps every rate of the band; no bands clears the mask.

        Op iface.set_bitrates. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            bands: The mask per band (2ghz, 5ghz, as adapter.capabilities names them); none or {} clears it. BitrateBands: band word (2ghz, 5ghz, ...) -> its mask, object.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Bitrates; describe iface.set_bitrates shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            OFDM rates only on 2.4 GHz: rtl8814au.client().iface.set_bitrates('wlan0', bands={'2ghz': {'legacy': [6, 12, 24, 54]}})
                -> {'ifname': 'wlan0', 'scope': 'interface', 'cleared': False, 'bands': {'2ghz': {'legacy_mbps': [6, 12, 24, 54], 'legacy_raw': [12, 24, 48, 108], 'ht_mcs': None, 'vht_mcs': None, 'vht_raw': None, 'gi': 'default'}}, 'standing': 'requested'}
        """
        return self._run('iface.set_bitrates', {'ifname': ifname, 'bands': bands}, dry_run=dry_run, timeout_ms=timeout_ms)

    def send_frame(self, ifname: str, frame: str, *, freq: int | None = None, wait_ms: int | None = None, dont_wait_for_ack: bool = False, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Send one management frame through cfg80211's own transmit path (NL80211_CMD_FRAME, the command wpa_supplicant and hostapd use for theirs): the caller's bytes go to the kernel as they are, on the interface's channel or on the frequency given, and the op answers the cookie the kernel's reply names for the frame and its TX status (acked or not) as the driver reported it, within the call's timeout.

        Op iface.send_frame. Safety: transmit. Privilege: CAP_NET_ADMIN. Idempotent: no. Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            ifname: Ifname, string.
            frame: The management frame as the hex text of its bytes, without its FCS, sent as it is. Only its first two octets are read, to check its type and subtype against the wiphy's TX frame types. string.
            freq: The frequency to send on, in MHz; by default the one the interface operates on, and none (the driver's current channel) when the interface reports none. A frequency other than the interface's goes with OFFCHANNEL_TX_OK where the wiphy advertises off-channel transmit, and alone where it does not (the driver answers it). Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            wait_ms: How long to stay on the frequency after the frame, in ms (NL80211_ATTR_DURATION); only on a wiphy that advertises off-channel transmit. integer; set by the SDK (NL80211_MIN_REMAIN_ON_CHANNEL_TIME is the kernel's floor; the ceiling is the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION, checked live): 10..4294967295.
            dont_wait_for_ack: true asks the driver not to wait for the acknowledgment (NL80211_ATTR_DONT_WAIT_FOR_ACK): the kernel then gives no cookie and the op waits for no status. boolean; default false.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema FrameSent; describe iface.send_frame shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a monitor interface: rtl8814au.client().iface.send_frame('wlan0', 'd000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee', allow='transmit')
                -> raises WrongState (hint: a monitor interface sends frames by injection, another path: monitor.inject; or make the interface a station first with iface.set_type)
            a station interface whose link is down: rtl8814au.client().iface.send_frame('wlan0', 'd000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee', allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a wait on a wiphy without off-channel transmit: rtl8814au.client().iface.send_frame('wlan0', 'd000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee', wait_ms=20, allow='transmit')
                -> raises Unsupported (hint: omit wait_ms)
        """
        return self._run('iface.send_frame', {'ifname': ifname, 'frame': frame, 'freq': freq, 'wait_ms': wait_ms, 'dont_wait_for_ack': dont_wait_for_ack}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the counters of an interface: rtl8814au.client().counters.read('wlan0')
                -> {'read_from': 'wlan0', 'labeled': True, 'counters': [{'name': 'rx_drop_agg_chain', 'value': 1, 'kind': 'counter', 'scope': 'primary', 'unit': 'transfers', 'domain': 'usb'}, {'name': 'rx_skip_crc_err', 'value': 2, 'kind': 'counter', 'scope': 'primary', 'unit': 'frames', 'domain': 'air'}, {'name': 'tx_acked', 'value': 3, 'kind': 'counter', 'scope': 'interface', 'unit': 'frames', 'domain': 'air'}], 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 319, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009', 'usb_devnum': 3}}
        """
        return self._run('counters.read', {'ifname': ifname, 'names': names, 'domain': domain}, timeout_ms=timeout_ms)

    def telemetry(self, ifname: str, *, previous: dict | None = None, timeout_ms: int | None = None) -> Reply:
        """The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.

        Op counters.telemetry. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            previous: The answer of an earlier counters.telemetry of this interface: its tick and boottime stamp, its raw block and its epoch; a tick or stamp this module never answered stays null. With it the answer says what changed between the two reads and measures the tick period when they name consecutive ticks; a previous whose epoch differs from this read's is reported incomparable. object.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Telemetry; describe counters.telemetry shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            one tick's telemetry of an interface: rtl8814au.client().counters.telemetry('wlan0')
                -> {'read_from': 'wlan0', 'labeled': True, 'tick': 41, 'tick_ns': 82000000000, 'age': {'ms': 2000, 'stale': False}, 'period_ms': {'nominal': 2000, 'observed': None, 'used': 2000}, 'raw': {'fa_cck': 800, 'fa_ofdm': 400, 'cca_cck': 200, 'cca_ofdm': 100, 'crc_ok_cck': 900, 'crc_err_cck': 100, 'crc_ok_ofdm': 950, 'crc_err_ofdm': 50, 'crc_ok_ht': 90, 'crc_err_ht': 10, 'crc_ok_vht': 80, 'crc_err_vht': 20, 'crc_ok_all': 2065, 'crc_err_all': 185, 'edcca_on': 1, 'nhm_ratio': 7, 'nhm_igi': 94, 'nhm_period': 500, 'nhm_sum': 118, 'nhm_stamp': 33, 'nhm_incl_cca': 1, 'nhm_incl_txon': 0, 'nhm_divider': 2, 'nhm_bin_00': 12, 'nhm_bin_01': 11, 'nhm_bin_02': 10, 'nhm_bin_03': 9, 'nhm_bin_04': 8, 'nhm_bin_05': 7, 'nhm_bin_06': 6, 'nhm_bin_07': 5, 'nhm_bin_08': 4, 'nhm_bin_09': 3, 'nhm_bin_10': 2, 'nhm_bin_11': 1, 'nhm_th_00': 90, 'nhm_th_01': 87, 'nhm_th_02': 84, 'nhm_th_03': 81, 'nhm_th_04': 78, 'nhm_th_05': 75, 'nhm_th_06': 72, 'nhm_th_07': 69, 'nhm_th_08': 66, 'nhm_th_09': 63, 'nhm_th_10': 60, 'clm_ratio': 23, 'clm_result': 2500, 'clm_period': 10000, 'clm_stamp': 44, 'phydm_tick': 41, 'phydm_tick_ns': 82000000000, 'phydm_period_ms': 2000, 'phydm_inits': 0, 'phydm_ticked': 1, 'phydm_fa_fresh': 1, 'cfo_khz': -3000, 'cfo_crystal_cap': 126, 'cfo_adjusted': 1}, 'derived': {'fa_per_s': {'cck': 400.0, 'ofdm': 200.0}, 'cca_per_s': {'cck': 100.0, 'ofdm': 50.0}, 'crc': {'cck': {'total_ppdus': 1000, 'err_pct': 10.0}, 'ofdm': {'total_ppdus': 1000, 'err_pct': 5.0}, 'ht': {'total_ppdus': 100, 'err_pct': 10.0}, 'vht': {'total_ppdus': 100, 'err_pct': 20.0}, 'all': {'total_ppdus': 2250, 'err_pct': 8.22}}, 'clm': {'busy_pct': 23, 'busy_ms': 10.0, 'period_ms': 40.0}, 'nhm': {'noise_pct': 7, 'bins_pct': [4.71, 4.31, 3.92, 3.53, 3.14, 2.75, 2.35, 1.96, 1.57, 1.18, 0.78, 0.39], 'period_ms': 2.0, 'igi': 94}, 'cfo': {'khz': -3000, 'crystal_cap': 126, 'adjusted': True}, 'edcca_on': True}, 'unsupported': [], 'unavailable': {'cfo': 'the carrier frequency offset is tracked only while a station interface is associated; wlan0 is a monitor interface'}, 'since': None, 'in_force': {'iftype': 'monitor', 'up': True, 'associated': None, 'freq_mhz': 2437, 'width': '20_noht', 'adaptivity_en_requested': None, 'phydm_hold_requested': None}, 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 319, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009', 'usb_devnum': 3}}
        """
        return self._run('counters.telemetry', {'ifname': ifname, 'previous': previous}, timeout_ms=timeout_ms)

    def watch(self, ifname: str, duration_ms: int, *, names: list[str] | tuple[str, ...] | None = None, timeout_ms: int | None = None) -> Reply:
        """Two reads of an interface's counters a window apart: their deltas, and the share of A-MPDUs that lost their first MPDU.

        Op counters.watch. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            duration_ms: How long to wait between the two reads, in milliseconds; more than the call has left (less the time the end read needs) is cut to it with a warning. integer; set by the SDK (an SDK bound on one watch): >= 1.
            names: Only these counters (default every counter of kind counter the module has); a gauge or a name the manifest does not know as a counter is refused. array; of string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema CountersWatch; describe counters.watch shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            two seconds of a monitor interface receiving A-MPDUs: rtl8814au.client().counters.watch('wlan0', 2000)
                -> {'read_from': 'wlan0', 'elapsed_ms': 2000, 'valid': True, 'invalid_reason': None, 'counters': [{'name': 'rx_drop_agg_chain', 'unit': 'transfers', 'start': 1, 'end': 1, 'delta': 0}, {'name': 'rx_skip_crc_err', 'unit': 'frames', 'start': 2, 'end': 2, 'delta': 0}, {'name': 'tx_acked', 'unit': 'frames', 'start': 3, 'end': 3, 'delta': 0}, {'name': 'rx_mon_ampdu_head', 'unit': 'PPDUs', 'start': 5000, 'end': 6000, 'delta': 1000}, {'name': 'rx_mon_ampdu_hit', 'unit': 'MPDUs', 'start': 15000, 'end': 18000, 'delta': 3000}, {'name': 'rx_mon_ampdu_orphan', 'unit': 'MPDUs', 'start': 40, 'end': 70, 'delta': 30}, {'name': 'rx_mon_ampdu_orphan_burst', 'unit': 'PPDUs', 'start': 4, 'end': 16, 'delta': 12}], 'head_loss': {'n': 1012, 'b': 0.011857707509881422, 'b_low': 0.006795875062274724, 'b_high': 0.020611547512268392, 'm': 0.007444168734491315, 'mpdus_per_burst': 3.9822134387351777, 'reason': None, 'absent': []}, 'receive_filter': {'state': 'default', 'changed': False, 'mon_fcsfail_if': 0, 'mon_fcsfail_vif': 0}, 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 319, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009', 'usb_devnum': 3}}
            a gauge named as a counter: rtl8814au.client().counters.watch('wlan0', 10, names=['mon_fcsfail_if'])
                -> raises InvalidArgument (hint: counters.read reads gauges and thresholds as they are now)
        """
        return self._run('counters.watch', {'ifname': ifname, 'duration_ms': duration_ms, 'names': names}, timeout_ms=timeout_ms)


class ClientStation(Namespace):
    """The station ops, every parameter explicit."""

    def list(self, ifname: str, *, timeout_ms: int | None = None) -> Reply:
        """The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time, flags and, on a station's link, the AP's beacon parameters, each null when the driver did not report it.

        Op station.list. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Stations; describe station.list shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station joined to an AP: rtl8814au.client().station.list('wlan0')
                -> {'ifname': 'wlan0', 'stations': [{'mac': '02:00:00:00:01:01', 'signal_dbm': -41, 'signal_avg_dbm': None, 'chain_signal_dbm': [-40, -43], 'inactive_ms': 120, 'connected_s': 3600, 'rx_bytes': 123456, 'tx_bytes': 654321, 'rx_packets': 1000, 'tx_packets': 900, 'tx_retries': 12, 'tx_failed': 3, 'tx_bitrate': {'kbps': 866700, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 2, 'width_mhz': 80, 'short_gi': True}, 'rx_bitrate': {'kbps': 390000, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 1, 'width_mhz': 80, 'short_gi': False}, 'bss_param': {'dtim_period': 3, 'beacon_interval_tu': 100, 'cts_protection': False, 'short_preamble': False, 'short_slot_time': True}, 'flags': {'authorized': True, 'short_preamble': None, 'wme': True, 'mfp': False, 'authenticated': True, 'tdls_peer': None, 'associated': True, 'spp_amsdu': None}}]}
        """
        return self._run('station.list', {'ifname': ifname}, timeout_ms=timeout_ms)

    def link(self, ifname: str, *, timeout_ms: int | None = None) -> Reply:
        """What `iw dev IF link` prints, from nl80211 alone: the BSS the interface is linked to (BSSID, SSID, frequency, beacon interval) and that AP's own entry (signal, rates, counts); not linked is a normal answer.

        Op station.link. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StationLink; describe station.link shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station associated with an AP: rtl8814au.client().station.link('wlan0')
                -> {'ifname': 'wlan0', 'connected': True, 'status': 'associated', 'bssid': '02:00:00:00:02:01', 'ssid': 'rtl8814au-test', 'freq_mhz': 2437, 'beacon_interval_tu': 100, 'station': {'mac': '02:00:00:00:02:01', 'signal_dbm': -41, 'signal_avg_dbm': None, 'chain_signal_dbm': [-40, -43], 'inactive_ms': 120, 'connected_s': 3600, 'rx_bytes': 123456, 'tx_bytes': 654321, 'rx_packets': 1000, 'tx_packets': 900, 'tx_retries': 12, 'tx_failed': 3, 'tx_bitrate': {'kbps': 866700, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 2, 'width_mhz': 80, 'short_gi': True}, 'rx_bitrate': {'kbps': 390000, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 1, 'width_mhz': 80, 'short_gi': False}, 'bss_param': {'dtim_period': 3, 'beacon_interval_tu': 100, 'cts_protection': False, 'short_preamble': False, 'short_slot_time': True}, 'flags': {'authorized': True, 'short_preamble': None, 'wme': True, 'mfp': False, 'authenticated': True, 'tdls_peer': None, 'associated': True, 'spp_amsdu': None}}}
            a monitor interface, linked to nothing: rtl8814au.client().station.link('wlan0')
                -> {'ifname': 'wlan0', 'connected': False, 'status': None, 'bssid': None, 'ssid': None, 'freq_mhz': None, 'beacon_interval_tu': None, 'station': None}
        """
        return self._run('station.link', {'ifname': ifname}, timeout_ms=timeout_ms)


class ClientScan(Namespace):
    """The scan ops, every parameter explicit."""

    def results(self, ifname: str, *, max_age_ms: int = 30000, timeout_ms: int | None = None) -> Reply:
        """The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh.

        Op scan.results. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            max_age_ms: integer; set by the SDK (a freshness window the SDK applies, not a kernel bound): >= 0; default 30000.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ScanResults; describe scan.results shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            one AP a scan found: rtl8814au.client().scan.results('wlan0')
                -> {'ifname': 'wlan0', 'max_age_ms': 30000, 'bsses': [{'bssid': '02:00:00:00:02:01', 'freq_mhz': 2437, 'signal_mbm': -4100, 'chain_signal_dbm': None, 'seen_ms_ago': 800, 'last_seen_boottime_ns': 5000000000, 'fresh': True, 'tsf': 123456789, 'beacon_tsf': 123456789, 'beacon_interval_tu': 100, 'capability': 1041, 'status': None, 'ssid': 'rtl8814au-test', 'probe_response_seen': False, 'ies': '000e72746c3838313461752d74657374010482848b96030106', 'beacon_ies': '000e72746c3838313461752d74657374010482848b96030106', 'elements': [{'id': 0, 'declared_len': 14, 'len': 14, 'hex': '72746c3838313461752d74657374'}, {'id': 1, 'declared_len': 4, 'len': 4, 'hex': '82848b96'}, {'id': 3, 'declared_len': 1, 'len': 1, 'hex': '06'}]}]}
        """
        return self._run('scan.results', {'ifname': ifname, 'max_age_ms': max_age_ms}, timeout_ms=timeout_ms)

    def run(self, ifname: str, *, ssids: list[str] | tuple[str, ...] | None = None, passive: bool = False, freqs: list[int] | tuple[int, ...] | None = None, dwell_tu: int | None = None, dwell_mandatory: bool = False, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Scan for BSSes, as iw dev IF scan: an active scan probes for the SSIDs given (by default any), a passive one listens; the op waits for the scan to end within the call's timeout and answers the scan results, each entry marked fresh when it was seen since the trigger.

        Op scan.run. Safety: transmit. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            ssids: The SSIDs an active scan probes for, each at most 32 bytes of UTF-8; an empty one is the wildcard (any SSID), the default. At most as many as the adapter takes in one scan (MAX_NUM_SCAN_SSIDS). array; of string.
            passive: true listens for beacons and sends no probe request (no SSID goes to the driver); not with ssids. boolean; default false.
            freqs: The channels to scan, in MHz; by default every channel. Each must be a channel of the adapter not disabled now. array; of Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            dwell_tu: The time to stay on each channel, in TUs of 1024 us (NL80211_ATTR_MEASUREMENT_DURATION, iw scan duration N); by default the driver's own. Only for an adapter whose wiphy advertises SET_SCAN_DWELL (adapter.capabilities ext_features). integer; set by the SDK (what the nl80211 u16 carries (0 names no dwell: omit the param); the driver's own range is its answer): 1..65535.
            dwell_mandatory: true asks for exactly dwell_tu on each channel, not at most (NL80211_ATTR_MEASUREMENT_DURATION_MANDATORY); only with dwell_tu. boolean; default false.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ScanRun; describe scan.run shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station interface whose link is down: rtl8814au.client().scan.run('wlan0', allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('scan.run', {'ifname': ifname, 'ssids': ssids, 'passive': passive, 'freqs': freqs, 'dwell_tu': dwell_tu, 'dwell_mandatory': dwell_mandatory}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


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
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            one parameter: rtl8814au.client().params.read(names=['rtw_drv_log_level'])
                -> {'labeled': True, 'params': [{'name': 'rtw_drv_log_level', 'value': '1', 'type': 'uint', 'perm': '0644', 'live': True, 'read_after_load': True, 'default': '1', 'text': 'Log level: 0 = none, 1 = always ... 5 = debug; 6 and above count as 5 (see above)'}]}
        """
        return self._run('params.read', {'names': names}, timeout_ms=timeout_ms)

    def set(self, name: str, value: int | str, *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Write a module parameter the driver reads after load (params.read shows it as live: true) through /sys/module/MODULE/parameters, and read it back. A parameter read only at load, or read-only, is refused with nothing written (wrong_state: the module is loaded); its hint says how to set it at load. In force until the module is reloaded.

        Op params.set. Safety: reversible. Privilege: root. Idempotent: yes.

        Args:
            name: ParamName, string.
            value: An integer for an int or uint parameter, text for a charp parameter. integer/string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ParamSet; describe params.set shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a live parameter, to the value it has: rtl8814au.client().params.set('rtw_drv_log_level', '1')
                -> {'name': 'rtw_drv_log_level', 'value': '1', 'requested': '1'}
            a parameter read only at load time: rtl8814au.client().params.set('rtw_led_ctrl', '1')
                -> raises WrongState (hint: set it when the module loads: modprobe 8814au rtw_led_ctrl=1, or a line \"options 8814au rtw_led_ctrl=1\" in /etc/modprobe.d/8814au.conf; the module must be unloaded first (modprobe -r 8814au), and every adapter of this driver goes away until it loads again)
        """
        return self._run('params.set', {'name': name, 'value': value}, dry_run=dry_run, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the module of this tree: rtl8814au.client().monitor.profile('wlan0')
                -> {'flags': {'fcsfail': 'honored', 'plcpfail': 'accepted_ignored', 'control': 'accepted_ignored', 'other_bss': 'accepted_ignored', 'cook_frames': 'accepted_ignored', 'active': 'refused'}, 'active': {'fcsfail_if': False, 'fcsfail_vif': False}, 'radiotap_rx': {'always': ['it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rx_flags'], 'conditional': [{'field': 'rate_kbps', 'condition': 'in->rate <= RTW_RTAP_RATE_OFDM_LAST'}, {'field': 'mcs', 'condition': 'in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST'}, {'field': 'vht', 'condition': 'in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST'}, {'field': 'signal_dbm', 'condition': 'in->have_signal'}, {'field': 'antenna', 'condition': '!chains'}, {'field': 'chains', 'condition': 'per-chain words present'}, {'field': 'ampdu_ref', 'condition': 'in->in_ampdu'}, {'field': 'vendor', 'condition': '!left && vendor'}, {'field': 'quality', 'condition': '!left && vendor'}], 'never': []}, 'radiotap_tx': {'fields': ['flags', 'tx_flags', 'data_retries', 'rate', 'mcs', 'vht']}, 'tx_status': 'absent', 'tsft': 'absent', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
            a module that reports no rtw_api: rtl8814au.client().monitor.profile('wlan0')
                -> {'flags': {'fcsfail': 'unknown', 'plcpfail': 'unknown', 'control': 'unknown', 'other_bss': 'unknown', 'cook_frames': 'unknown', 'active': 'refused'}, 'active': {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}, 'radiotap_rx': None, 'radiotap_tx': None, 'tx_status': 'unknown', 'tsft': 'unknown', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
        """
        return self._run('monitor.profile', {'ifname': ifname}, timeout_ms=timeout_ms)

    def sample(self, ifname: str, *, max_frames: int = 16, wait_ms: int = 2000, payload: bool = False, timeout_ms: int | None = None) -> Reply:
        """Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.

        Op monitor.sample. Safety: read. Privilege: CAP_NET_RAW. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            ifname: Ifname, string.
            max_frames: integer; set by the SDK (an SDK bound on one call's work): 1..1000; default 16.
            wait_ms: How long to wait for max_frames frames; the sample ends with capture.ended timeout after it. The call's timeout_ms bounds it: a longer wait is cut to the time the call has left, with a warning. integer; set by the SDK (an SDK bound on one call's wait): 1..60000; default 2000.
            payload: Also return rtap_raw, dot11 (hex) and fcs_len per frame. boolean; default false.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Sample; describe monitor.sample shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: rtl8814au.client().monitor.sample('wlan0')
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: rtl8814au.client().monitor.sample('wlan0')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('monitor.sample', {'ifname': ifname, 'max_frames': max_frames, 'wait_ms': wait_ms, 'payload': payload}, timeout_ms=timeout_ms)

    def inject(self, ifname: str, *, frames: list[str] | tuple[str, ...] | None = None, pcap: str | None = None, count: int = 1, interval_ms: int = 0, tx: dict | None = None, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Send frames out of a monitor interface: every one behind a radiotap header carrying the transmit vector this driver honors (a legacy rate, an HT MCS or a VHT vector, no-ACK, a retry count), a plan of frames sent once or count times, paced or flat out, from a list of frames or a capture file; the answer counts what the kernel accepted.

        Op monitor.inject. Safety: transmit. Privilege: CAP_NET_RAW. Idempotent: no. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            ifname: Ifname, string.
            frames: The plan: frames as the hex text of their 802.11 bytes, no FCS (the hardware appends its own). Exactly one of frames and pcap. array; of string.
            pcap: Absolute path of a capture file to read the plan from: pcap or pcapng whose link type is 127 (radiotap: each header is stepped over by its own length and its FCS removed when its flags say one is there) or 105 (802.11). Exactly one of frames and pcap. string.
            count: How many times the whole plan is sent: a plan of 2 frames with count 3 sends 6. integer; set by the SDK (an SDK bound on one call's work): 1..1000000; default 1.
            interval_ms: Milliseconds between the sends of two frames (0: as fast as the driver's transmit pool accepts). The call's timeout_ms bounds the whole run: at it the loop stops without error, stopped_at_deadline says so and a warning counts what went out. integer; set by the SDK (an SDK bound on one call's work): 0..60000; default 0.
            tx: object.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Injection; describe monitor.inject shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: rtl8814au.client().monitor.inject('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: rtl8814au.client().monitor.inject('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a probe request, once, asking no ACK: rtl8814au.client().monitor.inject('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], tx={'no_ack': True}, allow='transmit')
                -> {'sent': 1, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0, 'bytes': 26, 'elapsed_ns': 0, 'stopped_at_deadline': False, 'path': 'send', 'qdisc_bypass': True, 'pps': None}
        """
        return self._run('monitor.inject', {'ifname': ifname, 'frames': frames, 'pcap': pcap, 'count': count, 'interval_ms': interval_ms, 'tx': tx}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def capture(self, ifname: str, path: str, *, format: Literal['pcapng', 'pcap'] = 'pcapng', snaplen: int | None = None, duration_ms: int | None = None, max_frames: int | None = None, max_bytes: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.

        Op monitor.capture. Safety: read. Privilege: CAP_NET_RAW. Idempotent: no. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            ifname: Ifname, string.
            path: Absolute path of the file to create. An existing file is never overwritten (invalid_argument). string.
            format: set by the SDK (the file formats the engine writes): one of \"pcapng\", \"pcap\"; default \"pcapng\".
            snaplen: Bytes stored per frame, cut in the kernel; absent = whole frames. integer; set by the SDK (a byte count a capture file's 32-bit snap length holds): 1..4294967295.
            duration_ms: Checked once per ring block, so the capture may run one block retire time past it; capture.duration_ms is the time it ran. integer; set by the SDK (an SDK bound on one capture's length): 1..3600000.
            max_frames: Exact: the file holds at most this many frames. integer; set by the SDK (an SDK bound on one call's work): >= 1.
            max_bytes: Bounds the file size, headers included; the record that would cross it is not written. integer; set by the SDK (a file must hold its headers): >= 4096.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema CaptureFile; describe monitor.capture shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: rtl8814au.client().monitor.capture('wlan0', '/var/tmp/capture.pcapng', duration_ms=10000)
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: rtl8814au.client().monitor.capture('wlan0', '/var/tmp/capture.pcapng', duration_ms=10000)
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('monitor.capture', {'ifname': ifname, 'path': path, 'format': format, 'snaplen': snaplen, 'duration_ms': duration_ms, 'max_frames': max_frames, 'max_bytes': max_bytes}, dry_run=dry_run, timeout_ms=timeout_ms)

    def exchange(self, ifname: str, *, frames: list[str] | tuple[str, ...] | None = None, pcap: str | None = None, count: int = 1, interval_ms: int = 0, tx: dict | None = None, window_ms: int = 200, match: dict | None = None, max_answers: int = 64, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back.

        Op monitor.exchange. Safety: transmit. Privilege: CAP_NET_RAW. Idempotent: no. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            ifname: Ifname, string.
            frames: The request: frames as the hex text of their 802.11 bytes, no FCS (the hardware appends its own). Exactly one of frames and pcap. array; of string.
            pcap: Absolute path of a capture file to read the request from: pcap or pcapng whose link type is 127 (radiotap) or 105 (802.11). Exactly one of frames and pcap. string.
            count: How many times the whole request is sent: a plan of 2 frames with count 3 sends 6. integer; set by the SDK (an SDK bound on one call's work): 1..1000000; default 1.
            interval_ms: Milliseconds between the sends of two frames (0: as fast as the driver's transmit pool accepts). The window is timed from the last send of the plan. integer; set by the SDK (an SDK bound on one call's work): 0..60000; default 0.
            tx: object.
            window_ms: Milliseconds to keep listening after the last send; the window opens at the first one. The call's timeout_ms bounds the whole call: at it the window closes early, stopped_at_deadline says so and a warning names the milliseconds it did listen. integer; set by the SDK (an SDK bound on one call's listening): 1..60000; default 200.
            match: Which received frames count as answers; the keys are ANDed and every one is optional: addr1, addr2 and addr3 (MACs in the 02:00:00:00:00:01 form, case anywhere allowed), type (0 management, 1 control, 2 data) and subtype as the frame control field numbers them, seq (the 12-bit sequence number) and dialog_token (the byte an action frame carries behind category and action; a frame that is not an action frame carries none). Absent or empty: frames addressed to the interface, addr1 equal to the sent frames' addr2, which is where a station points the answer to a probe it heard. object; set by the SDK (the rule keys the description names): any.
            max_answers: The most answers to keep (the first ones heard); a rule that keeps matching afterwards is counted and said in a warning, not returned. integer; set by the SDK (an SDK bound on one call's work): 1..1024; default 64.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Exchange; describe monitor.exchange shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: rtl8814au.client().monitor.exchange('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: rtl8814au.client().monitor.exchange('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a probe request, once, on an adapter that hears nothing: rtl8814au.client().monitor.exchange('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> {'sent': 1, 'errors': 0, 'first_errno': None, 'answers': [], 'self_rx': {'heard': False, 'count': 0, 'first_ts_ns': None}, 'window_ms': 200, 'stopped_at_deadline': False}
            a probe request, once, on an adapter that hears its own frames: rtl8814au.client().monitor.exchange('wlan0', frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> {'sent': 1, 'errors': 0, 'first_errno': None, 'answers': [], 'self_rx': {'heard': True, 'count': 1, 'first_ts_ns': 1765239400000000000}, 'window_ms': 200, 'stopped_at_deadline': False}
        """
        return self._run('monitor.exchange', {'ifname': ifname, 'frames': frames, 'pcap': pcap, 'count': count, 'interval_ms': interval_ms, 'tx': tx, 'window_ms': window_ms, 'match': match, 'max_answers': max_answers}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            take the link down: rtl8814au.client().link.set_state('wlan0', False, allow='disruptive')
                -> {'ifname': 'wlan0', 'up': False}
        """
        return self._run('link.set_state', {'ifname': ifname, 'up': up}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class ClientReg(Namespace):
    """The reg ops, every parameter explicit."""

    def get(self, *, adapter: str | None = None, timeout_ms: int | None = None) -> Reply:
        """The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.

        Op reg.get. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            adapter: Only this adapter (default: every adapter of this driver). AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Regulatory; describe reg.get shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the domain in force: rtl8814au.client().reg.get()
                -> {'global': {'alpha2': '00', 'dfs_region': 'unset', 'rules': [{'start_khz': 2402000, 'end_khz': 2472000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}, {'start_khz': 2457000, 'end_khz': 2482000, 'max_bw_khz': 20000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir', 'auto_bw']}, {'start_khz': 2474000, 'end_khz': 2494000, 'max_bw_khz': 20000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ofdm', 'no_ir']}, {'start_khz': 5170000, 'end_khz': 5250000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir', 'auto_bw']}, {'start_khz': 5250000, 'end_khz': 5330000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['dfs', 'no_ir', 'auto_bw']}, {'start_khz': 5490000, 'end_khz': 5730000, 'max_bw_khz': 160000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['dfs', 'no_ir']}, {'start_khz': 5735000, 'end_khz': 5835000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}, {'start_khz': 57240000, 'end_khz': 63720000, 'max_bw_khz': 2160000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 0, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}]}, 'adapters': [{'wiphy': 207, 'phy': 'phy0', 'regdomain': {'alpha2': '99', 'dfs_region': 'unset', 'rules': [{'start_khz': 2402000, 'end_khz': 2472000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}, {'start_khz': 2457000, 'end_khz': 2482000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}, {'start_khz': 5140000, 'end_khz': 5860000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 3000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}]}, 'self_managed': False, 'channels': [{'freq': 2412, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2417, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2422, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2427, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2432, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2437, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2442, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2447, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2452, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2457, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2462, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2467, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2472, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2484, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5180, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5200, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5220, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5240, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5260, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5280, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5300, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5320, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5500, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5520, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5540, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5560, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5580, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5600, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5620, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5640, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5660, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5680, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5700, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5720, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5745, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5765, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5785, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5805, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5825, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5845, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5865, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5885, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}], 'plan': None}]}
        """
        return self._run('reg.get', {'adapter': adapter}, timeout_ms=timeout_ms)

    def set(self, alpha2: str, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Tell the kernel the country to use, as iw reg set ALPHA2 (00 = world): a user regulatory hint, system-wide, for every wireless adapter of the machine. The kernel applies a hint asynchronously and may drop it (a code its regulatory database lacks, a hint that comes while an earlier one is not yet applied); the op sends it, waits for the global domain to change and for each adapter that reports its channel plan to take the country, then reads the domain back with the adapters' channels. The result says what the kernel has in force, not what was asked.

        Op reg.set. Safety: persistent. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            alpha2: Alpha2: An ISO 3166-1 alpha-2 country code in capitals, or 00 for the world domain, string; set by the SDK (the SDK takes a country in capitals, the regulatory database's own form (the kernel's check also lets lowercase letters through)): any.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'persistent', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema RegulatorySet; describe reg.set shows it), with .changed and .previous.

        Raises:
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the domain already in force: rtl8814au.client().reg.set('00', allow='persistent')
                -> {'global': {'alpha2': '00', 'dfs_region': 'unset', 'rules': [{'start_khz': 2402000, 'end_khz': 2472000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}, {'start_khz': 2457000, 'end_khz': 2482000, 'max_bw_khz': 20000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir', 'auto_bw']}, {'start_khz': 2474000, 'end_khz': 2494000, 'max_bw_khz': 20000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ofdm', 'no_ir']}, {'start_khz': 5170000, 'end_khz': 5250000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir', 'auto_bw']}, {'start_khz': 5250000, 'end_khz': 5330000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['dfs', 'no_ir', 'auto_bw']}, {'start_khz': 5490000, 'end_khz': 5730000, 'max_bw_khz': 160000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['dfs', 'no_ir']}, {'start_khz': 5735000, 'end_khz': 5835000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}, {'start_khz': 57240000, 'end_khz': 63720000, 'max_bw_khz': 2160000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 0, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}]}, 'adapters': [{'wiphy': 207, 'phy': 'phy0', 'regdomain': {'alpha2': '99', 'dfs_region': 'unset', 'rules': [{'start_khz': 2402000, 'end_khz': 2472000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}, {'start_khz': 2457000, 'end_khz': 2482000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}, {'start_khz': 5140000, 'end_khz': 5860000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 3000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}]}, 'self_managed': False, 'channels': [{'freq': 2412, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2417, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2422, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2427, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2432, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2437, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2442, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2447, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2452, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2457, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2462, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2467, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2472, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2484, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5180, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5200, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5220, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5240, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5260, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5280, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5300, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5320, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5500, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5520, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5540, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5560, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5580, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5600, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5620, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5640, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5660, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5680, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5700, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5720, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5745, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5765, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5785, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5805, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5825, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5845, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5865, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5885, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}], 'plan': None}], 'requested': '00', 'in_force': True}
        """
        return self._run('reg.set', {'alpha2': alpha2}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class ClientSta(Namespace):
    """The sta ops, every parameter explicit."""

    def status(self, ifname: str, *, ctrl_dir: str = '/run/wpa_supplicant', timeout_ms: int | None = None) -> Reply:
        """The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one.

        Op sta.status. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            ctrl_dir: The daemon's control directory (its ctrl_interface DIR); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StaStatus; describe sta.status shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station connected to a network: rtl8814au.client().sta.status('wlan0')
                -> {'ifname': 'wlan0', 'wpa_state': 'COMPLETED', 'bssid': '02:00:00:00:00:a1', 'ssid': 'example-net', 'freq': 2437, 'network_id': 0, 'ours': True, 'key_mgmt': 'WPA2-PSK', 'pairwise_cipher': 'CCMP', 'group_cipher': 'CCMP', 'ip_address': '192.0.2.10'}
            no wpa_supplicant on the interface: rtl8814au.client().sta.status('wlan0')
                -> raises Unavailable (hint: wpa_supplicant is not running on wlan0 with its control interface in /run/wpa_supplicant; the SDK does not start it: start it with a ctrl_interface (for one: wpa_supplicant -B -i wlan0 -c CONF, with ctrl_interface=/run/wpa_supplicant in CONF), or name the directory it uses (ctrl_dir))
        """
        return self._run('sta.status', {'ifname': ifname, 'ctrl_dir': ctrl_dir}, timeout_ms=timeout_ms)

    def connect(self, ifname: str, ssid: str, security: Literal['open', 'wpa2-psk', 'sae', 'wpa2-psk+sae'], *, passphrase: str | None = None, bssid: str | None = None, freq: int | None = None, ctrl_dir: str = '/run/wpa_supplicant', dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Join a network through the wpa_supplicant running on an interface of this driver: add the network (ssid, the key management of its security, the passphrase, management frame protection, optionally a BSSID and a frequency), select it, and wait for wpa_supplicant to report the outcome. The result is the station state after it (as sta.status shows it).

        Op sta.connect. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            ssid: The network's SSID as text (its UTF-8 bytes, 1 to 32). string.
            security: StaSecurity: open: key_mgmt NONE; wpa2-psk: WPA-PSK, PMF optional; sae: SAE (WPA3-Personal), PMF required; wpa2-psk+sae: both (WPA3 transition), PMF optional, set by the SDK (the security setups sta.connect builds a wpa_supplicant network for): one of \"open\", \"wpa2-psk\", \"sae\", \"wpa2-psk+sae\".
            passphrase: The network's passphrase (wpa2-psk and wpa2-psk+sae: 8 to 63 bytes, as wpa_supplicant measures the quoted psk; sae: the SAE password, 1 to 8192 bytes, the bound of one control command); none for open. Passphrase: text with no control characters (the SDK's guard: 1 to 8192 characters, one control command's worth, any script); the bounds that bite are the daemon's, measured in bytes, which the op checks against the security: a WPA2 passphrase is 8 to 63 bytes of it, an SAE password 1 to 8192 bytes, string.
            bssid: Join only this BSS. Bssid: a BSS's MAC address, colon hex, string.
            freq: Scan and join only on this frequency (scan_freq and freq_list): a channel the adapter lists and has not disabled (invalid_argument otherwise, nothing sent); a radar or no-IR one warns. integer.
            ctrl_dir: The daemon's control directory (its ctrl_interface DIR); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StaStatus; describe sta.connect shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            join a WPA2 network: rtl8814au.client().sta.connect('wlan0', 'example-net', 'wpa2-psk', passphrase='example passphrase', allow='disruptive')
                -> {'ifname': 'wlan0', 'wpa_state': 'COMPLETED', 'bssid': '02:00:00:00:00:a1', 'ssid': 'example-net', 'freq': 2437, 'network_id': 0, 'ours': True, 'key_mgmt': 'WPA2-PSK', 'pairwise_cipher': 'CCMP', 'group_cipher': 'CCMP', 'ip_address': '192.0.2.10'}
            the network refuses the passphrase: rtl8814au.client().sta.connect('wlan0', 'example-net', 'wpa2-psk', passphrase='not the passphrase', allow='disruptive')
                -> raises InvalidArgument (hint: give the network's passphrase)
        """
        return self._run('sta.connect', {'ifname': ifname, 'ssid': ssid, 'security': security, 'passphrase': passphrase, 'bssid': bssid, 'freq': freq, 'ctrl_dir': ctrl_dir}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def disconnect(self, ifname: str, *, ctrl_dir: str = '/run/wpa_supplicant', dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Disconnect the station wpa_supplicant runs on an interface of this driver (DISCONNECT) and remove the networks sta.connect added (REMOVE_NETWORK, by id, only those whose id_str is rtl8814au); the result is the station state after it (as sta.status shows it).

        Op sta.disconnect. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            ctrl_dir: The daemon's control directory (its ctrl_interface DIR); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StaStatus; describe sta.disconnect shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            leave the network sta.connect joined: rtl8814au.client().sta.disconnect('wlan0', allow='disruptive')
                -> {'ifname': 'wlan0', 'wpa_state': 'DISCONNECTED', 'bssid': None, 'ssid': None, 'freq': None, 'network_id': None, 'ours': False, 'key_mgmt': None, 'pairwise_cipher': None, 'group_cipher': None, 'ip_address': None}
        """
        return self._run('sta.disconnect', {'ifname': ifname, 'ctrl_dir': ctrl_dir}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class ClientAp(Namespace):
    """The ap ops, every parameter explicit."""

    def status(self, ifname: str, *, ctrl_dir: str = '/run/hostapd', timeout_ms: int | None = None) -> Reply:
        """The access point hostapd runs on an interface of this driver (its STATUS and station list over the control socket): state, the BSS (ssid, bssid, freq, channel) and every associated client with its flags (AUTH, ASSOC, AUTHORIZED, ...), AID, signal, inactivity and connected time.

        Op ap.status. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ifname: Ifname, string.
            ctrl_dir: The daemon's control directory (its ctrl_interface); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ApStatus; describe ap.status shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            an access point with two clients: rtl8814au.client().ap.status('wlan0')
                -> {'ifname': 'wlan0', 'state': 'ENABLED', 'ssid': 'example-ap', 'bssid': '02:00:00:00:00:01', 'freq': 2437, 'channel': 6, 'clients': [{'mac': '02:00:00:00:00:10', 'flags': ['AUTH', 'ASSOC', 'AUTHORIZED', 'WMM', 'HT'], 'aid': 1, 'signal_dbm': -41, 'inactive_ms': 300, 'connected_s': 42}, {'mac': '02:00:00:00:00:11', 'flags': ['AUTH', 'ASSOC'], 'aid': 2, 'signal_dbm': -67, 'inactive_ms': 300, 'connected_s': 42}]}
        """
        return self._run('ap.status', {'ifname': ifname, 'ctrl_dir': ctrl_dir}, timeout_ms=timeout_ms)


class ClientEvents(Namespace):
    """The events ops, every parameter explicit."""

    def watch(self, adapter: str, duration_ms: int, *, max_events: int = 256, kinds: list[Literal['connect', 'roam', 'disconnect', 'station_new', 'station_del', 'ch_switch', 'ch_switch_started', 'mic_failure', 'iface_new', 'iface_del', 'iface_type', 'link', 'reg_change', 'channel']] | tuple[Literal['connect', 'roam', 'disconnect', 'station_new', 'station_del', 'ch_switch', 'ch_switch_started', 'mic_failure', 'iface_new', 'iface_del', 'iface_type', 'link', 'reg_change', 'channel'], ...] | None = None, channel_poll_ms: int = 1000, timeout_ms: int | None = None) -> Reply:
        """Watch one adapter for a bounded time and deliver its events: from nl80211's mlme multicast group a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; from its config group an interface added, removed or changed in type; from its regulatory group a regulatory change; from rtnetlink's link group a link going up or down; and, by polling the interfaces' channels, a channel change no message reports; each event says whether this driver or only the kernel can have sent it, or the SDK's poll observed it.

        Op events.watch. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            adapter: The adapter to watch: its wiphy, and the interfaces it has when the watch opens and gains or loses while it runs. AdapterRef: A wiphy name (phy0) or the name of any interface on the adapter, string.
            duration_ms: How long to watch, in milliseconds; more than the call has left is cut to it with a warning. integer; set by the SDK (an SDK bound on one watch): >= 1.
            max_events: Stop once this many events have been delivered (ended max_events). integer; set by the SDK (an SDK bound on one watch): 1..4096; default 256.
            kinds: Deliver only these kinds (default: every kind but channel, which only a watch that names it polls for). Name each kind once. default null.
            channel_poll_ms: How often a watch of channel reads the interfaces' channels, in milliseconds (one interface dump each time, and one more when the window ends); not read by a watch whose kinds do not name channel, the default watch included. integer; set by the SDK (an SDK bound on one watch): >= 100; default 1000.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema EventWatch; describe events.watch shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a disconnect of the station, as the kernel reported it: rtl8814au.client().events.watch('wlan0', 5000, max_events=1)
                -> {'wiphy': 207, 'events': [{'kind': 'disconnect', 't_ms': 0, 'wiphy': 207, 'ifindex': 319, 'ifname': 'wlan0', 'cmd': 'NL80211_CMD_DISCONNECT', 'emitted_by': 'driver', 'data': {'reason_code': None, 'by_ap': True}, 'old': None, 'absent': ['reason_code']}], 'ended': 'max_events', 'elapsed_ms': 0, 'lost': False, 'overruns': 0, 'groups': ['config', 'mlme', 'regulatory'], 'rtnetlink': ['RTMGRP_LINK'], 'channel_polls': 0}
            the same kind named twice: rtl8814au.client().events.watch('wlan0', 5000, kinds=['roam', 'roam'])
                -> raises InvalidArgument (hint: events.watch takes a set of kind names)
        """
        return self._run('events.watch', {'adapter': adapter, 'duration_ms': duration_ms, 'max_events': max_events, 'kinds': kinds, 'channel_poll_ms': channel_poll_ms}, timeout_ms=timeout_ms)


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
        self.station = ClientStation(self, None)
        self.scan = ClientScan(self, None)
        self.params = ClientParams(self, None)
        self.monitor = ClientMonitor(self, None)
        self.link = ClientLink(self, None)
        self.reg = ClientReg(self, None)
        self.sta = ClientSta(self, None)
        self.ap = ClientAp(self, None)
        self.events = ClientEvents(self, None)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the module of this tree: Monitor('wlan0').profile()
                -> {'flags': {'fcsfail': 'honored', 'plcpfail': 'accepted_ignored', 'control': 'accepted_ignored', 'other_bss': 'accepted_ignored', 'cook_frames': 'accepted_ignored', 'active': 'refused'}, 'active': {'fcsfail_if': False, 'fcsfail_vif': False}, 'radiotap_rx': {'always': ['it_len', 'flags', 'fcs_included', 'fcs_ok', 'wep', 'frag', 'freq', 'band', 'modulation', 'rx_flags'], 'conditional': [{'field': 'rate_kbps', 'condition': 'in->rate <= RTW_RTAP_RATE_OFDM_LAST'}, {'field': 'mcs', 'condition': 'in->rate >= RTW_RTAP_RATE_HT_FIRST && in->rate <= RTW_RTAP_RATE_HT_LAST'}, {'field': 'vht', 'condition': 'in->rate >= RTW_RTAP_RATE_VHT_FIRST && in->rate <= RTW_RTAP_RATE_VHT_LAST'}, {'field': 'signal_dbm', 'condition': 'in->have_signal'}, {'field': 'antenna', 'condition': '!chains'}, {'field': 'chains', 'condition': 'per-chain words present'}, {'field': 'ampdu_ref', 'condition': 'in->in_ampdu'}, {'field': 'vendor', 'condition': '!left && vendor'}, {'field': 'quality', 'condition': '!left && vendor'}], 'never': []}, 'radiotap_tx': {'fields': ['flags', 'tx_flags', 'data_retries', 'rate', 'mcs', 'vht']}, 'tx_status': 'absent', 'tsft': 'absent', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
            a module that reports no rtw_api: Monitor('wlan0').profile()
                -> {'flags': {'fcsfail': 'unknown', 'plcpfail': 'unknown', 'control': 'unknown', 'other_bss': 'unknown', 'cook_frames': 'unknown', 'active': 'refused'}, 'active': {'fcsfail_if': 'unknown', 'fcsfail_vif': 'unknown'}, 'radiotap_rx': None, 'radiotap_tx': None, 'tx_status': 'unknown', 'tsft': 'unknown', 'capture_engine': {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python', 'writer': 'python'}}
        """
        return self._run('monitor.profile', {'ifname': self._subject}, timeout_ms=timeout_ms)

    def sample(self, *, max_frames: int = 16, wait_ms: int = 2000, payload: bool = False, timeout_ms: int | None = None) -> Reply:
        """Read a bounded number of frames from a monitor interface and return each one's radiotap fields as parsed against the manifest, with the kernel's receive timestamp; the raw header and 802.11 bytes on request; a capture report says how the capture ended, what the kernel stored and dropped, and which engine ran.

        Op monitor.sample. Safety: read. Privilege: CAP_NET_RAW. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            max_frames: integer; set by the SDK (an SDK bound on one call's work): 1..1000; default 16.
            wait_ms: How long to wait for max_frames frames; the sample ends with capture.ended timeout after it. The call's timeout_ms bounds it: a longer wait is cut to the time the call has left, with a warning. integer; set by the SDK (an SDK bound on one call's wait): 1..60000; default 2000.
            payload: Also return rtap_raw, dot11 (hex) and fcs_len per frame. boolean; default false.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Sample; describe monitor.sample shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: Monitor('wlan0').sample()
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: Monitor('wlan0').sample()
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('monitor.sample', {'ifname': self._subject, 'max_frames': max_frames, 'wait_ms': wait_ms, 'payload': payload}, timeout_ms=timeout_ms)

    def inject(self, *, frames: list[str] | tuple[str, ...] | None = None, pcap: str | None = None, count: int = 1, interval_ms: int = 0, tx: dict | None = None, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Send frames out of a monitor interface: every one behind a radiotap header carrying the transmit vector this driver honors (a legacy rate, an HT MCS or a VHT vector, no-ACK, a retry count), a plan of frames sent once or count times, paced or flat out, from a list of frames or a capture file; the answer counts what the kernel accepted.

        Op monitor.inject. Safety: transmit. Privilege: CAP_NET_RAW. Idempotent: no. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            frames: The plan: frames as the hex text of their 802.11 bytes, no FCS (the hardware appends its own). Exactly one of frames and pcap. array; of string.
            pcap: Absolute path of a capture file to read the plan from: pcap or pcapng whose link type is 127 (radiotap: each header is stepped over by its own length and its FCS removed when its flags say one is there) or 105 (802.11). Exactly one of frames and pcap. string.
            count: How many times the whole plan is sent: a plan of 2 frames with count 3 sends 6. integer; set by the SDK (an SDK bound on one call's work): 1..1000000; default 1.
            interval_ms: Milliseconds between the sends of two frames (0: as fast as the driver's transmit pool accepts). The call's timeout_ms bounds the whole run: at it the loop stops without error, stopped_at_deadline says so and a warning counts what went out. integer; set by the SDK (an SDK bound on one call's work): 0..60000; default 0.
            tx: object.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Injection; describe monitor.inject shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: Monitor('wlan0').inject(frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: Monitor('wlan0').inject(frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a probe request, once, asking no ACK: Monitor('wlan0').inject(frames=['40003c00ffffffffffff02000000000102000000000100000000'], tx={'no_ack': True}, allow='transmit')
                -> {'sent': 1, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0, 'bytes': 26, 'elapsed_ns': 0, 'stopped_at_deadline': False, 'path': 'send', 'qdisc_bypass': True, 'pps': None}
        """
        return self._run('monitor.inject', {'ifname': self._subject, 'frames': frames, 'pcap': pcap, 'count': count, 'interval_ms': interval_ms, 'tx': tx}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def capture(self, path: str, *, format: Literal['pcapng', 'pcap'] = 'pcapng', snaplen: int | None = None, duration_ms: int | None = None, max_frames: int | None = None, max_bytes: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Capture frames from a monitor interface into a new pcap or pcapng file until a bound is reached (a duration, a frame count or a file size; at least one is required), and return what was written with the capture report. The frames go from the kernel's ring to the file unparsed; a pcapng file names the module that captured it (rtw_api, srcversion, capture profile) in its interface block.

        Op monitor.capture. Safety: read. Privilege: CAP_NET_RAW. Idempotent: no. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            path: Absolute path of the file to create. An existing file is never overwritten (invalid_argument). string.
            format: set by the SDK (the file formats the engine writes): one of \"pcapng\", \"pcap\"; default \"pcapng\".
            snaplen: Bytes stored per frame, cut in the kernel; absent = whole frames. integer; set by the SDK (a byte count a capture file's 32-bit snap length holds): 1..4294967295.
            duration_ms: Checked once per ring block, so the capture may run one block retire time past it; capture.duration_ms is the time it ran. integer; set by the SDK (an SDK bound on one capture's length): 1..3600000.
            max_frames: Exact: the file holds at most this many frames. integer; set by the SDK (an SDK bound on one call's work): >= 1.
            max_bytes: Bounds the file size, headers included; the record that would cross it is not written. integer; set by the SDK (a file must hold its headers): >= 4096.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema CaptureFile; describe monitor.capture shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: Monitor('wlan0').capture('/var/tmp/capture.pcapng', duration_ms=10000)
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: Monitor('wlan0').capture('/var/tmp/capture.pcapng', duration_ms=10000)
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('monitor.capture', {'ifname': self._subject, 'path': path, 'format': format, 'snaplen': snaplen, 'duration_ms': duration_ms, 'max_frames': max_frames, 'max_bytes': max_bytes}, dry_run=dry_run, timeout_ms=timeout_ms)

    def exchange(self, *, frames: list[str] | tuple[str, ...] | None = None, pcap: str | None = None, count: int = 1, interval_ms: int = 0, tx: dict | None = None, window_ms: int = 200, match: dict | None = None, max_answers: int = 64, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Send frames out of a monitor interface and collect what answers them: the capture of the same interface is open before the send, and every frame the match rule takes within the window after the last send comes back with its kernel receive time and its delta from the send, with whether the radio heard its own frames come back.

        Op monitor.exchange. Safety: transmit. Privilege: CAP_NET_RAW. Idempotent: no. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type). Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            frames: The request: frames as the hex text of their 802.11 bytes, no FCS (the hardware appends its own). Exactly one of frames and pcap. array; of string.
            pcap: Absolute path of a capture file to read the request from: pcap or pcapng whose link type is 127 (radiotap) or 105 (802.11). Exactly one of frames and pcap. string.
            count: How many times the whole request is sent: a plan of 2 frames with count 3 sends 6. integer; set by the SDK (an SDK bound on one call's work): 1..1000000; default 1.
            interval_ms: Milliseconds between the sends of two frames (0: as fast as the driver's transmit pool accepts). The window is timed from the last send of the plan. integer; set by the SDK (an SDK bound on one call's work): 0..60000; default 0.
            tx: object.
            window_ms: Milliseconds to keep listening after the last send; the window opens at the first one. The call's timeout_ms bounds the whole call: at it the window closes early, stopped_at_deadline says so and a warning names the milliseconds it did listen. integer; set by the SDK (an SDK bound on one call's listening): 1..60000; default 200.
            match: Which received frames count as answers; the keys are ANDed and every one is optional: addr1, addr2 and addr3 (MACs in the 02:00:00:00:00:01 form, case anywhere allowed), type (0 management, 1 control, 2 data) and subtype as the frame control field numbers them, seq (the 12-bit sequence number) and dialog_token (the byte an action frame carries behind category and action; a frame that is not an action frame carries none). Absent or empty: frames addressed to the interface, addr1 equal to the sent frames' addr2, which is where a station points the answer to a probe it heard. object; set by the SDK (the rule keys the description names): any.
            max_answers: The most answers to keep (the first ones heard); a rule that keeps matching afterwards is counted and said in a warning, not returned. integer; set by the SDK (an SDK bound on one call's work): 1..1024; default 64.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Exchange; describe monitor.exchange shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            on a station interface: Monitor('wlan0').exchange(frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: Monitor('wlan0').exchange(frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a probe request, once, on an adapter that hears nothing: Monitor('wlan0').exchange(frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> {'sent': 1, 'errors': 0, 'first_errno': None, 'answers': [], 'self_rx': {'heard': False, 'count': 0, 'first_ts_ns': None}, 'window_ms': 200, 'stopped_at_deadline': False}
            a probe request, once, on an adapter that hears its own frames: Monitor('wlan0').exchange(frames=['40003c00ffffffffffff02000000000102000000000100000000'], allow='transmit')
                -> {'sent': 1, 'errors': 0, 'first_errno': None, 'answers': [], 'self_rx': {'heard': True, 'count': 1, 'first_ts_ns': 1765239400000000000}, 'window_ms': 200, 'stopped_at_deadline': False}
        """
        return self._run('monitor.exchange', {'ifname': self._subject, 'frames': frames, 'pcap': pcap, 'count': count, 'interval_ms': interval_ms, 'tx': tx, 'window_ms': window_ms, 'match': match, 'max_answers': max_answers}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the counters of an interface: Interface('wlan0').counters.read()
                -> {'read_from': 'wlan0', 'labeled': True, 'counters': [{'name': 'rx_drop_agg_chain', 'value': 1, 'kind': 'counter', 'scope': 'primary', 'unit': 'transfers', 'domain': 'usb'}, {'name': 'rx_skip_crc_err', 'value': 2, 'kind': 'counter', 'scope': 'primary', 'unit': 'frames', 'domain': 'air'}, {'name': 'tx_acked', 'value': 3, 'kind': 'counter', 'scope': 'interface', 'unit': 'frames', 'domain': 'air'}], 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 319, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009', 'usb_devnum': 3}}
        """
        return self._run('counters.read', {'ifname': self._subject, 'names': names, 'domain': domain}, timeout_ms=timeout_ms)

    def telemetry(self, *, previous: dict | None = None, timeout_ms: int | None = None) -> Reply:
        """The phydm tick's computed values for an interface: per-PHY-type FA/CCA/CRC32 counts, the noise histogram, channel load, carrier frequency offset and the gain they were measured at, each raw as the baseband computed it plus what the SDK derives from it (per-second rates, error percentages, kHz), with the state they were computed in and the diff against a previous read.

        Op counters.telemetry. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            previous: The answer of an earlier counters.telemetry of this interface: its tick and boottime stamp, its raw block and its epoch; a tick or stamp this module never answered stays null. With it the answer says what changed between the two reads and measures the tick period when they name consecutive ticks; a previous whose epoch differs from this read's is reported incomparable. object.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Telemetry; describe counters.telemetry shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            one tick's telemetry of an interface: Interface('wlan0').counters.telemetry()
                -> {'read_from': 'wlan0', 'labeled': True, 'tick': 41, 'tick_ns': 82000000000, 'age': {'ms': 2000, 'stale': False}, 'period_ms': {'nominal': 2000, 'observed': None, 'used': 2000}, 'raw': {'fa_cck': 800, 'fa_ofdm': 400, 'cca_cck': 200, 'cca_ofdm': 100, 'crc_ok_cck': 900, 'crc_err_cck': 100, 'crc_ok_ofdm': 950, 'crc_err_ofdm': 50, 'crc_ok_ht': 90, 'crc_err_ht': 10, 'crc_ok_vht': 80, 'crc_err_vht': 20, 'crc_ok_all': 2065, 'crc_err_all': 185, 'edcca_on': 1, 'nhm_ratio': 7, 'nhm_igi': 94, 'nhm_period': 500, 'nhm_sum': 118, 'nhm_stamp': 33, 'nhm_incl_cca': 1, 'nhm_incl_txon': 0, 'nhm_divider': 2, 'nhm_bin_00': 12, 'nhm_bin_01': 11, 'nhm_bin_02': 10, 'nhm_bin_03': 9, 'nhm_bin_04': 8, 'nhm_bin_05': 7, 'nhm_bin_06': 6, 'nhm_bin_07': 5, 'nhm_bin_08': 4, 'nhm_bin_09': 3, 'nhm_bin_10': 2, 'nhm_bin_11': 1, 'nhm_th_00': 90, 'nhm_th_01': 87, 'nhm_th_02': 84, 'nhm_th_03': 81, 'nhm_th_04': 78, 'nhm_th_05': 75, 'nhm_th_06': 72, 'nhm_th_07': 69, 'nhm_th_08': 66, 'nhm_th_09': 63, 'nhm_th_10': 60, 'clm_ratio': 23, 'clm_result': 2500, 'clm_period': 10000, 'clm_stamp': 44, 'phydm_tick': 41, 'phydm_tick_ns': 82000000000, 'phydm_period_ms': 2000, 'phydm_inits': 0, 'phydm_ticked': 1, 'phydm_fa_fresh': 1, 'cfo_khz': -3000, 'cfo_crystal_cap': 126, 'cfo_adjusted': 1}, 'derived': {'fa_per_s': {'cck': 400.0, 'ofdm': 200.0}, 'cca_per_s': {'cck': 100.0, 'ofdm': 50.0}, 'crc': {'cck': {'total_ppdus': 1000, 'err_pct': 10.0}, 'ofdm': {'total_ppdus': 1000, 'err_pct': 5.0}, 'ht': {'total_ppdus': 100, 'err_pct': 10.0}, 'vht': {'total_ppdus': 100, 'err_pct': 20.0}, 'all': {'total_ppdus': 2250, 'err_pct': 8.22}}, 'clm': {'busy_pct': 23, 'busy_ms': 10.0, 'period_ms': 40.0}, 'nhm': {'noise_pct': 7, 'bins_pct': [4.71, 4.31, 3.92, 3.53, 3.14, 2.75, 2.35, 1.96, 1.57, 1.18, 0.78, 0.39], 'period_ms': 2.0, 'igi': 94}, 'cfo': {'khz': -3000, 'crystal_cap': 126, 'adjusted': True}, 'edcca_on': True}, 'unsupported': [], 'unavailable': {'cfo': 'the carrier frequency offset is tracked only while a station interface is associated; wlan0 is a monitor interface'}, 'since': None, 'in_force': {'iftype': 'monitor', 'up': True, 'associated': None, 'freq_mhz': 2437, 'width': '20_noht', 'adaptivity_en_requested': None, 'phydm_hold_requested': None}, 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 319, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009', 'usb_devnum': 3}}
        """
        return self._run('counters.telemetry', {'ifname': self._subject, 'previous': previous}, timeout_ms=timeout_ms)

    def watch(self, duration_ms: int, *, names: list[str] | tuple[str, ...] | None = None, timeout_ms: int | None = None) -> Reply:
        """Two reads of an interface's counters a window apart: their deltas, and the share of A-MPDUs that lost their first MPDU.

        Op counters.watch. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            duration_ms: How long to wait between the two reads, in milliseconds; more than the call has left (less the time the end read needs) is cut to it with a warning. integer; set by the SDK (an SDK bound on one watch): >= 1.
            names: Only these counters (default every counter of kind counter the module has); a gauge or a name the manifest does not know as a counter is refused. array; of string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema CountersWatch; describe counters.watch shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            two seconds of a monitor interface receiving A-MPDUs: Interface('wlan0').counters.watch(2000)
                -> {'read_from': 'wlan0', 'elapsed_ms': 2000, 'valid': True, 'invalid_reason': None, 'counters': [{'name': 'rx_drop_agg_chain', 'unit': 'transfers', 'start': 1, 'end': 1, 'delta': 0}, {'name': 'rx_skip_crc_err', 'unit': 'frames', 'start': 2, 'end': 2, 'delta': 0}, {'name': 'tx_acked', 'unit': 'frames', 'start': 3, 'end': 3, 'delta': 0}, {'name': 'rx_mon_ampdu_head', 'unit': 'PPDUs', 'start': 5000, 'end': 6000, 'delta': 1000}, {'name': 'rx_mon_ampdu_hit', 'unit': 'MPDUs', 'start': 15000, 'end': 18000, 'delta': 3000}, {'name': 'rx_mon_ampdu_orphan', 'unit': 'MPDUs', 'start': 40, 'end': 70, 'delta': 30}, {'name': 'rx_mon_ampdu_orphan_burst', 'unit': 'PPDUs', 'start': 4, 'end': 16, 'delta': 12}], 'head_loss': {'n': 1012, 'b': 0.011857707509881422, 'b_low': 0.006795875062274724, 'b_high': 0.020611547512268392, 'm': 0.007444168734491315, 'mpdus_per_burst': 3.9822134387351777, 'reason': None, 'absent': []}, 'receive_filter': {'state': 'default', 'changed': False, 'mon_fcsfail_if': 0, 'mon_fcsfail_vif': 0}, 'epoch': {'boot_id': '00000000-0000-4000-8000-000000000000', 'ifindex': 319, 'srcversion': '0123456789ABCDEF0123456', 'rtw_api': '1.6+0512b244a009', 'usb_devnum': 3}}
            a gauge named as a counter: Interface('wlan0').counters.watch(10, names=['mon_fcsfail_if'])
                -> raises InvalidArgument (hint: counters.read reads gauges and thresholds as they are now)
        """
        return self._run('counters.watch', {'ifname': self._subject, 'duration_ms': duration_ms, 'names': names}, timeout_ms=timeout_ms)


class InterfaceStation(Namespace):
    """The station ops of one Interface."""

    def list(self, *, timeout_ms: int | None = None) -> Reply:
        """The stations an interface knows (the GET_STATION dump): a station's AP, an AP's clients; per peer signal, rates, packet and byte counts, retries, inactive and connected time, flags and, on a station's link, the AP's beacon parameters, each null when the driver did not report it.

        Op station.list. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Stations; describe station.list shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station joined to an AP: Interface('wlan0').station.list()
                -> {'ifname': 'wlan0', 'stations': [{'mac': '02:00:00:00:01:01', 'signal_dbm': -41, 'signal_avg_dbm': None, 'chain_signal_dbm': [-40, -43], 'inactive_ms': 120, 'connected_s': 3600, 'rx_bytes': 123456, 'tx_bytes': 654321, 'rx_packets': 1000, 'tx_packets': 900, 'tx_retries': 12, 'tx_failed': 3, 'tx_bitrate': {'kbps': 866700, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 2, 'width_mhz': 80, 'short_gi': True}, 'rx_bitrate': {'kbps': 390000, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 1, 'width_mhz': 80, 'short_gi': False}, 'bss_param': {'dtim_period': 3, 'beacon_interval_tu': 100, 'cts_protection': False, 'short_preamble': False, 'short_slot_time': True}, 'flags': {'authorized': True, 'short_preamble': None, 'wme': True, 'mfp': False, 'authenticated': True, 'tdls_peer': None, 'associated': True, 'spp_amsdu': None}}]}
        """
        return self._run('station.list', {'ifname': self._subject}, timeout_ms=timeout_ms)

    def link(self, *, timeout_ms: int | None = None) -> Reply:
        """What `iw dev IF link` prints, from nl80211 alone: the BSS the interface is linked to (BSSID, SSID, frequency, beacon interval) and that AP's own entry (signal, rates, counts); not linked is a normal answer.

        Op station.link. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StationLink; describe station.link shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station associated with an AP: Interface('wlan0').station.link()
                -> {'ifname': 'wlan0', 'connected': True, 'status': 'associated', 'bssid': '02:00:00:00:02:01', 'ssid': 'rtl8814au-test', 'freq_mhz': 2437, 'beacon_interval_tu': 100, 'station': {'mac': '02:00:00:00:02:01', 'signal_dbm': -41, 'signal_avg_dbm': None, 'chain_signal_dbm': [-40, -43], 'inactive_ms': 120, 'connected_s': 3600, 'rx_bytes': 123456, 'tx_bytes': 654321, 'rx_packets': 1000, 'tx_packets': 900, 'tx_retries': 12, 'tx_failed': 3, 'tx_bitrate': {'kbps': 866700, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 2, 'width_mhz': 80, 'short_gi': True}, 'rx_bitrate': {'kbps': 390000, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 1, 'width_mhz': 80, 'short_gi': False}, 'bss_param': {'dtim_period': 3, 'beacon_interval_tu': 100, 'cts_protection': False, 'short_preamble': False, 'short_slot_time': True}, 'flags': {'authorized': True, 'short_preamble': None, 'wme': True, 'mfp': False, 'authenticated': True, 'tdls_peer': None, 'associated': True, 'spp_amsdu': None}}}
            a monitor interface, linked to nothing: Interface('wlan0').station.link()
                -> {'ifname': 'wlan0', 'connected': False, 'status': None, 'bssid': None, 'ssid': None, 'freq_mhz': None, 'beacon_interval_tu': None, 'station': None}
        """
        return self._run('station.link', {'ifname': self._subject}, timeout_ms=timeout_ms)


class InterfaceScan(Namespace):
    """The scan ops of one Interface."""

    def results(self, *, max_age_ms: int = 30000, timeout_ms: int | None = None) -> Reply:
        """The BSSes an interface's wiphy has seen (the GET_SCAN dump; nothing is scanned): frequency, signal, beacon fields, status, SSID, the information elements raw and as elements with their declared lengths, and whether each entry is fresh.

        Op scan.results. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            max_age_ms: integer; set by the SDK (a freshness window the SDK applies, not a kernel bound): >= 0; default 30000.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ScanResults; describe scan.results shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            one AP a scan found: Interface('wlan0').scan.results()
                -> {'ifname': 'wlan0', 'max_age_ms': 30000, 'bsses': [{'bssid': '02:00:00:00:02:01', 'freq_mhz': 2437, 'signal_mbm': -4100, 'chain_signal_dbm': None, 'seen_ms_ago': 800, 'last_seen_boottime_ns': 5000000000, 'fresh': True, 'tsf': 123456789, 'beacon_tsf': 123456789, 'beacon_interval_tu': 100, 'capability': 1041, 'status': None, 'ssid': 'rtl8814au-test', 'probe_response_seen': False, 'ies': '000e72746c3838313461752d74657374010482848b96030106', 'beacon_ies': '000e72746c3838313461752d74657374010482848b96030106', 'elements': [{'id': 0, 'declared_len': 14, 'len': 14, 'hex': '72746c3838313461752d74657374'}, {'id': 1, 'declared_len': 4, 'len': 4, 'hex': '82848b96'}, {'id': 3, 'declared_len': 1, 'len': 1, 'hex': '06'}]}]}
        """
        return self._run('scan.results', {'ifname': self._subject, 'max_age_ms': max_age_ms}, timeout_ms=timeout_ms)

    def run(self, *, ssids: list[str] | tuple[str, ...] | None = None, passive: bool = False, freqs: list[int] | tuple[int, ...] | None = None, dwell_tu: int | None = None, dwell_mandatory: bool = False, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Scan for BSSes, as iw dev IF scan: an active scan probes for the SSIDs given (by default any), a passive one listens; the op waits for the scan to end within the call's timeout and answers the scan results, each entry marked fresh when it was seen since the trigger.

        Op scan.run. Safety: transmit. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ssids: The SSIDs an active scan probes for, each at most 32 bytes of UTF-8; an empty one is the wildcard (any SSID), the default. At most as many as the adapter takes in one scan (MAX_NUM_SCAN_SSIDS). array; of string.
            passive: true listens for beacons and sends no probe request (no SSID goes to the driver); not with ssids. boolean; default false.
            freqs: The channels to scan, in MHz; by default every channel. Each must be a channel of the adapter not disabled now. array; of Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            dwell_tu: The time to stay on each channel, in TUs of 1024 us (NL80211_ATTR_MEASUREMENT_DURATION, iw scan duration N); by default the driver's own. Only for an adapter whose wiphy advertises SET_SCAN_DWELL (adapter.capabilities ext_features). integer; set by the SDK (what the nl80211 u16 carries (0 names no dwell: omit the param); the driver's own range is its answer): 1..65535.
            dwell_mandatory: true asks for exactly dwell_tu on each channel, not at most (NL80211_ATTR_MEASUREMENT_DURATION_MANDATORY); only with dwell_tu. boolean; default false.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ScanRun; describe scan.run shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station interface whose link is down: Interface('wlan0').scan.run(allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('scan.run', {'ifname': self._subject, 'ssids': ssids, 'passive': passive, 'freqs': freqs, 'dwell_tu': dwell_tu, 'dwell_mandatory': dwell_mandatory}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            take the link down: Interface('wlan0').link.set_state(False, allow='disruptive')
                -> {'ifname': 'wlan0', 'up': False}
        """
        return self._run('link.set_state', {'ifname': self._subject, 'up': up}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class InterfaceSta(Namespace):
    """The sta ops of one Interface."""

    def status(self, *, ctrl_dir: str = '/run/wpa_supplicant', timeout_ms: int | None = None) -> Reply:
        """The station state wpa_supplicant reports for an interface of this driver (its STATUS over the control socket): wpa_state, the BSS (bssid, ssid, freq), the network in use (network_id, and ours when sta.connect added it), key management, the pairwise and group ciphers, and the IP address when the daemon knows one.

        Op sta.status. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ctrl_dir: The daemon's control directory (its ctrl_interface DIR); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StaStatus; describe sta.status shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station connected to a network: Interface('wlan0').sta.status()
                -> {'ifname': 'wlan0', 'wpa_state': 'COMPLETED', 'bssid': '02:00:00:00:00:a1', 'ssid': 'example-net', 'freq': 2437, 'network_id': 0, 'ours': True, 'key_mgmt': 'WPA2-PSK', 'pairwise_cipher': 'CCMP', 'group_cipher': 'CCMP', 'ip_address': '192.0.2.10'}
            no wpa_supplicant on the interface: Interface('wlan0').sta.status()
                -> raises Unavailable (hint: wpa_supplicant is not running on wlan0 with its control interface in /run/wpa_supplicant; the SDK does not start it: start it with a ctrl_interface (for one: wpa_supplicant -B -i wlan0 -c CONF, with ctrl_interface=/run/wpa_supplicant in CONF), or name the directory it uses (ctrl_dir))
        """
        return self._run('sta.status', {'ifname': self._subject, 'ctrl_dir': ctrl_dir}, timeout_ms=timeout_ms)

    def connect(self, ssid: str, security: Literal['open', 'wpa2-psk', 'sae', 'wpa2-psk+sae'], *, passphrase: str | None = None, bssid: str | None = None, freq: int | None = None, ctrl_dir: str = '/run/wpa_supplicant', dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Join a network through the wpa_supplicant running on an interface of this driver: add the network (ssid, the key management of its security, the passphrase, management frame protection, optionally a BSSID and a frequency), select it, and wait for wpa_supplicant to report the outcome. The result is the station state after it (as sta.status shows it).

        Op sta.connect. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ssid: The network's SSID as text (its UTF-8 bytes, 1 to 32). string.
            security: StaSecurity: open: key_mgmt NONE; wpa2-psk: WPA-PSK, PMF optional; sae: SAE (WPA3-Personal), PMF required; wpa2-psk+sae: both (WPA3 transition), PMF optional, set by the SDK (the security setups sta.connect builds a wpa_supplicant network for): one of \"open\", \"wpa2-psk\", \"sae\", \"wpa2-psk+sae\".
            passphrase: The network's passphrase (wpa2-psk and wpa2-psk+sae: 8 to 63 bytes, as wpa_supplicant measures the quoted psk; sae: the SAE password, 1 to 8192 bytes, the bound of one control command); none for open. Passphrase: text with no control characters (the SDK's guard: 1 to 8192 characters, one control command's worth, any script); the bounds that bite are the daemon's, measured in bytes, which the op checks against the security: a WPA2 passphrase is 8 to 63 bytes of it, an SAE password 1 to 8192 bytes, string.
            bssid: Join only this BSS. Bssid: a BSS's MAC address, colon hex, string.
            freq: Scan and join only on this frequency (scan_freq and freq_list): a channel the adapter lists and has not disabled (invalid_argument otherwise, nothing sent); a radar or no-IR one warns. integer.
            ctrl_dir: The daemon's control directory (its ctrl_interface DIR); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StaStatus; describe sta.connect shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            join a WPA2 network: Interface('wlan0').sta.connect('example-net', 'wpa2-psk', passphrase='example passphrase', allow='disruptive')
                -> {'ifname': 'wlan0', 'wpa_state': 'COMPLETED', 'bssid': '02:00:00:00:00:a1', 'ssid': 'example-net', 'freq': 2437, 'network_id': 0, 'ours': True, 'key_mgmt': 'WPA2-PSK', 'pairwise_cipher': 'CCMP', 'group_cipher': 'CCMP', 'ip_address': '192.0.2.10'}
            the network refuses the passphrase: Interface('wlan0').sta.connect('example-net', 'wpa2-psk', passphrase='not the passphrase', allow='disruptive')
                -> raises InvalidArgument (hint: give the network's passphrase)
        """
        return self._run('sta.connect', {'ifname': self._subject, 'ssid': ssid, 'security': security, 'passphrase': passphrase, 'bssid': bssid, 'freq': freq, 'ctrl_dir': ctrl_dir}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def disconnect(self, *, ctrl_dir: str = '/run/wpa_supplicant', dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Disconnect the station wpa_supplicant runs on an interface of this driver (DISCONNECT) and remove the networks sta.connect added (REMOVE_NETWORK, by id, only those whose id_str is rtl8814au); the result is the station state after it (as sta.status shows it).

        Op sta.disconnect. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            ctrl_dir: The daemon's control directory (its ctrl_interface DIR); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema StaStatus; describe sta.disconnect shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            leave the network sta.connect joined: Interface('wlan0').sta.disconnect(allow='disruptive')
                -> {'ifname': 'wlan0', 'wpa_state': 'DISCONNECTED', 'bssid': None, 'ssid': None, 'freq': None, 'network_id': None, 'ours': False, 'key_mgmt': None, 'pairwise_cipher': None, 'group_cipher': None, 'ip_address': None}
        """
        return self._run('sta.disconnect', {'ifname': self._subject, 'ctrl_dir': ctrl_dir}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


class InterfaceAp(Namespace):
    """The ap ops of one Interface."""

    def status(self, *, ctrl_dir: str = '/run/hostapd', timeout_ms: int | None = None) -> Reply:
        """The access point hostapd runs on an interface of this driver (its STATUS and station list over the control socket): state, the BSS (ssid, bssid, freq, channel) and every associated client with its flags (AUTH, ASSOC, AUTHORIZED, ...), AID, signal, inactivity and connected time.

        Op ap.status. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            ctrl_dir: The daemon's control directory (its ctrl_interface); the socket is CTRL_DIR/IFNAME. CtrlDir: An absolute directory of a daemon's control sockets (its ctrl_interface), printable ASCII without spaces; the socket path stays inside the 104 bytes a unix socket address holds, string.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema ApStatus; describe ap.status shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            an access point with two clients: Interface('wlan0').ap.status()
                -> {'ifname': 'wlan0', 'state': 'ENABLED', 'ssid': 'example-ap', 'bssid': '02:00:00:00:00:01', 'freq': 2437, 'channel': 6, 'clients': [{'mac': '02:00:00:00:00:10', 'flags': ['AUTH', 'ASSOC', 'AUTHORIZED', 'WMM', 'HT'], 'aid': 1, 'signal_dbm': -41, 'inactive_ms': 300, 'connected_s': 42}, {'mac': '02:00:00:00:00:11', 'flags': ['AUTH', 'ASSOC'], 'aid': 2, 'signal_dbm': -67, 'inactive_ms': 300, 'connected_s': 42}]}
        """
        return self._run('ap.status', {'ifname': self._subject, 'ctrl_dir': ctrl_dir}, timeout_ms=timeout_ms)


class Interface(InterfaceBase):
    """A network interface of this driver, by name (Interface('wlan0')): the ops that take an ifname."""

    def __init__(self, ifname, *, client=None):
        InterfaceBase.__init__(self, ifname, client)
        self.monitor = Monitor(self._subject, client=self._client)
        self.counters = InterfaceCounters(self._client, self._subject)
        self.station = InterfaceStation(self._client, self._subject)
        self.scan = InterfaceScan(self._client, self._subject)
        self.link = InterfaceLink(self._client, self._subject)
        self.sta = InterfaceSta(self._client, self._subject)
        self.ap = InterfaceAp(self._client, self._subject)

    def info(self, *, timeout_ms: int | None = None) -> Reply:
        """One interface: type, MAC, operating frequency and width, TX power level, link state.

        Op iface.info. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceInfo; describe iface.info shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a monitor interface: Interface('wlan0').info()
                -> {'ifname': 'wlan0', 'ifindex': 319, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01', 'freq': 2437, 'width': '20_noht', 'center_freq1': 2437, 'tx_power_mbm': None, 'channel_max_mbm': None, 'power_save': None, 'power_save_requested': False, 'up': True}
        """
        return self._run('iface.info', {'ifname': self._subject}, timeout_ms=timeout_ms)

    def set_type(self, iftype: Literal['unspecified', 'adhoc', 'station', 'ap', 'ap_vlan', 'wds', 'monitor', 'mesh_point', 'p2p_client', 'p2p_go', 'p2p_device', 'ocb', 'nan'], *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Change an interface's type (`iftype`: station, monitor, ap, adhoc), as iw dev IF set type. A type change to monitor starts with no monitor flags.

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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            make a station interface a monitor (its link down first): Interface('wlan0').set_type('monitor', allow='disruptive')
                -> {'ifname': 'wlan0', 'ifindex': 319, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}
        """
        return self._run('iface.set_type', {'ifname': self._subject, 'iftype': iftype}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_monitor_flags(self, flags: list[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active']] | tuple[Literal['fcsfail', 'plcpfail', 'control', 'other_bss', 'cook_frames', 'active'], ...], *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the monitor flags of a monitor interface, as iw dev IF set monitor FLAGS: the flags given replace the old ones ([] clears them). v1 offers fcsfail only, the one flag this driver reads; it is refused (nothing sent) on a module that does not read it, and so is any request on the monitor vif of such a module (its driver would apply it to the adapter's interface). On a module that reads no flag, [] is already in force: nothing is sent (the driver would re-open the interface for it).

        Op iface.set_monitor_flags. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes. Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type).

        Args:
            flags: array; of MonitorFlag: nl80211's monitor flags; which ones the loaded driver reads is its build's to say (monitor.profile flags, checked at call time), one of nl80211_mntr_flags's names: fcsfail, plcpfail, control, other_bss, cook_frames, active.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema MonitorFlagsState; describe iface.set_monitor_flags shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            ask for frames with a bad FCS: Interface('wlan0').set_monitor_flags(['fcsfail'])
                -> {'ifname': 'wlan0', 'flags': ['fcsfail'], 'active': {'fcsfail_if': True, 'fcsfail_vif': False}}
            clear the flags of a station interface: Interface('wlan0').set_monitor_flags([])
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
        """
        return self._run('iface.set_monitor_flags', {'ifname': self._subject, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_channel(self, freq: int, *, width: int | Literal['20_noht', '20', '40', '80', '80p80', '160', '5', '10', '1', '2', '4', '8', '16', '320'] = 20, center_freq1: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Tune a monitor interface: frequency in MHz, width in MHz and, where the frequency alone does not say it, the center frequency; the frequencies and widths this adapter offers now are in adapter.capabilities, and any other is refused before sending with invalid_argument (a channel the regulatory domain disables too, as the kernel would answer EINVAL). The result is the channel read back from the driver.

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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the widest width the adapter offers on a free channel: Interface('wlan0').set_channel(5180, width=80)
                -> {'freq': 5180, 'width': 80, 'center_freq1': 5210, 'ifname': 'wlan0'}
            a frequency the adapter does not list: Interface('wlan0').set_channel(5181, width=80)
                -> raises InvalidArgument (hint: its channels now (adapter.capabilities): 2ghz: 2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484; 5ghz: 5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885)
            a width wider than the band offers: Interface('wlan0').set_channel(5180, width=160)
                -> raises InvalidArgument (hint: it offers 20, 40, 80 MHz there)
            on a station interface: Interface('wlan0').set_channel(5180, width=80)
                -> raises WrongState (hint: make it a monitor interface first with iface.set_type {\"ifname\": \"wlan0\", \"iftype\": \"monitor\"}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a monitor interface whose link is down: Interface('wlan0').set_channel(5180, width=80)
                -> raises WrongState (hint: bring wlan0 up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            delete the monitor vif: Interface('mon0').del_(allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': True}
            it is already gone: Interface('mon0').del_(allow='disruptive')
                -> {'ifname': 'mon0', 'deleted': False}
        """
        return self._run('iface.del', {'ifname': self._subject}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_txpower(self, mode: Literal['automatic', 'limited', 'fixed'], *, mbm: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the TX power, as iw dev IF set txpower auto | limit MBM | fixed MBM, in nl80211's words: automatic = the power the calibration, the power-by-rate table and the driver's default offset give each rate; limited = the same, no rate above mbm; fixed = every rate at mbm. The power is per transmit path, in mBm (1/100 dBm). This driver keeps one power per adapter (scope adapter): every interface of the adapter changes. The result reads back the power in force (tx_power_mbm, as iface.info shows it), never echoes the request.

        Op iface.set_txpower. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            mode: TxPowerMode: nl80211's TX power settings (iw's auto, limit, fixed), one of nl80211_tx_power_setting's names: automatic, limited, fixed.
            mbm: The power for limited and fixed (required with them; automatic takes none). Mbm: A power in mBm (1/100 dBm) per transmit path; what the adapter may use on a channel is that channel's max_tx_power_mbm (reg.get), integer.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema TxPower; describe iface.set_txpower shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the automatic power: Interface('wlan0').set_txpower('automatic')
                -> {'ifname': 'wlan0', 'mode': 'automatic', 'mbm': None, 'scope': 'adapter', 'interfaces': ['wlan0'], 'tx_power_mbm': None, 'channel_max_mbm': None}
        """
        return self._run('iface.set_txpower', {'ifname': self._subject, 'mode': mode, 'mbm': mbm}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_power_save(self, enabled: bool, *, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Turn power save on or off, as iw dev IF set power_save on | off: the state cfg80211 keeps for the interface (GET_POWER_SAVE reads it back). A build of the driver with power save (LPS) enters it while the interface is a station linked to an AP; a build without it (the default) takes the request too and never sleeps: the state read back is the request, not what the radio does.

        Op iface.set_power_save. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            enabled: true turns power save on, false turns it off. boolean.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema PowerSave; describe iface.set_power_save shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            power save off on a station: Interface('wlan0').set_power_save(False)
                -> {'ifname': 'wlan0', 'enabled': False}
        """
        return self._run('iface.set_power_save', {'ifname': self._subject, 'enabled': enabled}, dry_run=dry_run, timeout_ms=timeout_ms)

    def set_mac(self, mac: str, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Set an interface's MAC address, as ip link set IF address MAC: the driver takes it only while the interface is down, and the address is read back from GET_INTERFACE.

        Op iface.set_mac. Safety: disruptive. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            mac: The new address, six colon-separated hex octets (any case; the result is lowercase). MacAddress, string.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema IfaceMac; describe iface.set_mac shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a new address on a down interface: Interface('wlan0').set_mac('02:00:00:00:10:01', allow='disruptive')
                -> {'ifname': 'wlan0', 'mac': '02:00:00:00:10:01'}
        """
        return self._run('iface.set_mac', {'ifname': self._subject, 'mac': mac}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)

    def set_bitrates(self, *, bands: dict | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set or clear the TX rate mask of an interface, as iw dev IF set bitrates legacy-2.4 ... ht-mcs-5 ... vht-mcs-5 ... sgi-5 | lgi-5 (none: clear): per band, the legacy rates (Mbps), HT MCS indexes, VHT MCS per stream and the guard interval rate adaptation may pick from. A field not given keeps every rate of the band; no bands clears the mask.

        Op iface.set_bitrates. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            bands: The mask per band (2ghz, 5ghz, as adapter.capabilities names them); none or {} clears it. BitrateBands: band word (2ghz, 5ghz, ...) -> its mask, object.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Bitrates; describe iface.set_bitrates shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            OFDM rates only on 2.4 GHz: Interface('wlan0').set_bitrates(bands={'2ghz': {'legacy': [6, 12, 24, 54]}})
                -> {'ifname': 'wlan0', 'scope': 'interface', 'cleared': False, 'bands': {'2ghz': {'legacy_mbps': [6, 12, 24, 54], 'legacy_raw': [12, 24, 48, 108], 'ht_mcs': None, 'vht_mcs': None, 'vht_raw': None, 'gi': 'default'}}, 'standing': 'requested'}
        """
        return self._run('iface.set_bitrates', {'ifname': self._subject, 'bands': bands}, dry_run=dry_run, timeout_ms=timeout_ms)

    def send_frame(self, frame: str, *, freq: int | None = None, wait_ms: int | None = None, dont_wait_for_ack: bool = False, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), timeout_ms: int | None = None) -> Reply:
        """Send one management frame through cfg80211's own transmit path (NL80211_CMD_FRAME, the command wpa_supplicant and hostapd use for theirs): the caller's bytes go to the kernel as they are, on the interface's channel or on the frequency given, and the op answers the cookie the kernel's reply names for the frame and its TX status (acked or not) as the driver reported it, within the call's timeout.

        Op iface.send_frame. Safety: transmit. Privilege: CAP_NET_ADMIN. Idempotent: no. Needs the interface itself up, else WrongState with nothing sent (fix it with link.set_state).

        Args:
            frame: The management frame as the hex text of its bytes, without its FCS, sent as it is. Only its first two octets are read, to check its type and subtype against the wiphy's TX frame types. string.
            freq: The frequency to send on, in MHz; by default the one the interface operates on, and none (the driver's current channel) when the interface reports none. A frequency other than the interface's goes with OFFCHANNEL_TX_OK where the wiphy advertises off-channel transmit, and alone where it does not (the driver answers it). Freq: MHz, integer; valid values: the frequencies this adapter lists now: adapter.capabilities bands.<band>.freqs (an op refuses any other before sending).
            wait_ms: How long to stay on the frequency after the frame, in ms (NL80211_ATTR_DURATION); only on a wiphy that advertises off-channel transmit. integer; set by the SDK (NL80211_MIN_REMAIN_ON_CHANNEL_TIME is the kernel's floor; the ceiling is the wiphy's MAX_REMAIN_ON_CHANNEL_DURATION, checked live): 10..4294967295.
            dont_wait_for_ack: true asks the driver not to wait for the acknowledgment (NL80211_ATTR_DONT_WAIT_FOR_ACK): the kernel then gives no cookie and the op waits for no status. boolean; default false.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            allow: 'transmit', or the op refuses with InvalidArgument and sends nothing (a dry run needs none).
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema FrameSent; describe iface.send_frame shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            WrongState: a live state refuses the op: the interface's (the op's x-preconditions) or the loaded module's (a parameter it reads only at load); nothing was sent; the hint names the op, or the module reload, that fixes it
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a monitor interface: Interface('wlan0').send_frame('d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee', allow='transmit')
                -> raises WrongState (hint: a monitor interface sends frames by injection, another path: monitor.inject; or make the interface a station first with iface.set_type)
            a station interface whose link is down: Interface('wlan0').send_frame('d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee', allow='transmit')
                -> raises WrongState (hint: bring it up first with link.set_state {\"ifname\": \"wlan0\", \"up\": true}, which is disruptive: allow it (CLI --allow disruptive, Python allow=['disruptive'], MCP \"allow\": [\"disruptive\"]))
            a wait on a wiphy without off-channel transmit: Interface('wlan0').send_frame('d000eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee', wait_ms=20, allow='transmit')
                -> raises Unsupported (hint: omit wait_ms)
        """
        return self._run('iface.send_frame', {'ifname': self._subject, 'frame': frame, 'freq': freq, 'wait_ms': wait_ms, 'dont_wait_for_ack': dont_wait_for_ack}, dry_run=dry_run, allow=allow, timeout_ms=timeout_ms)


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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the adapter's interface: rtl8814au.client().iface.list()
                -> {'interfaces': [{'ifname': 'wlan0', 'ifindex': 319, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:01'}]}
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
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a monitor vif beside the interface: Adapter('phy0').iface.add_monitor('mon0')
                -> {'ifname': 'mon0', 'ifindex': 320, 'wiphy': 207, 'iftype': 'monitor', 'mac': '02:00:00:00:00:02'}
            a second monitor vif on the same adapter: Adapter('phy0').iface.add_monitor('mon1')
                -> raises Busy (hint: use mon0, or remove it first with iface.del {\"ifname\": \"mon0\"})
        """
        return self._run('iface.add_monitor', {'adapter': self._subject, 'name': name, 'flags': flags}, dry_run=dry_run, timeout_ms=timeout_ms)


class AdapterReg(Namespace):
    """The reg ops of one Adapter."""

    def get(self, *, timeout_ms: int | None = None) -> Reply:
        """The regulatory domain in force, as iw reg get: the kernel's global domain (alpha2, DFS region, rules), and per adapter of this driver the domain the wiphy holds of its own (this driver registers a custom domain) and its channels as the kernel has them now (disabled, no_ir, radar, the limit flags, max TX power, DFS state), with the driver's channel plan in force (plan) when the module reports it.

        Op reg.get. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Regulatory; describe reg.get shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            the domain in force: rtl8814au.client().reg.get()
                -> {'global': {'alpha2': '00', 'dfs_region': 'unset', 'rules': [{'start_khz': 2402000, 'end_khz': 2472000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}, {'start_khz': 2457000, 'end_khz': 2482000, 'max_bw_khz': 20000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir', 'auto_bw']}, {'start_khz': 2474000, 'end_khz': 2494000, 'max_bw_khz': 20000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ofdm', 'no_ir']}, {'start_khz': 5170000, 'end_khz': 5250000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir', 'auto_bw']}, {'start_khz': 5250000, 'end_khz': 5330000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['dfs', 'no_ir', 'auto_bw']}, {'start_khz': 5490000, 'end_khz': 5730000, 'max_bw_khz': 160000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['dfs', 'no_ir']}, {'start_khz': 5735000, 'end_khz': 5835000, 'max_bw_khz': 80000, 'max_ant_gain_mbi': 600, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}, {'start_khz': 57240000, 'end_khz': 63720000, 'max_bw_khz': 2160000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 0, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}]}, 'adapters': [{'wiphy': 207, 'phy': 'phy0', 'regdomain': {'alpha2': '99', 'dfs_region': 'unset', 'rules': [{'start_khz': 2402000, 'end_khz': 2472000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': []}, {'start_khz': 2457000, 'end_khz': 2482000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 2000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}, {'start_khz': 5140000, 'end_khz': 5860000, 'max_bw_khz': 40000, 'max_ant_gain_mbi': 0, 'max_eirp_mbm': 3000, 'max_psd_dbm_mhz': None, 'cac_ms': 0, 'flags': ['no_ir']}]}, 'self_managed': False, 'channels': [{'freq': 2412, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2417, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2422, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2427, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2432, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2437, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2442, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2447, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2452, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2457, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2462, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2467, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2472, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 2484, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5180, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5200, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5220, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5240, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5260, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5280, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5300, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5320, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5500, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5520, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5540, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5560, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5580, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5600, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5620, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5640, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5660, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5680, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5700, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5720, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5745, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5765, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5785, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5805, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5825, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5845, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5865, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}, {'freq': 5885, 'flags': [], 'max_tx_power_mbm': None, 'dfs_state': None, 'dfs_cac_ms': None}], 'plan': None}]}
        """
        return self._run('reg.get', {'adapter': self._subject}, timeout_ms=timeout_ms)


class AdapterEvents(Namespace):
    """The events ops of one Adapter."""

    def watch(self, duration_ms: int, *, max_events: int = 256, kinds: list[Literal['connect', 'roam', 'disconnect', 'station_new', 'station_del', 'ch_switch', 'ch_switch_started', 'mic_failure', 'iface_new', 'iface_del', 'iface_type', 'link', 'reg_change', 'channel']] | tuple[Literal['connect', 'roam', 'disconnect', 'station_new', 'station_del', 'ch_switch', 'ch_switch_started', 'mic_failure', 'iface_new', 'iface_del', 'iface_type', 'link', 'reg_change', 'channel'], ...] | None = None, channel_poll_ms: int = 1000, timeout_ms: int | None = None) -> Reply:
        """Watch one adapter for a bounded time and deliver its events: from nl80211's mlme multicast group a connect result (its status code, or the timeout and its reason), a roam, a disconnect (its reason when the kernel sent one, and who ended it), a station joining or leaving, a channel switch (started and done) and a MIC failure; from its config group an interface added, removed or changed in type; from its regulatory group a regulatory change; from rtnetlink's link group a link going up or down; and, by polling the interfaces' channels, a channel change no message reports; each event says whether this driver or only the kernel can have sent it, or the SDK's poll observed it.

        Op events.watch. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            duration_ms: How long to watch, in milliseconds; more than the call has left is cut to it with a warning. integer; set by the SDK (an SDK bound on one watch): >= 1.
            max_events: Stop once this many events have been delivered (ended max_events). integer; set by the SDK (an SDK bound on one watch): 1..4096; default 256.
            kinds: Deliver only these kinds (default: every kind but channel, which only a watch that names it polls for). Name each kind once. default null.
            channel_poll_ms: How often a watch of channel reads the interfaces' channels, in milliseconds (one interface dump each time, and one more when the window ends); not read by a watch whose kinds do not name channel, the default watch included. integer; set by the SDK (an SDK bound on one watch): >= 100; default 1000.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema EventWatch; describe events.watch shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a disconnect of the station, as the kernel reported it: Adapter('wlan0').events.watch(5000, max_events=1)
                -> {'wiphy': 207, 'events': [{'kind': 'disconnect', 't_ms': 0, 'wiphy': 207, 'ifindex': 319, 'ifname': 'wlan0', 'cmd': 'NL80211_CMD_DISCONNECT', 'emitted_by': 'driver', 'data': {'reason_code': None, 'by_ap': True}, 'old': None, 'absent': ['reason_code']}], 'ended': 'max_events', 'elapsed_ms': 0, 'lost': False, 'overruns': 0, 'groups': ['config', 'mlme', 'regulatory'], 'rtnetlink': ['RTMGRP_LINK'], 'channel_polls': 0}
            the same kind named twice: Adapter('wlan0').events.watch(5000, kinds=['roam', 'roam'])
                -> raises InvalidArgument (hint: events.watch takes a set of kind names)
        """
        return self._run('events.watch', {'adapter': self._subject, 'duration_ms': duration_ms, 'max_events': max_events, 'kinds': kinds, 'channel_poll_ms': channel_poll_ms}, timeout_ms=timeout_ms)


class Adapter(AdapterBase):
    """An adapter (wiphy) of this driver, by its phy name or any of its interface names (Adapter('phy0'))."""

    def __init__(self, ref, *, client=None):
        AdapterBase.__init__(self, ref, client)
        self.iface = AdapterIface(self._client, self._subject)
        self.reg = AdapterReg(self._client, self._subject)
        self.events = AdapterEvents(self._client, self._subject)

    def capabilities(self, *, timeout_ms: int | None = None) -> Reply:
        """What the loaded module tells cfg80211 about one adapter (split wiphy dump): interface types, commands, ciphers, feature flags, bands and channels, combinations, limits.

        Op adapter.capabilities. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema Capabilities; describe adapter.capabilities shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            what the adapter offers now: Adapter('phy0').capabilities()
                -> {'wiphy': 207, 'phy': 'phy0', 'iftypes': ['adhoc', 'station', 'ap', 'monitor', 'p2p_client', 'p2p_go'], 'software_iftypes': ['monitor'], 'commands': ['NL80211_CMD_CONNECT', 'NL80211_CMD_DEL_PMKSA', 'NL80211_CMD_DISCONNECT', 'NL80211_CMD_FLUSH_PMKSA', 'NL80211_CMD_FRAME', 'NL80211_CMD_JOIN_IBSS', 'NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_NEW_KEY', 'NL80211_CMD_NEW_STATION', 'NL80211_CMD_REMAIN_ON_CHANNEL', 'NL80211_CMD_SET_BSS', 'NL80211_CMD_SET_CHANNEL', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_PMKSA', 'NL80211_CMD_SET_WIPHY_NETNS', 'NL80211_CMD_START_AP'], 'ciphers': ['WEP40', 'WEP104', 'TKIP', 'CCMP', 'AES_CMAC'], 'features': ['SAE', 'SCAN_FLUSH', 'ADVERTISE_CHAN_LIMITS'], 'ext_features': [], 'bands': {'2ghz': {'freqs': [2412, 2417, 2422, 2427, 2432, 2437, 2442, 2447, 2452, 2457, 2462, 2467, 2472, 2484], 'disabled': [], 'widths': [20, 40], 'flags': {}}, '5ghz': {'freqs': [5180, 5200, 5220, 5240, 5260, 5280, 5300, 5320, 5500, 5520, 5540, 5560, 5580, 5600, 5620, 5640, 5660, 5680, 5700, 5720, 5745, 5765, 5785, 5805, 5825, 5845, 5865, 5885], 'disabled': [], 'widths': [20, 40, 80], 'flags': {}}}}
        """
        return self._run('adapter.capabilities', {'adapter': self._subject}, timeout_ms=timeout_ms)

    def wiphy_params(self, *, timeout_ms: int | None = None) -> Reply:
        """Read the wiphy parameters in force, as iw phy PHY info shows them: the short and long retry limits (transmissions of a frame), the RTS and fragmentation thresholds (bytes; null is off) and the coverage class, with the raw nl80211 values beside.

        Op adapter.wiphy_params. Safety: read. Privilege: none. Idempotent: yes.

        Args:
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema WiphyParams; describe adapter.wiphy_params shows it).

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Timeout: the op did not finish within its timeout
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a module before rtw_api 1.5: cfg80211's defaults, never programmed: Adapter('wlan0').wiphy_params()
                -> {'wiphy': 207, 'phy': 'phy0', 'retry_short': 7, 'retry_long': 4, 'rts_threshold': None, 'frag_threshold': None, 'coverage_class': None, 'raw': {'retry_short': 7, 'retry_long': 4, 'rts_threshold': 4294967295, 'frag_threshold': 4294967295, 'coverage_class': None}, 'standing': 'reported'}
        """
        return self._run('adapter.wiphy_params', {'adapter': self._subject}, timeout_ms=timeout_ms)

    def set_wiphy_params(self, *, retry_short: int | None = None, retry_long: int | None = None, rts_threshold: int | Any | None = None, frag_threshold: int | Any | None = None, coverage_class: int | None = None, dry_run: bool = False, timeout_ms: int | None = None) -> Reply:
        """Set the wiphy parameters, as iw phy PHY set retry short N long N | rts N|off | frag N|off | coverage N: one NL80211_CMD_SET_WIPHY with what is given, taken whole or refused whole, then the values in force read back (adapter.wiphy_params).

        Op adapter.set_wiphy_params. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.

        Args:
            retry_short: Transmissions of a frame at or under the RTS threshold (nl80211 u8; the driver takes 1-63). integer; set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255.
            retry_long: Transmissions of a frame over the RTS threshold (nl80211 u8; the driver takes 1-63). integer; set by the SDK (what the nl80211 u8 carries and nl80211 takes (0 is EINVAL); the driver's own range is its answer): 1..255.
            rts_threshold: Bytes: a frame longer than this goes out after RTS/CTS; off adds RTS to no frame. The threshold only adds RTS/CTS: ERP or HT protection and A-MPDU aggregation send RTS/CTS (or CTS-to-self) whatever it is. WiphyThreshold: bytes, or off (sent as (u32)-1).
            frag_threshold: Bytes: a frame longer than this is fragmented; off fragments none. WiphyThreshold: bytes, or off (sent as (u32)-1).
            coverage_class: The 802.11 coverage class (3 us of air propagation per step); this driver refuses it. integer; set by the SDK (what the nl80211 u8 carries; the driver's answer is its own): 0..255.
            dry_run: return the requests it would send (Reply.would_send) and send none.
            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).

        Returns:
            Reply: the result (schema WiphyParams; describe adapter.set_wiphy_params shows it), with .changed and .previous.

        Raises:
            NotFound: the interface, adapter or name does not exist
            NotOurDriver: the interface or wiphy is not bound to this driver (the module api/params.json names): another driver's, or an interface that is not a wireless one (an Ethernet)
            Permission: the process lacks the capability the error names, or the access to a daemon's control socket (its ctrl_interface GROUP)
            Unsupported: a requirement of the op (x-requires) does not hold for the loaded module: the driver cannot do this; nothing was sent
            InvalidArgument: an argument fails its schema or the values this adapter takes now (nothing sent; the hint lists them), also a command-line usage error, or the kernel answered EINVAL (extack attached)
            NoDevice: the device went away (ENODEV)
            Busy: the kernel answered EBUSY, or the SDK saw beforehand that it would (one monitor vif more than the build takes per adapter: api/nl80211.json monitor_vif)
            Timeout: the op did not finish within its timeout
            Drift: strict mode: the module's API MAJOR differs from the SDK's, writes refused
            Kernel: any other errno, including EPERM after the privilege check passed (the driver refused) and EOPNOTSUPP after sending (the catalog and the driver disagree); errno and errno_name say which
            Unavailable: this SDK build or this host cannot run the op here (not built in this SDK, or not a Linux host); it says nothing about the driver; nothing was sent; or no daemon listens on the control socket the op names (wpa_supplicant or hostapd not running there)

        Examples:
            a station's retry limits and RTS off: Adapter('wlan0').set_wiphy_params(retry_short=48, retry_long=48, rts_threshold='off')
                -> {'wiphy': 207, 'phy': 'phy0', 'retry_short': 48, 'retry_long': 48, 'rts_threshold': None, 'frag_threshold': None, 'coverage_class': None, 'raw': {'retry_short': 48, 'retry_long': 48, 'rts_threshold': 4294967295, 'frag_threshold': 4294967295, 'coverage_class': None}, 'standing': 'reported'}
        """
        return self._run('adapter.set_wiphy_params', {'adapter': self._subject, 'retry_short': retry_short, 'retry_long': retry_long, 'rts_threshold': rts_threshold, 'frag_threshold': frag_threshold, 'coverage_class': coverage_class}, dry_run=dry_run, timeout_ms=timeout_ms)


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
    'station.list': ('Interface', 'station', 'list'),
    'scan.results': ('Interface', 'scan', 'results'),
    'counters.telemetry': ('Interface', 'counters', 'telemetry'),
    'params.read': (None, None, 'read'),
    'monitor.profile': ('Monitor', None, 'profile'),
    'monitor.sample': ('Monitor', None, 'sample'),
    'monitor.inject': ('Monitor', None, 'inject'),
    'monitor.capture': ('Monitor', None, 'capture'),
    'monitor.exchange': ('Monitor', None, 'exchange'),
    'link.set_state': ('Interface', 'link', 'set_state'),
    'iface.set_type': ('Interface', None, 'set_type'),
    'iface.set_monitor_flags': ('Interface', None, 'set_monitor_flags'),
    'iface.set_channel': ('Interface', None, 'set_channel'),
    'iface.add_monitor': ('Adapter', 'iface', 'add_monitor'),
    'iface.del': ('Interface', None, 'del_'),
    'iface.set_txpower': ('Interface', None, 'set_txpower'),
    'reg.get': ('Adapter', 'reg', 'get'),
    'reg.set': (None, None, 'set'),
    'params.set': (None, None, 'set'),
    'iface.set_power_save': ('Interface', None, 'set_power_save'),
    'iface.set_mac': ('Interface', None, 'set_mac'),
    'scan.run': ('Interface', 'scan', 'run'),
    'sta.status': ('Interface', 'sta', 'status'),
    'ap.status': ('Interface', 'ap', 'status'),
    'sta.connect': ('Interface', 'sta', 'connect'),
    'sta.disconnect': ('Interface', 'sta', 'disconnect'),
    'events.watch': ('Adapter', 'events', 'watch'),
    'adapter.wiphy_params': ('Adapter', None, 'wiphy_params'),
    'adapter.set_wiphy_params': ('Adapter', None, 'set_wiphy_params'),
    'iface.set_bitrates': ('Interface', None, 'set_bitrates'),
    'iface.send_frame': ('Interface', None, 'send_frame'),
    'counters.watch': ('Interface', 'counters', 'watch'),
    'station.link': ('Interface', 'station', 'link'),
}
