# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The catalog's examples, generated: every example in api/openrpc.json is a call run through the SDK over the
adapter recorded in tests/fixtures/nl80211 (tests/fake.py), never a value typed by hand (decision 44).

  python python/tests/catalog_examples.py --write   rewrite the `examples` of api/openrpc.json
  python python/tests/catalog_examples.py --check   exit 1 when they differ from what the runs give now

A recipe names the request, the state of the fake adapter and the params; values that depend on the adapter (a
frequency, a width) are taken from that adapter's own adapter.capabilities answer. The result (or the refusal's
code and hint) is what the SDK answered. Each example's description names the recordings the run replayed and the
answers tests/owed.json still models, so a reader can tell a recorded answer from a modeled one; rule C6 fails an
example without that description. An op the SDK does not implement yet (api/pending.json) keeps the examples
written for it, which state no adapter value, until it lands. tests/test_catalog_examples.py fails on drift.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
CATALOG = os.path.join(ROOT, 'api', 'openrpc.json')
PENDING = os.path.join(ROOT, 'api', 'pending.json')
for p in (os.path.join(ROOT, 'python', 'src'), HERE, os.path.join(ROOT, 'tools', 'api-manifest')):
    if p not in sys.path:
        sys.path.insert(0, p)

import docs  # noqa: E402  (rule C6 reads the descriptions this file writes)
import fake  # noqa: E402
import rtl8814au  # noqa: E402,F401  (registers the ops)
from rtl8814au import ops  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

GENERATED, WRITTEN = docs.GENERATED, docs.WRITTEN
IF = 'wlan0'  # the recorded adapter's interface, as the recording names it


class ExampleError(Exception):
    pass


def alone(w):
    """W without the other driver's adapter (foreign_wiphy), so a run models no answer it does not need."""
    del w['wiphys'][1]
    del w['ifaces']['wlan9']
    return w


def lone(**kw):
    return alone(fake.world(**kw))


def station(w):
    w['ifaces'][IF]['iftype'] = fake.IFTYPE['station']
    return w


def down(w):
    w['ifaces'][IF]['up'] = False
    return w


def run(op, params, w, allow=()):
    """OP called with PARAMS over the fake world W: (envelope, recordings replayed, answers modeled)."""
    used = []
    replay = fake.REC.replay

    def note(fx):
        used.append(fx['fixture'] + '.json')
        return replay(fx)
    fake.REC.replay = note
    try:
        t = fake.FakeTransport(w)
        env = ops.Caller(load(), ops.REGISTRY, t).call(op, dict(params), allow=allow)
    finally:
        fake.REC.replay = replay
    return env, sorted(set(used)), sorted(t.modeled)


def channel_choice(caps):
    """From the adapter's own bands: the band offering the widest width, its first frequency with no flag and not
    disabled, that width; plus a frequency it does not list, a disabled one, and a width wider than it offers."""
    bands = caps['bands']
    band = max(sorted(bands), key=lambda b: max(bands[b]['widths']))
    b = bands[band]
    free = [f for f in b['freqs'] if f not in b['disabled'] and str(f) not in b['flags']]
    if not free:
        raise ExampleError('adapter.capabilities lists no usable frequency on %s' % band)
    listed = set(b['freqs']) | set(b['disabled'])
    unlisted = next(f for f in range(free[0] + 1, free[0] + 100) if f not in listed)
    return {'freq': free[0], 'width': max(b['widths']), 'unlisted': unlisted,
            'disabled': b['disabled'][0] if b['disabled'] else None, 'too_wide': 2 * max(b['widths'])}


