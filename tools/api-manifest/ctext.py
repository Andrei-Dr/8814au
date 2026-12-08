# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Reading driver C source as text, for the manifest generators.

No preprocessor runs: the manifest describes every build the source can make,
so each fact carries the #if text it sits under (its guard) instead of a
value for one configuration. Everything here fails closed: an unbalanced
conditional or a function that cannot be found is an error, never a guess.
"""
import os
import re


class CError(Exception):
    pass


def strip_comments(src):
    """The source with comments blanked out; strings, char literals and line numbers kept."""
    out = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c == '/' and src.startswith('/*', i):
            j = src.find('*/', i + 2)
            if j < 0:
                raise CError('comment without an end')
            out.append(re.sub(r'[^\n]', ' ', src[i:j + 2]))
            i = j + 2
        elif c == '/' and src.startswith('//', i):
            j = src.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i))
            i = j
        elif c in '"\'':
            j = i + 1
            while j < n and src[j] != c:
                if src[j] == '\\':
                    j += 1
                elif src[j] == '\n':
                    break
                j += 1
            out.append(src[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def _logical_lines(text):
    """(first physical line index, joined text) for each line, backslash continuations joined."""
    lines = text.split('\n')
    i = 0
    while i < len(lines):
        start, acc = i, lines[i]
        while acc.endswith('\\') and i + 1 < len(lines):
            i += 1
            acc = acc[:-1] + ' ' + lines[i].strip()
        yield start, i, acc
        i += 1


def _norm(expr):
    return ' '.join(expr.split())


def line_guards(text):
    """For each physical line of comment-free TEXT: the list of conditions it is compiled under."""
    lines = text.split('\n')
    guards = [None] * len(lines)
    # stack of frames: {'conds': [conditions of this level so far], 'cur': active condition list}
    stack = []
    phys = list(_logical_lines(text))
    k = 0
    while k < len(phys):
        start, end, line = phys[k]
        cur = stack[-1]['active'] if stack else []
        m = re.match(r'\s*#\s*(\w+)\s*(.*)$', line)
        d = m.group(1) if m else None
        arg = _norm(m.group(2)) if m else ''
        if d in ('ifdef', 'ifndef', 'if'):
            if d == 'ifdef':
                cond, neg = arg, '!' + arg
            elif d == 'ifndef':
                cond, neg = '!' + arg, arg
            else:
                cond, neg = arg, '!(%s)' % arg
            include_guard = False
            if d == 'ifndef' and k + 1 < len(phys):
                nm = re.match(r'\s*#\s*define\s+(\w+)\s*$', phys[k + 1][2])
                include_guard = bool(nm and nm.group(1) == arg)
            if include_guard:
                stack.append({'base': cur, 'negs': [], 'active': cur, 'ig': True})
            else:
                stack.append({'base': cur, 'negs': [neg], 'active': cur + [cond], 'ig': False})
        elif d == 'elif':
            if not stack or stack[-1]['ig']:
                raise CError('#elif without #if (line %d)' % (start + 1))
            f = stack[-1]
            f['active'] = f['base'] + f['negs'] + [arg]
            f['negs'].append('!(%s)' % arg)
        elif d == 'else':
            if not stack:
                raise CError('#else without #if (line %d)' % (start + 1))
            f = stack[-1]
            f['active'] = f['base'] + f['negs']
        elif d == 'endif':
            if not stack:
                raise CError('#endif without #if (line %d)' % (start + 1))
            stack.pop()
        for i in range(start, end + 1):
            guards[i] = list(stack[-1]['active']) if stack else []
            if d in ('ifdef', 'ifndef', 'if', 'elif', 'else', 'endif'):
                guards[i] = list(cur)
        k += 1
    if stack:
        raise CError('%d #if without #endif' % len(stack))
    return guards


def function_span(text, name):
    """(start, end) offsets of the body of function NAME, braces included, in comment-free TEXT."""
    m = re.search(r'^[A-Za-z_][\w \t\*]*\b%s\s*\([^;{]*\)\s*\{' % re.escape(name), text, re.M)
    if not m:
        raise CError('function %s not found' % name)
    i = m.end() - 1
    depth = 0
    for j in range(i, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return m.start(), j + 1
    raise CError('function %s has no end' % name)


_CTRL = re.compile(r'(?:\}\s*)?((?:else\s+)?if\s*\(.*\)|else|for\s*\(.*\)|while\s*\(.*\))\s*(\{?)')


def enclosing(text, start):
    """The control lines (if, else if, else, for, while) around offset START of comment-free TEXT,
    innermost first, up to the function body; braced blocks and one-statement bodies alike."""
    chain = []
    pos = start
    for _ in range(1000):
        ls = text.rfind('\n', 0, pos) + 1
        prev = None
        for line in reversed(text[:ls].split('\n')[:-1]):
            s = line.strip()
            if s and not s.startswith('#'):
                prev = s
                break
        m = _CTRL.fullmatch(prev) if prev else None
        if m and not m.group(2):
            chain.append(' '.join(m.group(1).split()))
            pos = text.rfind(prev, 0, ls)
            continue
        depth = 0
        opener = None
        for i in range(pos - 1, -1, -1):
            c = text[i]
            if c == '}':
                depth += 1
            elif c == '{':
                if depth == 0:
                    opener = i
                    break
                depth -= 1
        if opener is None:
            return chain
        ols = text.rfind('\n', 0, opener) + 1
        m = _CTRL.fullmatch(text[ols:opener + 1].strip())
        if not m:
            return chain
        chain.append(' '.join(m.group(1).split()))
        # "} else {": the scan goes on from that "}", which skips the block it closes
        line = text[ols:opener]
        pos = ols + line.index('}') + 1 if line.lstrip().startswith('}') else ols
    raise CError('enclosing(): no end')


def condition(ctrl):
    """'if (X)' -> 'X'; 'else if (X)' -> 'X'; anything else unchanged."""
    m = re.fullmatch(r'(?:else\s+)?if\s*\((.*)\)', ctrl)
    return m.group(1).strip() if m else ctrl


def source_files(root):
    """Every .c and .h under ROOT outside tools/ and .git, relative, sorted."""
    out = []
    for d, dirs, files in os.walk(root):
        rel = os.path.relpath(d, root)
        if rel == '.':
            dirs[:] = sorted(x for x in dirs if x not in ('tools', '.git', 'api', 'python'))
        else:
            dirs.sort()
        for f in sorted(files):
            if f.endswith(('.c', '.h')):
                out.append(os.path.normpath(os.path.join(rel, f)))
    return sorted(out)


def read(root, rel):
    with open(os.path.join(root, rel), encoding='utf-8', errors='surrogateescape') as f:
        return f.read()


def line_of(text, offset):
    return text.count('\n', 0, offset)
