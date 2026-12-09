# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The release workflow's promises, read from .github/workflows/release.yml as text (no YAML dependency).

It runs only for a v* tag, builds the sdist and the pure wheel, checks the tag against the package version,
attaches everything to the GitHub Release, and publishes to PyPI through Trusted Publishing: environment
"pypi", an id-token, pypa/gh-action-pypi-publish, and no API token anywhere.
"""
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
WF = os.path.join(ROOT, '.github', 'workflows', 'release.yml')


def text():
    with open(WF, encoding='utf-8') as f:
        return f.read()


def jobs(t):
    """{job name: its text}, for the jobs block's two-space-indented keys."""
    body = t.split('\njobs:\n', 1)[1]
    out, name = {}, None
    for line in body.splitlines():
        m = re.match(r'^  ([a-z0-9-]+):\s*$', line)
        if m:
            name = m.group(1)
            out[name] = ''
        elif name:
            out[name] += line + '\n'
    return out


def test_runs_only_for_version_tags():
    t = text()
    on = t.split('\non:\n', 1)[1].split('\n\n', 1)[0]
    # a version tag only: v1.0.0, v1.0.0rc1; never a work tag that happens to start with v
    assert re.search(r"tags:\s*\[\s*'v\[0-9\]\+\.\[0-9\]\+\.\[0-9\]\+\*'\s*\]", on), on
    assert 'branches' not in on and 'pull_request' not in on and 'schedule' not in on


def test_the_integrator_jobs_exist():
    assert {'sdist', 'wheel-pure', 'release', 'publish'} <= set(jobs(text()))


def test_every_build_job_uploads_a_dist_artifact():
    j = jobs(text())
    for name in ('sdist', 'wheel-pure'):
        assert 'actions/upload-artifact@' in j[name] and 'name: dist-%s' % name in j[name], name


def test_the_pure_wheel_is_built_without_the_c_helper():
    assert "RTL8814AU_BUILD_C: '0'" in jobs(text())['wheel-pure']


def test_the_tag_must_equal_the_package_version():
    sdist = jobs(text())['sdist']
    assert 'v$version' in sdist
    # the version is read where it is written (python/src/rtl8814au/__init__.py), not from pyproject.toml
    assert 'python/src/rtl8814au/__init__.py' in sdist and 'pyproject' not in sdist


def test_the_version_is_written_once():
    with open(os.path.join(ROOT, 'pyproject.toml'), encoding='utf-8') as f:
        py = f.read()
    project = py.split('\n[project]\n', 1)[1].split('\n[', 1)[0]
    assert not re.search(r'^version\s*=', project, re.M), 'pyproject.toml writes a version of its own'
    assert re.search(r'^dynamic\s*=\s*\["version"\]', project, re.M)
    hv = py.split('\n[tool.hatch.version]\n', 1)[1].split('\n[', 1)[0]
    assert re.search(r'^path\s*=\s*"python/src/rtl8814au/__init__.py"', hv, re.M)
    with open(os.path.join(ROOT, 'python', 'src', 'rtl8814au', '__init__.py'), encoding='utf-8') as f:
        assert len(re.findall(r'^__version__ = ', f.read(), re.M)) == 1


def test_release_collects_every_dist_artifact_after_every_build():
    j = jobs(text())
    r = j['release']
    needs = re.search(r'needs:\s*\[([^\]]*)\]', r).group(1)
    builds = [n for n in j if n not in ('release', 'publish', 'check')]
    assert set(x.strip() for x in needs.split(',')) == set(builds), (needs, builds)
    assert 'pattern: dist-*' in r and 'merge-multiple: true' in r
    assert 'contents: write' in r


def test_publish_uses_trusted_publishing_only():
    t = text()
    p = jobs(t)['publish']
    assert re.search(r'environment:\s*\n\s*name: pypi', p) or 'environment: pypi' in p
    assert 'id-token: write' in p
    assert 'pypa/gh-action-pypi-publish@' in p
    assert 'needs: [release]' in p
    for word in ('password', 'PYPI_TOKEN', 'API_TOKEN', 'secrets.'):
        assert word not in t, word


def test_publish_leaves_the_armv6_wheel_on_the_release_only():
    p = jobs(text())['publish']
    assert 'linux_armv6l' in p


def test_every_action_is_pinned_to_a_commit():
    # a tag or branch of an action can move under the release; a commit cannot (the version rides in a comment)
    for line in text().splitlines():
        m = re.search(r'uses:\s*(\S+)', line)
        if m:
            assert re.fullmatch(r'[\w.-]+/[\w.-]+@[0-9a-f]{40}', m.group(1)), line
            assert '#' in line, line


def test_nothing_is_built_or_published_before_the_checks_pass():
    j = jobs(text())
    assert 'check' in j
    check = j['check']
    assert 'make -C tools/api-manifest-test check' in check and 'python/tests' in check
    for name in ('sdist', 'wheel-pure'):
        assert re.search(r'needs:\s*\[?\s*check', j[name]), name