def recipes():
    """(op, example name, world, params, allow) in the order the catalog shows them."""
    caps_env, _, _ = run('adapter.capabilities', {'adapter': fake.PHY}, lone())
    if not caps_env['ok']:
        raise ExampleError('adapter.capabilities over the recording: %s' % json.dumps(caps_env['error']))
    ch = channel_choice(caps_env['result'])
    on = {'ifname': IF, 'freq': ch['freq'], 'width': ch['width']}
    out = [
        ('driver.identity', 'the module, loaded', lone(), {}, ()),
        ('driver.doctor', 'a process without privileges', lone(caps=()), {}, ()),
        ('ops.list', 'the read ops, for a process without privileges', lone(caps=()), {'safety': 'read'}, ()),
        ('manifest.get', 'the versions', lone(), {}, ()),
        ('adapter.list', 'an adapter of this driver beside one of another', fake.world(), {}, ()),
        ('adapter.capabilities', 'what the adapter offers now', lone(), {'adapter': fake.PHY}, ()),
        ('iface.list', "the adapter's interface", lone(), {}, ()),
        ('iface.info', 'a monitor interface', lone(), {'ifname': IF}, ()),
        ('counters.read', 'the counters of an interface', lone(), {'ifname': IF}, ()),
        ('params.read', 'one parameter', lone(), {'names': ['rtw_inject_hold_us']}, ()),
        ('monitor.profile', 'the module of this tree', lone(), {'ifname': IF}, ()),
        ('monitor.profile', 'a module that reports no rtw_api', lone(rtw_api=None), {'ifname': IF}, ()),
        ('monitor.sample', 'on a station interface', station(lone()), {'ifname': IF}, ()),
        ('link.set_state', 'take the link down', lone(), {'ifname': IF, 'up': False}, ('disruptive',)),
        ('iface.set_type', 'make a station interface a monitor (its link down first)', down(station(lone())),
         {'ifname': IF, 'iftype': 'monitor'}, ('disruptive',)),
        ('iface.set_monitor_flags', 'ask for frames with a bad FCS', lone(),
         {'ifname': IF, 'flags': ['fcsfail']}, ()),
        ('iface.set_monitor_flags', 'clear the flags of a station interface', station(lone()),
         {'ifname': IF, 'flags': []}, ()),
        ('iface.set_channel', 'the widest width the adapter offers, on its first free channel of that band',
         lone(), on, ()),
        ('iface.set_channel', 'a frequency the adapter does not list', lone(),
         dict(on, freq=ch['unlisted'], width=20), ()),
        ('iface.set_channel', 'a width wider than the band offers', lone(), dict(on, width=ch['too_wide']), ()),
        ('iface.set_channel', 'on a station interface', station(lone()), on, ()),
        ('iface.set_channel', 'a monitor interface whose link is down', down(lone()), on, ()),
        ('iface.add_monitor', 'a monitor vif beside the interface', lone(),
         {'adapter': fake.PHY, 'name': 'mon0'}, ()),
        ('iface.add_monitor', 'a second monitor vif on the same adapter', lone(with_vif=True),
         {'adapter': fake.PHY, 'name': 'mon1'}, ()),
        ('iface.del', 'delete the monitor vif', lone(with_vif=True), {'ifname': 'mon0'}, ('disruptive',)),
        ('iface.del', 'it is already gone', lone(), {'ifname': 'mon0'}, ('disruptive',)),
    ]
    if ch['disabled'] is not None:
        out.insert(out.index(next(r for r in out if r[1] == 'a width wider than the band offers')) + 1,
                   ('iface.set_channel', 'a channel the adapter lists as disabled', lone(),
                    dict(on, freq=ch['disabled'], width=20), ()))
    return out


def describe(used, modeled):
    src = ('the recordings %s (%s)' % (', '.join(used), docs.FIXTURES)) if used else 'no kernel answer'
    text = '%s from %s' % (GENERATED, src)
    if modeled:
        text += '; modeled, not yet recorded: %s (python/tests/owed.json)' % ', '.join(modeled)
    return text + ". One adapter's answer: yours reports its own."


def examples(cat):
    """{op: [example]} for every implemented op of CAT."""
    methods = dict((m['name'], m) for m in cat['methods'])
    out = {}
    for op, name, w, params, allow in recipes():
        if op not in methods:
            raise ExampleError('recipe for %s, which the catalog does not have' % op)
        env, used, modeled = run(op, params, w, allow)
        ex = {'name': name, 'description': describe(used, modeled),
              'params': [{'name': k, 'value': v} for k, v in params.items()]}
        if env['ok']:
            ex['result'] = {'name': methods[op]['result']['name'], 'value': env['result']}
        else:
            ex['x-error'] = {'code': env['error']['code'], 'hint': env['error']['hint']}
        out.setdefault(op, []).append(ex)
    return out


def pending_ops():
    with open(PENDING, encoding='utf-8') as f:
        return [x['requires']['op'] for x in json.load(f)['pending'] if 'op' in x['requires']]


def render(text):
    """TEXT (api/openrpc.json) with every method's `examples` replaced by the generated ones, one per line; the
    rest of the file is kept byte for byte."""
    cat = json.loads(text)
    gen = examples(cat)
    pending = pending_ops()
    missing = sorted(m['name'] for m in cat['methods'] if m['name'] not in gen and m['name'] not in pending)
    if missing:
        raise ExampleError('no recipe for %s' % ', '.join(missing))
    lines = text.split('\n')
    out, i, op = [], 0, None
    while i < len(lines):
        line = lines[i]
        s = line.strip()
        if s.startswith('"name": "') and line.startswith('      "name"'):
            op = json.loads('{%s}' % s.rstrip(','))['name']
        if s == '"examples": [' and op in gen:
            out.append(line)
            indent = line[:len(line) - len(line.lstrip())] + '  '
            j = i + 1
            while lines[j].strip() != ']':
                j += 1
            body = [indent + json.dumps(e) for e in gen.pop(op)]
            out += [b + ',' for b in body[:-1]] + body[-1:]
            i = j
            continue
        out.append(line)
        i += 1
    if gen:
        raise ExampleError('the catalog has no examples block for %s' % ', '.join(sorted(gen)))
    new = '\n'.join(out)
    json.loads(new)
    return new


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv not in (['--write'], ['--check']):
        print(__doc__.split('\n\n')[1])
        return 2
    with open(CATALOG, encoding='utf-8') as f:
        have = f.read()
    try:
        want = render(have)
    except ExampleError as e:
        print('catalog-examples: %s' % e)
        return 1
    if argv == ['--write']:
        if want != have:
            with open(CATALOG, 'w', encoding='utf-8', newline='\n') as f:
                f.write(want)
        return 0
    if want != have:
        print('catalog-examples: api/openrpc.json examples differ from the runs; run %s --write'
              % os.path.relpath(__file__, ROOT))
        return 1
    print('catalog-examples: every example is a run over the recorded adapter')
    return 0


if __name__ == '__main__':
    sys.exit(main())
