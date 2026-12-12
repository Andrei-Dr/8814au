# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The skill as an install carries it, and the agent-host plugin's version.

plugin_version maps the SDK's PEP 440 version to the semver the plugin manifests carry (plugin/.claude-plugin):
X.Y.Z stays, X.Y.Z.devN is X.Y.Z-dev.N, X.Y.ZrcN is X.Y.Z-rc.N; any other form has no mapping and is refused.
"""
import json
import os
import re
import shutil
import tempfile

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


SKILL_NAME = re.compile(r'^[A-Za-z0-9][A-Za-z0-9._-]*$')


def is_skill_file(rel):
    """Whether REL, a path a skill's manifest.json lists, is one a skill may hold: SKILL.md or a flat
    references/<name>.md (never absolute, never a parent, never deeper)."""
    if rel == 'SKILL.md':
        return True
    m = re.fullmatch(r'references/([^/]+)\.md', rel)
    return bool(m and SKILL_NAME.match(m.group(1)))


class Refused(Exception):
    """An install that would overwrite, follow a link or write outside the skill: nothing was written."""


def install(dest, source=None):
    """Copy the skill at SOURCE (skill_dir() by default) into DEST/rtl8814au: exactly the files its manifest.json
    lists, and manifest.json. Everything is checked before anything is written; an install whose files are all
    there byte for byte writes nothing (other files beside them are left alone), and any listed file that differs
    or is missing refuses the whole install, as does a link where it would write or compare. A fresh install
    stages its files in a directory of its own beside DEST and renames that into place only when every file is
    there: a write that fails midway leaves no partial skill (the stage is removed with what it holds). Returns
    {installed, files, changed}; Refused names the path."""
    source = skill_dir() if source is None else source
    if not os.path.isdir(dest):
        raise Refused('%s is not a directory' % dest)
    with open(os.path.join(source, 'manifest.json'), 'rb') as f:
        raw = f.read()
    files = {}
    for rel in sorted(json.loads(raw.decode('utf-8'))['files']):
        if not is_skill_file(rel):
            raise Refused('the skill manifest (%s) lists %s, which is not SKILL.md or references/<name>.md'
                          % (os.path.join(source, 'manifest.json'), rel))
        with open(os.path.join(source, rel), 'rb') as f:
            files[rel] = f.read()
    files['manifest.json'] = raw
    target = os.path.join(dest, 'rtl8814au')
    refs = os.path.join(target, 'references')
    for d in (target, refs):
        if os.path.islink(d):
            raise Refused('%s is a symbolic link: the install never follows one' % d)
    if os.path.lexists(target) and not os.path.isdir(target):
        raise Refused('%s is not a directory' % target)
    if os.path.isdir(target):
        for rel in sorted(files):
            p = os.path.join(target, rel)
            if os.path.islink(p):
                raise Refused('%s is a symbolic link: the install never follows one' % p)
            if not os.path.lexists(p):
                raise Refused('%s is missing from the installed skill: nothing written (remove %s to install '
                              'afresh)' % (p, target))
            data = None
            if os.path.isfile(p):
                with open(p, 'rb') as f:
                    data = f.read()
            if data != files[rel]:
                raise Refused('%s differs from the skill this SDK carries: nothing overwritten (remove %s to '
                              'install afresh)' % (p, target))
        return {'installed': target, 'files': len(files), 'changed': False}
    stage = tempfile.mkdtemp(prefix='.rtl8814au-', dir=dest)  # beside the target: the rename stays on one fs
    try:
        step = os.path.join(stage, 'rtl8814au')
        os.mkdir(step)
        if any(rel.startswith('references/') for rel in files):
            os.mkdir(os.path.join(step, 'references'))
        for rel in sorted(files):
            with open(os.path.join(step, rel), 'xb') as f:
                f.write(files[rel])
        os.rename(step, target)
    except BaseException:
        shutil.rmtree(stage, ignore_errors=True)
        raise
    shutil.rmtree(stage, ignore_errors=True)  # the rename took rtl8814au out; the empty stage is the last of it
    return {'installed': target, 'files': len(files), 'changed': True}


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
