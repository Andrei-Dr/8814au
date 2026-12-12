# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The skill as an install carries it, and the agent-host plugin's version.

plugin_version maps the SDK's PEP 440 version to the semver the plugin manifests carry (plugin/.claude-plugin):
X.Y.Z stays, X.Y.Z.devN is X.Y.Z-dev.N, X.Y.ZrcN is X.Y.Z-rc.N; any other form has no mapping and is refused.
"""
import os
import re

_HERE = os.path.dirname(os.path.abspath(__file__))
_CHECKOUT = os.path.normpath(os.path.join(_HERE, '..', '..', '..'))  # the repository root of a source checkout
# The skill copies a wheel carries (pyproject.toml's force-include), by the skill's name in skills/.
_PACKAGED = {'rtl8814au': '_skill', 'rtl8814au-mcp': '_skill_mcp'}


def skill_dir(name='rtl8814au'):
    """The directory of skill NAME (rtl8814au, the SDK skill; rtl8814au-mcp, the MCP entry): the copy an installed
    wheel carries (rtl8814au/_skill, rtl8814au/_skill_mcp) when it holds a manifest.json, else a source
    checkout's skills/NAME."""
    packaged = os.path.join(_HERE, _PACKAGED[name])
    if os.path.isfile(os.path.join(packaged, 'manifest.json')):
        return packaged
    return os.path.join(_CHECKOUT, 'skills', name)


_PEP440 = re.compile(r'(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:\.dev(0|[1-9][0-9]*)|rc(0|[1-9][0-9]*))?')


def plugin_version(version):
    """The semver of the PEP 440 VERSION (X.Y.Z, X.Y.Z.devN or X.Y.ZrcN); ValueError for any other form."""
    m = _PEP440.fullmatch(version) if isinstance(version, str) else None
    if m is None:
        raise ValueError('version %r: the plugin maps X.Y.Z, X.Y.Z.devN and X.Y.ZrcN to semver, nothing else'
                         % (version,))
    core = '.'.join(m.group(1, 2, 3))
    if m.group(4) is not None:
        return '%s-dev.%s' % (core, m.group(4))
    if m.group(5) is not None:
        return '%s-rc.%s' % (core, m.group(5))
    return core
