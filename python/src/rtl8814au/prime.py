# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The session prime: python -m rtl8814au prime, and the MCP prompts start-session and handoff.

One plain-text block of what the discovery calls answer, for an agent to start a session (or come back after a
compaction) with the rules' discover-first sequence already run. Not an op: no catalog entry, nothing it reads is
new; it runs driver.identity, driver.doctor, ops.list, adapter.list, iface.list and iface.info through the
caller, and reads who controls each interface from the daemons' control sockets in their default directories
(op_ctrl's), nothing else: no process list, no guess at a network manager. Deterministic: no clock, no PID.
"""
from .op_ctrl import HOSTAPD_DIR, SUPPLICANT_DIR
from .transport import TransportError

_DAEMONS = (('wpa_supplicant', SUPPLICANT_DIR), ('hostapd', HOSTAPD_DIR))


def owners(transport):
    """Who controls an interface, as a function of its name: the daemons whose control socket directory (op_ctrl's
    default ctrl_interface, the socket at DIR/IFNAME) lists exactly that name. Each directory is listed once,
    through TRANSPORT; one this process may not read reads as unknown, naming it."""
    listed, denied = {}, []
    for daemon, directory in _DAEMONS:
        try:
            listed[daemon] = set(transport.listdir(directory) or ())
        except TransportError:
            listed[daemon] = set()
            denied.append(directory)

    def owner(ifname):
        found = [d for d, _ in _DAEMONS if ifname in listed[d]]
        if len(found) == 2:
            text = 'wpa_supplicant and hostapd (control sockets)'
        elif found:
            text = '%s (control socket)' % found[0]
        else:
            text = None
        unreadable = ['unknown (%s is not readable by this process)' % d for d in denied]
        if unreadable:
            return '; '.join(([text] if text else []) + unreadable)
        if text:
            return text
        return ('unknown (no wpa_supplicant or hostapd control socket in their default directories; see the '
                'ownership reference)')
    return owner
