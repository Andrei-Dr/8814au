# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""api/params.json: every module parameter the source can build, with its documentation.

From the source (every .c/.h outside tools/): name, type, perm, array count
variable, the file and #if guard of the module_param line, and whether the
variable is read anywhere but in loadparam() (read_after_load: the only
parameters whose value can matter after the module is loaded; "perm 0644"
alone does not make one live).

From 8814au.conf, its one documentation line per parameter
("#   NAME=DEFAULT  TEXT", the form tools/param-docs-test checks): default,
the build option of a "(CONFIG_X)" text, the "(live)" marker, the text.

Fails closed: a module_param form it does not know, a parameter without its
conf line, or no loadparam() is an error.
"""
import re

import ctext


class FactsError(Exception):
    pass


CONF_LINE = re.compile(r'^#   ([A-Za-z0-9_]+)=(\S+)  (\S.*)$', re.M)
PARAM = re.compile(r'\bmodule_param(_named|_array_named|_array|_string|_cb)?\s*\(([^;]*?)\)\s*;', re.S)
LOADPARAM_FILE = 'os_dep/linux/os_intfs.c'


def _conf(root):
    docs = {}
    conf = ctext.read(root, '8814au.conf')
    for m in CONF_LINE.finditer(conf):
        name, default, text = m.group(1), m.group(2), m.group(3).strip()
        line = conf.count('\n', 0, m.start()) + 1
        live = False
        build = None
        while True:
            mm = re.match(r'\((CONFIG_[A-Z0-9_]+|live)\)\s*', text)
            if not mm:
                break
            if mm.group(1) == 'live':
                live = True
            else:
                build = mm.group(1)
            text = text[mm.end():]
        docs[name] = {'default': default, 'build_option': build, 'live': live, 'doc': text, 'line': line}
    return docs


def sources(root):
    """[(parameter, file, line)] of the 8814au.conf line each parameter's documentation is copied from."""
    return [(name, '8814au.conf', d['line']) for name, d in sorted(_conf(root).items(), key=lambda kv: kv[1]['line'])]


def _sites(root):
    sites = []
    texts = {}
    for rel in ctext.source_files(root):
        raw = ctext.read(root, rel)
        if 'module_param' not in raw:
            texts[rel] = None
            continue
        text = ctext.strip_comments(raw)
        texts[rel] = text
        guards = ctext.line_guards(text)
        for m in PARAM.finditer(text):
            kind = m.group(1) or ''
            args = [a.strip() for a in m.group(2).split(',')]
            if kind == '' and len(args) == 3:
                name, typ, perm, array = args[0], args[1], args[2], None
            elif kind == '_cb' and len(args) == 4:
                # module_param_cb(name, &ops, &var, perm): the type is the variable's, from its declaration
                name, var, perm, array = args[0], args[2].lstrip('&').strip(), args[3], None
                typ = _decl_type(text, var)
                if typ is None:
                    raise FactsError('%s: module_param_cb(%s): no declaration of %s of a type this generator knows'
                                     % (rel, name, var))
            elif kind == '_array' and len(args) == 4:
                name, typ, perm = args[0], args[1], args[3]
                cnt = args[2]
                if not re.fullmatch(r'&\s*[A-Za-z_]\w*|NULL', cnt):
                    raise FactsError('%s: module_param_array(%s): count %r is not &var or NULL' % (rel, name, cnt))
                array = {'count_var': None if cnt == 'NULL' else cnt.lstrip('&').strip()}
            else:
                raise FactsError('%s: module_param%s(%s) is a form this generator does not know' %
                                 (rel, kind, ', '.join(args)))
            if not re.fullmatch(r'0[0-7]{3}', perm):
                raise FactsError('%s: %s: perm %r is not an octal literal' % (rel, name, perm))
            line = ctext.line_of(text, m.start())
            sites.append({'name': name, 'type': typ, 'perm': perm, 'array': array, 'file': rel,
                          'guard': guards[line]})
    return sites


# C declaration -> the module_param type word of the same variable (include/linux/moduleparam.h's param_ops_*)
DECL_TYPES = ((r'char\s*\*', 'charp'), (r'unsigned\s+int|uint', 'uint'), (r'int', 'int'), (r'bool', 'bool'),
              (r'unsigned\s+short|ushort', 'ushort'), (r'short', 'short'), (r'unsigned\s+long|ulong', 'ulong'),
              (r'long', 'long'), (r'u8|unsigned\s+char|byte', 'byte'))


def _decl_type(text, var):
    for pat, word in DECL_TYPES:
        if re.search(r'^\s*(?:static\s+)?(?:const\s+)?(?:%s)\s*%s\s*(?:=|;)' % (pat, re.escape(var)), text, re.M):
            return word
    return None


def _read_after_load(root, names):
    """Names referenced outside their own declarations and loadparam()."""
    found = set()
    pat = re.compile(r'\b(%s)\b' % '|'.join(re.escape(n) for n in sorted(names)))
    lp_seen = False
    for rel in ctext.source_files(root):
        raw = ctext.read(root, rel)
        if not pat.search(raw):
            continue
        text = ctext.strip_comments(raw)
        skip = []
        if re.search(r'\bloadparam\s*\([^;{]*\)\s*\{', text):
            skip.append(ctext.function_span(text, 'loadparam'))
            lp_seen = True
        offset = 0
        for line in text.split('\n'):
            start = offset
            offset += len(line) + 1
            if any(a <= start < b for a, b in skip):
                continue
            s = line.strip()
            if re.match(r'(module_param\w*|MODULE_PARM_DESC)\s*\(', s) or s.startswith('extern '):
                continue
            for m in pat.finditer(line):
                n = m.group(1)
                # a definition at file scope: TYPE NAME [= ...]; or TYPE NAME[...] ...
                if re.match(r'(?:static\s+)?(?:const\s+)?(?:unsigned\s+)?[A-Za-z_]\w*\s*\*?\s*%s\s*(\[[^\]]*\])?\s*(=|;)'
                            % re.escape(n), s):
                    continue
                found.add(n)
    if not lp_seen:
        raise FactsError('no loadparam() in the source: read_after_load cannot be told apart')
    return found


def generate(root):
    sites = _sites(root)
    docs = _conf(root)
    names = [s['name'] for s in sites]
    dup = sorted(set(n for n in names if names.count(n) > 1))
    if dup:
        raise FactsError('module_param more than once: %s' % ' '.join(dup))
    missing = sorted(set(names) - set(docs))
    if missing:
        raise FactsError('no 8814au.conf line for: %s' % ' '.join(missing))
    extra = sorted(set(docs) - set(names))
    if extra:
        raise FactsError('8814au.conf documents what is not a parameter: %s' % ' '.join(extra))
    ral = _read_after_load(root, names)
    out = []
    for s in sorted(sites, key=lambda x: x['name']):
        d = docs[s['name']]
        out.append({
            'name': s['name'], 'type': s['type'], 'perm': s['perm'], 'array': s['array'],
            'file': s['file'], 'guard': s['guard'],
            'default': d['default'], 'build_option': d['build_option'], 'live': d['live'],
            'read_after_load': s['name'] in ral, 'doc': d['doc'],
        })
    return {'count': len(out), 'params': out}


STRUCTURAL = ('name', 'type', 'perm', 'array', 'file', 'guard', 'default', 'build_option', 'live',
              'read_after_load')


def structural(facts):
    """The part of params.json the API id hashes: everything but the doc text."""
    return [{k: p[k] for k in STRUCTURAL} for p in facts['params']]
