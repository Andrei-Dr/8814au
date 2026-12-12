# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The agent-host plugin (plugin/ of the repository): its MCP server entry, its manifests at the SDK's version
(mapped to semver), and the skills it carries, which are the repository's own (links, no copy)."""
import json
import os

import pytest

from rtl8814au import __url__, __version__, skill

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
PLUGIN = os.path.join(ROOT, 'plugin')

if not os.path.isdir(PLUGIN) and os.path.isfile(os.path.join(ROOT, 'PKG-INFO')):
    pytest.skip('an sdist carries the SDK, not the plugin', allow_module_level=True)


def load(*rel):
    with open(os.path.join(PLUGIN, *rel), encoding='utf-8') as f:
        return json.load(f)


def test_the_mcp_entry_runs_the_installed_console_script():
    assert load('.mcp.json') == {'mcpServers': {'rtl8814au': {'command': 'rtl8814au', 'args': ['mcp']}}}


def test_no_mcp_entry_sits_at_the_repository_root():
    # a root .mcp.json is also project configuration: every checkout and worktree would start the server
    assert not os.path.exists(os.path.join(ROOT, '.mcp.json'))


def test_the_plugin_manifest_names_the_sdk_at_its_version():
    p = load('.claude-plugin', 'plugin.json')
    assert p['name'] == 'rtl8814au'
    assert p['version'] == skill.plugin_version(__version__)
    assert p['homepage'] == __url__ and p['repository'] == __url__
    assert p['license'] == 'MIT' and p['author'] == {'name': 'Andrei-Dr'}
    assert isinstance(p['description'], str) and p['description'].count('.') == 1 and p['keywords']


def test_the_marketplace_lists_the_one_plugin_at_the_same_version():
    m = load('.claude-plugin', 'marketplace.json')
    v = skill.plugin_version(__version__)
    assert m['name'] == 'rtl8814au' and m['metadata']['version'] == v
    assert [(p['name'], p['source'], p['version']) for p in m['plugins']] == [('rtl8814au', './', v)]


def test_the_plugin_skills_are_the_repositorys_own():
    names = sorted(os.listdir(os.path.join(PLUGIN, 'skills')))
    assert names == ['rtl8814au', 'rtl8814au-mcp']
    for n in names:
        d = os.path.join(PLUGIN, 'skills', n)
        assert os.path.islink(d) and os.readlink(d) == os.path.join('..', '..', 'skills', n)
        assert os.path.realpath(d) == os.path.realpath(os.path.join(ROOT, 'skills', n))
        assert os.path.isfile(os.path.join(d, 'SKILL.md')) and os.path.isfile(os.path.join(d, 'manifest.json'))


@pytest.mark.parametrize('pep440,semver', [
    ('1.0.0', '1.0.0'),
    ('1.0.0.dev0', '1.0.0-dev.0'),
    ('2.11.3.dev12', '2.11.3-dev.12'),
    ('1.0.0rc1', '1.0.0-rc.1'),
    ('0.0.0', '0.0.0'),
])
def test_the_plugin_version_is_the_sdk_version_in_semver(pep440, semver):
    assert skill.plugin_version(pep440) == semver


@pytest.mark.parametrize('bad', [
    '1.0', '1', '1.0.0.0', '1.0.0a1', '1.0.0b2', '1.0.0.post1', '1.0.0+local', '1!1.0.0', '1.0.0-dev.0',
    '01.0.0', '1.0.0.dev', '1.0.0rc', '1.0.0.rc1', ' 1.0.0', '1.0.0\n', 'v1.0.0', '', '1.0.0.dev0rc1',
])
def test_a_version_with_no_semver_mapping_is_refused(bad):
    with pytest.raises(ValueError):
        skill.plugin_version(bad)
