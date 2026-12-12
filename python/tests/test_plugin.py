# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The agent-host plugin (plugin/ of the repository): its MCP server entry, its manifests at the SDK's version
(mapped to semver), and the skills it carries: a copy of the repository's own, file for file, never a link (the
generator writes it, tools/api-manifest/docs.py; rule C6 of make check compares it)."""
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


def files(top):
    """{path under TOP: bytes} of every file in it, links not followed (a link is no file here)."""
    out = {}
    for d, dirs, names in os.walk(top):
        for n in names:
            p = os.path.join(d, n)
            if not os.path.islink(p) and '__pycache__' not in p and not n.startswith('.'):
                with open(p, 'rb') as f:
                    out[os.path.relpath(p, top).replace(os.sep, '/')] = f.read()
    return out


def test_the_plugin_skills_are_a_copy_of_the_repositorys_own_file_for_file():
    assert sorted(os.listdir(os.path.join(PLUGIN, 'skills'))) == ['rtl8814au', 'rtl8814au-mcp']
    for n in ('rtl8814au', 'rtl8814au-mcp'):
        copy, own = files(os.path.join(PLUGIN, 'skills', n)), files(os.path.join(ROOT, 'skills', n))
        assert 'SKILL.md' in copy and 'manifest.json' in copy
        assert sorted(copy) == sorted(own)
        assert [k for k in sorted(own) if copy[k] != own[k]] == []


def test_the_plugin_holds_no_symbolic_link():
    # a host installs a plugin by copying its directory: a link would leave it without what the link names
    links = []
    for d, dirs, names in os.walk(PLUGIN):
        links += [os.path.relpath(os.path.join(d, n), ROOT) for n in dirs + names if os.path.islink(os.path.join(d, n))]
    assert links == []


# ---- python -m rtl8814au skill --path ----

def run_cli(argv):
    import io
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import fake
    from rtl8814au import cli, ops
    from rtl8814au.manifest import load
    out = io.StringIO()
    rc = cli.main(argv, caller=ops.Caller(load(), ops.REGISTRY, fake.FakeTransport(fake.world())), stdout=out)
    return rc, json.loads(out.getvalue())


def test_skill_path_in_a_checkout_is_the_repositorys_skill():
    rc, doc = run_cli(['skill', '--path'])
    assert rc == 0 and doc == {'path': os.path.join(ROOT, 'skills', 'rtl8814au')}
    assert os.path.realpath(doc['path']) == os.path.realpath(os.path.join(ROOT, 'skills', 'rtl8814au'))


def packaged(tmp_path, *names):
    """A package directory holding the skill copies a wheel carries (NAMES of _skill, _skill_mcp), each with a
    manifest listing only its SKILL.md."""
    for n in names:
        d = tmp_path / n
        d.mkdir()
        (d / 'SKILL.md').write_text('# %s\n' % n)
        (d / 'manifest.json').write_text(json.dumps({'files': {'SKILL.md': {'version': '0'}}}))
    return str(tmp_path)


def test_skill_path_in_a_wheel_is_the_packaged_skill(monkeypatch, tmp_path):
    monkeypatch.setattr(skill, '_HERE', packaged(tmp_path, '_skill'))
    rc, doc = run_cli(['skill', '--path'])
    assert rc == 0 and doc == {'path': str(tmp_path / '_skill')}


def test_the_mcp_servers_skill_resolves_through_the_same_helper(monkeypatch, tmp_path):
    from rtl8814au import mcp
    monkeypatch.setattr(skill, '_HERE', packaged(tmp_path, '_skill', '_skill_mcp'))
    src = mcp.SkillSource.default()
    assert src.instructions() == '# _skill_mcp'
    monkeypatch.setattr(skill, '_HERE', str(tmp_path / 'nothing-packaged'))
    assert mcp.SkillSource.default().first_uri() == 'rtl8814au://skill'
    assert skill.skill_dir('rtl8814au-mcp') == os.path.join(ROOT, 'skills', 'rtl8814au-mcp')


@pytest.mark.parametrize('argv', [['skill'], ['skill', '--path', '--install', '/tmp'], ['skill', '--install'],
                                  ['skill', '--nope']])
def test_the_skill_command_takes_exactly_one_of_its_options(argv):
    rc, doc = run_cli(argv)
    assert rc == 2 and doc['error']['code'] == 'invalid_argument' and 'skill takes' in doc['error']['message']


# ---- python -m rtl8814au skill --install DIR ----

SKILL = os.path.join(ROOT, 'skills', 'rtl8814au')


def listed():
    with open(os.path.join(SKILL, 'manifest.json'), encoding='utf-8') as f:
        return sorted(json.load(f)['files']) + ['manifest.json']


def tree(d):
    """{relative path: (bytes, mtime_ns)} of every file under D (links not followed)."""
    out = {}
    for base, dirs, files in os.walk(d):
        for n in files:
            p = os.path.join(base, n)
            with open(p, 'rb') as f:
                out[os.path.relpath(p, d)] = (f.read(), os.lstat(p).st_mtime_ns)
    return out


def refused(argv, *words):
    rc, doc = run_cli(argv)
    assert rc == 2 and doc['ok'] is False and doc['error']['code'] == 'invalid_argument', doc
    for w in words:
        assert w in doc['error']['message'], (w, doc['error']['message'])
    return doc['error']['message']


def test_install_into_a_skills_directory_copies_exactly_the_listed_files(tmp_path):
    rc, doc = run_cli(['skill', '--install', str(tmp_path)])
    target = tmp_path / 'rtl8814au'
    assert rc == 0 and doc == {'installed': str(target), 'files': len(listed()), 'changed': True}
    assert os.listdir(str(tmp_path)) == ['rtl8814au']      # nothing of the install is left beside the skill
    got = tree(str(target))
    assert sorted(got) == sorted(listed())
    for rel in listed():
        with open(os.path.join(SKILL, rel), 'rb') as f:
            assert got[rel][0] == f.read(), rel


def test_install_again_changes_nothing_and_writes_nothing(tmp_path):
    run_cli(['skill', '--install', str(tmp_path)])
    before = tree(str(tmp_path / 'rtl8814au'))
    rc, doc = run_cli(['skill', '--install', str(tmp_path)])
    assert rc == 0 and doc['changed'] is False and doc['files'] == len(listed())
    assert tree(str(tmp_path / 'rtl8814au')) == before          # same bytes, same mtimes: nothing written


def test_extra_files_beside_an_identical_install_are_left_alone(tmp_path):
    run_cli(['skill', '--install', str(tmp_path)])
    (tmp_path / 'rtl8814au' / 'notes.md').write_text('mine')
    (tmp_path / 'rtl8814au' / 'references' / 'local.md').write_text('mine too')
    rc, doc = run_cli(['skill', '--install', str(tmp_path)])
    assert rc == 0 and doc['changed'] is False
    assert (tmp_path / 'rtl8814au' / 'notes.md').read_text() == 'mine'


def test_a_listed_file_that_differs_is_named_and_nothing_is_overwritten(tmp_path):
    run_cli(['skill', '--install', str(tmp_path)])
    names = [r for r in listed() if r.startswith('references/')]
    for rel in names[-2:]:
        (tmp_path / 'rtl8814au' / rel).write_text('edited')
    before = tree(str(tmp_path / 'rtl8814au'))
    refused(['skill', '--install', str(tmp_path)], os.path.join(str(tmp_path), 'rtl8814au', names[-2]), 'differs')
    assert tree(str(tmp_path / 'rtl8814au')) == before


def test_a_listed_file_that_is_missing_is_named_and_nothing_is_written(tmp_path):
    run_cli(['skill', '--install', str(tmp_path)])
    os.remove(str(tmp_path / 'rtl8814au' / 'SKILL.md'))
    before = tree(str(tmp_path / 'rtl8814au'))
    refused(['skill', '--install', str(tmp_path)], os.path.join(str(tmp_path), 'rtl8814au', 'SKILL.md'), 'missing')
    assert tree(str(tmp_path / 'rtl8814au')) == before


def test_a_directory_that_does_not_exist_or_is_a_file_is_refused(tmp_path):
    refused(['skill', '--install', str(tmp_path / 'absent')], str(tmp_path / 'absent'))
    (tmp_path / 'file').write_text('x')
    refused(['skill', '--install', str(tmp_path / 'file')], str(tmp_path / 'file'))
    assert sorted(os.listdir(str(tmp_path))) == ['file']


@pytest.mark.parametrize('link', ['rtl8814au', 'rtl8814au/references', 'rtl8814au/SKILL.md'])
def test_a_link_where_the_install_writes_or_compares_is_refused(tmp_path, link):
    outside = tmp_path / 'outside'
    outside.mkdir()
    dest = tmp_path / 'skills'
    dest.mkdir()
    if link != 'rtl8814au':
        run_cli(['skill', '--install', str(dest)])
        p = dest / link
        if p.is_dir():
            for base, dirs, files in os.walk(str(p), topdown=False):
                for n in files:
                    os.remove(os.path.join(base, n))
                os.rmdir(base)
        else:
            os.remove(str(p))
    os.symlink(str(outside), str(dest / link))
    refused(['skill', '--install', str(dest)], str(dest / link), 'link')
    assert os.listdir(str(outside)) == []


def test_a_write_that_fails_midway_leaves_no_partial_directory(tmp_path, monkeypatch):
    """A copy that dies part way (a full disk, a file the OS refuses) must leave the skills directory exactly
    as it was: the install writes into a directory of its own beside DEST and renames it into place only when
    every file is there, and takes its own remains with it."""
    written = []
    real_open = open

    def flaky_open(file, mode='r', *args, **kw):
        if 'x' in mode:  # the install's write opens (never the source reads)
            written.append(str(file))
            if len(written) > 1:
                raise OSError(28, 'No space left on device')
        return real_open(file, mode, *args, **kw)

    monkeypatch.setattr('builtins.open', flaky_open)
    with pytest.raises(OSError):
        skill.install(str(tmp_path))
    monkeypatch.undo()
    assert not (tmp_path / 'rtl8814au').exists()
    assert os.listdir(str(tmp_path)) == []          # no staging directory left behind either


@pytest.mark.parametrize('rel', ['/etc/passwd', '../escape.md', 'references/../../x.md', 'notes.txt',
                                 'references/sub/x.md', 'references/.hidden.md'])
def test_a_manifest_entry_outside_the_skill_rule_is_refused_before_anything_is_written(tmp_path, monkeypatch,
                                                                                      rel):
    src = tmp_path / 'src'
    src.mkdir()
    (src / 'SKILL.md').write_text('# skill\n')
    (src / 'manifest.json').write_text(json.dumps({'files': {'SKILL.md': {}, rel: {}}}))
    monkeypatch.setattr(skill, 'skill_dir', lambda name='rtl8814au': str(src))
    dest = tmp_path / 'dest'
    dest.mkdir()
    refused(['skill', '--install', str(dest)], rel)
    assert os.listdir(str(dest)) == []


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
