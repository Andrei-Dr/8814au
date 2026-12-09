# SPDX-License-Identifier: GPL-2.0
"""objgen.py: the object API is generated from the catalog, bound by a rule, and fails closed."""
import copy
import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'api-manifest'))
import objgen  # noqa: E402

REF = '#/components/schemas/'


def p(name, schema, required=True, **kw):
    d = {'name': name, 'required': required, 'schema': schema}
    d.update(kw)
    return d


def m(name, params=(), safety='read', result='Thing', **kw):
    d = {'name': name, 'summary': 'Do %s.' % name, 'params': list(params),
         'result': {'name': 'r', 'schema': {'$ref': REF + result}},
         'errors': [{'code': 1, 'message': 'not_found'}],
         'x-safety': safety, 'x-privilege': 'none' if safety == 'read' else 'CAP_NET_ADMIN',
         'x-idempotent': True, 'x-transport': {'kind': 'sysfs'}, 'x-requires': [], 'x-since': '1.0',
         'x-conformance': name.replace('.', '_')}
    d.update(kw)
    return d


IFNAME = {'$ref': REF + 'Ifname'}
ADAPTER = {'$ref': REF + 'AdapterRef'}


def catalog(methods, codes=None):
    return {
        'openrpc': '1.3.2', 'info': {'title': 't', 'version': '1.0'},
        'x-error-codes': codes if codes is not None else {
            'not_found': 'it does not exist',
            'wrong_state': {'meaning': 'the live state is wrong', 'hint': 'fix it first', 'retryable': False}},
        'methods': methods,
        'components': {'schemas': {
            'Ifname': {'type': 'string', 'pattern': '^[a-z0-9]{1,15}$'},
            'AdapterRef': {'type': 'string', 'description': 'A wiphy name or an interface name.'},
            'Freq': {'type': 'integer', 'minimum': 2300, 'maximum': 7200, 'description': 'MHz'},
            'Thing': {'type': 'object', 'properties': {'a': {'type': 'integer'}}},
            'Listing': {'type': 'array', 'items': {'type': 'string'}},
        }},
    }


BASE = [
    m('driver.identity'),
    m('adapter.list'),
    m('adapter.capabilities', [p('adapter', ADAPTER)]),
    m('iface.list', [p('adapter', ADAPTER, required=False)]),
    m('iface.info', [p('ifname', IFNAME)]),
    m('iface.set_channel', [p('ifname', IFNAME), p('freq', {'$ref': REF + 'Freq'}),
                            p('width', {'enum': [20, 40, 80], 'default': 20}, required=False),
                            p('center_freq1', {'$ref': REF + 'Freq'}, required=False, description='Needed at 40.')],
      safety='reversible',
      **{'x-preconditions': [{'iface_type': 'monitor', 'fixed_by': 'iface.set_type'}]}),
    m('iface.set_type', [p('ifname', IFNAME), p('iftype', {'enum': ['station', 'monitor']})], safety='disruptive'),
    m('iface.del', [p('ifname', IFNAME)], safety='disruptive'),
    m('iface.add_monitor', [p('adapter', ADAPTER), p('name', IFNAME),
                            p('flags', {'type': 'array', 'items': {'enum': ['fcsfail']}, 'default': []},
                              required=False)], safety='reversible'),
    m('counters.read', [p('ifname', IFNAME), p('names', {'type': 'array', 'items': {'type': 'string'}}, required=False)]),
    m('monitor.sample', [p('ifname', IFNAME), p('max_frames', {'type': 'integer', 'default': 16}, required=False),
                         p('wait_ms', {'type': 'integer', 'default': 2000}, required=False)]),
    m('params.set', [p('name', {'type': 'string'}), p('value', {'type': ['integer', 'string']})], safety='reversible'),
    m('reg.set', [p('alpha2', {'type': 'string'})], safety='persistent'),
]


def bind(methods):
    return dict((b['op'], b) for b in objgen.binding(catalog(methods)))


class Binding(unittest.TestCase):
    def test_subject_by_param_and_home_group(self):
        b = bind(BASE)
        self.assertEqual((b['iface.info']['subject'], b['iface.info']['namespace'], b['iface.info']['method']),
                         ('Interface', None, 'info'))
        self.assertEqual((b['counters.read']['subject'], b['counters.read']['namespace'],
                          b['counters.read']['method']), ('Interface', 'counters', 'read'))
        self.assertEqual((b['monitor.sample']['subject'], b['monitor.sample']['namespace']), ('Monitor', None))
        self.assertEqual((b['adapter.capabilities']['subject'], b['adapter.capabilities']['namespace']),
                         ('Adapter', None))
        self.assertEqual((b['iface.add_monitor']['subject'], b['iface.add_monitor']['namespace'],
                          b['iface.add_monitor']['method']), ('Adapter', 'iface', 'add_monitor'))
        self.assertEqual(b['iface.add_monitor']['subject_param'], 'adapter')

    def test_an_optional_adapter_still_binds(self):
        self.assertEqual(bind(BASE)['iface.list']['subject'], 'Adapter')

    def test_ops_without_a_subject_live_on_the_client_only(self):
        b = bind(BASE)
        self.assertEqual((b['driver.identity']['subject'], b['adapter.list']['subject']), (None, None))
        self.assertEqual((b['params.set']['subject'], b['params.set']['method']), (None, 'set'))

    def test_a_keyword_verb_gets_a_trailing_underscore(self):
        self.assertEqual(bind(BASE)['iface.del']['method'], 'del_')

    def test_params_split_into_positional_and_keyword_only(self):
        b = bind(BASE)['iface.set_channel']
        self.assertEqual([x['name'] for x in b['positional']], ['freq'])
        self.assertEqual([x['name'] for x in b['keyword']], ['width', 'center_freq1'])
        c = bind(BASE)['iface.set_channel']['client_positional']
        self.assertEqual([x['name'] for x in c], ['ifname', 'freq'])

    def test_call_options_follow_the_safety_class(self):
        b = bind(BASE)
        self.assertEqual(b['iface.info']['options'], ['timeout_ms'])
        self.assertEqual(b['iface.set_channel']['options'], ['dry_run', 'timeout_ms'])
        self.assertEqual(b['iface.set_type']['options'], ['dry_run', 'allow', 'timeout_ms'])
        self.assertEqual(b['reg.set']['options'], ['dry_run', 'allow', 'timeout_ms'])


class CallForm(unittest.TestCase):
    def test_subject_client_and_unbound_forms(self):
        cat = catalog(BASE)
        comp = cat['components']['schemas']
        b = dict((x['op'], x) for x in objgen.binding(cat))
        self.assertEqual(objgen.call_form(b['iface.set_channel'], comp),
                         'Interface(ifname).set_channel(freq, *, width=20, center_freq1=None, dry_run=False, '
                         'timeout_ms=None)')
        self.assertEqual(objgen.call_form(b['iface.set_channel'], comp, client=True),
                         'client().iface.set_channel(ifname, freq, *, width=20, center_freq1=None, dry_run=False, '
                         'timeout_ms=None)')
        self.assertEqual(objgen.call_form(b['counters.read'], comp),
                         'Interface(ifname).counters.read(*, names=None, timeout_ms=None)')
        self.assertEqual(objgen.call_form(b['iface.del'], comp),
                         'Interface(ifname).del_(*, dry_run=False, allow=(), timeout_ms=None)')
        self.assertEqual(objgen.call_form(b['driver.identity'], comp), 'client().driver.identity(*, timeout_ms=None)')
        self.assertEqual(objgen.call_form(b['iface.add_monitor'], comp),
                         'Adapter(adapter).iface.add_monitor(name, *, flags=(), dry_run=False, timeout_ms=None)')


class FailClosed(unittest.TestCase):
    def fails(self, methods, text, codes=None):
        with self.assertRaises(objgen.ObjGenError) as cm:
            objgen.render(catalog(methods, codes))
        self.assertIn(text, str(cm.exception))

    def test_a_param_named_like_a_call_option(self):
        for opt in objgen.OPTIONS:
            self.fails([m('iface.x', [p('ifname', IFNAME), p(opt, {'type': 'boolean'})], safety='reversible')],
                       "iface.x: param '%s' is a call option" % opt)

    def test_a_param_a_method_cannot_take(self):
        for name in ('from', 'a-b', 'self'):
            self.fails([m('iface.x', [p('ifname', IFNAME), p(name, {'type': 'string'})])],
                       "iface.x: param '%s' is not a Python identifier a method can take" % name)

    def test_a_group_that_is_a_keyword(self):
        self.fails([m('class.x')], "class.x: the group 'class' is a Python keyword")

    def test_an_optional_param_without_default_that_admits_null(self):
        self.fails([m('iface.x', [p('ifname', IFNAME), p('v', {'type': ['integer', 'null']}, required=False)])],
                   "iface.x: optional param 'v' has no default and admits null")

    def test_a_name_used_twice_on_one_class(self):
        self.fails(BASE + [m('iface.counters', [p('ifname', IFNAME)])],
                   "Interface: 'counters' is both")
        self.fails(BASE + [m('call.x')], "Client: 'call' is both")

    def test_a_name_used_twice_in_the_module(self):
        self.fails(BASE, "the module: 'InterfaceCounters' is both the error class of interface_counters",
                   codes={'interface_counters': 'x'})
        self.fails(BASE, "the module: 'Reply' is both", codes={'reply': 'x'})
        self.fails(BASE, "the module: 'FooBar' is both the error class of foo_bar and the error class of foo__bar",
                   codes={'foo_bar': 'x', 'foo__bar': 'y'})
        self.fails(BASE + [m('base.x')], "the module: 'ClientBase' is both")

    def test_a_result_that_is_not_an_object(self):
        self.fails([m('iface.x', [p('ifname', IFNAME)], result='Listing')], 'iface.x: the result is not an object')

    def test_an_op_name_without_a_group(self):
        self.fails([m('identity')], "identity: an op name is <group>.<verb>")

    def test_an_unknown_ref(self):
        self.fails([m('iface.x', [p('ifname', {'$ref': REF + 'Nope'})])], 'does not resolve')

    def test_an_error_code_that_is_not_an_identifier_word(self):
        self.fails(BASE, "error code 'Not-Found'", codes={'Not-Found': 'x'})

    def test_a_precondition_with_no_text(self):
        self.fails([m('iface.x', [p('ifname', IFNAME)], **{'x-preconditions': [{'phase': 'moon', 'fixed_by': 'a.b'}]})],
                   'iface.x: precondition {"fixed_by": "a.b", "phase": "moon"} has no text in objgen.py')

    def test_quotes_and_backslashes_in_catalog_text_still_compile(self):
        cat = catalog(BASE, codes={'not_found': {'meaning': 'say "x"', 'hint': 'ends in a quote"', 'retryable': False}})
        cat['methods'][0]['summary'] = 'A \\ backslash and """ three quotes"'
        compile(objgen.render(cat), '_objects.py', 'exec')


class Pending(unittest.TestCase):
    def test_a_pending_op_is_not_generated(self):
        pending = {'pending': [{'requires': {'op': 'monitor.sample'}, 'until': 'x'},
                               {'requires': {'monitor_flag': 'FCSFAIL'}, 'until': 'y'}]}
        t = objgen.render(catalog(BASE), pending)
        self.assertNotIn("'monitor.sample'", t)
        self.assertNotIn('def sample(', t)
        self.assertIn("    'iface.info': ('Interface', None, 'info'),", t)
        self.assertIn("'monitor.sample'", objgen.render(catalog(BASE)))


class Preconditions(unittest.TestCase):
    def test_both_kinds_read_in_the_docstring(self):
        ex = copy.deepcopy(BASE)
        for x in ex:
            if x['name'] == 'iface.set_channel':
                x['x-preconditions'].append({'up_ifaces': 'monitors_only', 'fixed_by': 'link.set_state'})
        t = objgen.render(catalog(ex))
        self.assertIn('Needs at least one interface of the adapter up and every up one a monitor, else WrongState '
                      'with nothing sent (fix it with link.set_state).', t)

    def test_link_up_reads_in_the_docstring(self):
        ex = copy.deepcopy(BASE)
        for x in ex:
            if x['name'] == 'iface.set_channel':
                x['x-preconditions'].append({'link': 'up', 'fixed_by': 'link.set_state'})
        t = objgen.render(catalog(ex))
        self.assertIn('Needs the interface itself up, else WrongState with nothing sent (fix it with '
                      'link.set_state).', t)


class Render(unittest.TestCase):
    def setUp(self):
        self.text = objgen.render(catalog(BASE))
        compile(self.text, '_objects.py', 'exec')

    def test_deterministic(self):
        self.assertEqual(self.text, objgen.render(catalog(copy.deepcopy(BASE))))

    def test_header_and_license(self):
        lines = self.text.splitlines()
        self.assertEqual(lines[0], '# SPDX-License-Identifier: MIT')
        self.assertEqual(lines[1], '# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors')
        self.assertIn('objgen.py --write', lines[2])

    def test_signatures(self):
        t = self.text
        tm = 'timeout_ms: int | None = None'
        self.assertIn("    def set_channel(self, freq: int, *, width: Literal[20, 40, 80] = 20, "
                      "center_freq1: int | None = None, dry_run: bool = False, %s) -> Reply:" % tm, t)
        self.assertIn("    def set_type(self, iftype: Literal['station', 'monitor'], *, dry_run: bool = False, "
                      "allow: str | list[str] | tuple[str, ...] = (), %s) -> Reply:" % tm, t)
        self.assertIn("    def info(self, *, %s) -> Reply:" % tm, t)
        self.assertIn("    def del_(self, *, dry_run: bool = False, allow: str | list[str] | tuple[str, ...] = (), "
                      "%s) -> Reply:" % tm, t)
        self.assertIn("    def add_monitor(self, name: str, *, flags: list[Literal['fcsfail']] | "
                      "tuple[Literal['fcsfail'], ...] = (), dry_run: bool = False, %s) -> Reply:" % tm, t)
        self.assertIn("    def set(self, name: str, value: int | str, *, dry_run: bool = False, %s) -> Reply:" % tm, t)
        # the client mirror takes the subject explicitly
        self.assertIn("    def set_channel(self, ifname: str, freq: int, *, width: Literal[20, 40, 80] = 20, ", t)
        self.assertIn("    def list(self, *, adapter: str | None = None, %s) -> Reply:" % tm, t)

    def test_every_method_goes_through_run_with_its_op(self):
        t = self.text
        self.assertIn("return self._run('iface.set_channel', {'ifname': self._subject, 'freq': freq, "
                      "'width': width, 'center_freq1': center_freq1}, dry_run=dry_run, timeout_ms=timeout_ms)", t)
        self.assertIn("return self._run('iface.set_type', {'ifname': ifname, 'iftype': iftype}, dry_run=dry_run, "
                      "allow=allow, timeout_ms=timeout_ms)", t)
        self.assertIn("return self._run('driver.identity', {}, timeout_ms=timeout_ms)", t)

    def test_classes(self):
        t = self.text
        for cls in ('class Client(ClientBase):', 'class Interface(InterfaceBase):', 'class Adapter(AdapterBase):',
                    'class Monitor(MonitorBase):', 'class InterfaceCounters(Namespace):',
                    'class AdapterIface(Namespace):', 'class ClientIface(Namespace):'):
            self.assertIn(cls, t)
        self.assertIn("        self.monitor = Monitor(self._subject, client=self._client)", t)
        self.assertIn("        self.counters = InterfaceCounters(self._client, self._subject)", t)
        self.assertIn("        self.iface = ClientIface(self, None)", t)

    def test_error_classes_from_both_code_shapes(self):
        t = self.text
        self.assertIn("class NotFound(Rtl8814auError):\n    \"\"\"it does not exist.\"\"\"\n\n    code = 'not_found'", t)
        self.assertIn("class WrongState(Rtl8814auError):\n    \"\"\"the live state is wrong. Hint: fix it first\"\"\"", t)
        self.assertIn("ERRORS = {'not_found': NotFound, 'wrong_state': WrongState}", t)

    def test_bindings_table(self):
        self.assertIn("    'iface.del': ('Interface', None, 'del_'),", self.text)
        self.assertIn("    'counters.read': ('Interface', 'counters', 'read'),", self.text)
        self.assertIn("    'driver.identity': (None, None, 'identity'),", self.text)

    def test_docstring(self):
        t = self.text
        self.assertIn('        """Do iface.set_channel.\n', t)
        self.assertIn('        Op iface.set_channel. Safety: reversible. Privilege: CAP_NET_ADMIN. Idempotent: yes.', t)
        self.assertIn('Needs a monitor interface now, else WrongState with nothing sent (fix it with iface.set_type).', t)
        self.assertIn('            center_freq1: Needed at 40. Freq: MHz, integer 2300..7200.', t)
        self.assertIn('            dry_run: return the requests it would send (Reply.would_send) and send none.', t)
        self.assertIn("            allow: 'disruptive', or the op refuses with InvalidArgument and sends nothing", t)
        self.assertIn("            timeout_ms: stop the op once it has run this long (None: the client's timeout_ms).", t)
        self.assertIn('            NotFound: it does not exist', t)

    def test_raises_adds_what_the_call_path_raises(self):
        codes = {'not_found': 'it does not exist', 'invalid_argument': 'bad argument', 'timeout': 'too slow',
                 'permission': 'no capability', 'drift': 'other major'}
        t = objgen.render(catalog(BASE, codes))
        info = t[t.index('    def info(self, *'):]
        info = info[:info.index('return self._run')]
        self.assertIn('            NotFound: it does not exist\n            InvalidArgument: bad argument (any op of this '
                      'kind)\n            Timeout: too slow (any op of this kind)\n', info)
        self.assertNotIn('Permission', info)
        st = t[t.index('    def set_type(self, iftype'):]
        st = st[:st.index('return self._run')]
        for c in ('Permission: no capability (any op of this kind)', 'Drift: other major (any op of this kind)'):
            self.assertIn(c, st)

    def test_schema_text_of_a_one_sided_range(self):
        self.assertEqual(objgen.schema_text({'type': 'integer', 'minimum': 1}, {}), 'integer >= 1.')
        self.assertEqual(objgen.schema_text({'type': 'integer', 'maximum': 9}, {}), 'integer <= 9.')

    def test_schema_text_says_who_decides_the_values(self):
        self.assertEqual(objgen.schema_text({'type': 'integer', 'x-live': 'from the adapter'}, {}),
                         'integer; valid values: from the adapter.')
        self.assertEqual(objgen.schema_text({'type': 'integer', 'minimum': 1, 'maximum': 9, 'x-policy': 'one call'}, {}),
                         'integer; set by the SDK (one call): 1..9.')
        self.assertEqual(objgen.schema_text({'enum': ['a', 'b'], 'x-uapi-enum': 'nl80211_x'}, {}),
                         "one of nl80211_x's names: a, b.")

    def test_examples_in_docstrings(self):
        ex = copy.deepcopy(BASE)
        for x in ex:
            if x['name'] == 'iface.set_channel':
                x['examples'] = [
                    {'name': 'channel 36', 'params': [{'name': 'ifname', 'value': 'wlan1'},
                                                      {'name': 'freq', 'value': 5180},
                                                      {'name': 'width', 'value': 80}],
                     'result': {'name': 'channel', 'value': {'ifname': 'wlan1', 'freq': 5180}}},
                    {'name': 'on a station', 'params': [{'name': 'ifname', 'value': 'wlan1'},
                                                        {'name': 'freq', 'value': 5180}],
                     'x-error': {'code': 'wrong_state', 'hint': 'make it a monitor'}}]
            if x['name'] == 'iface.list':
                x['examples'] = [{'name': 'all', 'params': [], 'result': {'name': 'r', 'value': {'a': 1}}}]
        t = objgen.render(catalog(ex))
        self.assertIn("            channel 36: Interface('wlan1').set_channel(5180, width=80)\n"
                      "                -> {'ifname': 'wlan1', 'freq': 5180}\n", t)
        self.assertIn("            on a station: Interface('wlan1').set_channel(5180)\n"
                      "                -> raises WrongState (hint: make it a monitor)\n", t)
        self.assertIn("            all: rtl8814au.client().iface.list()\n                -> {'a': 1}\n", t)
        bad = copy.deepcopy(ex)
        for x in bad:
            if x['name'] == 'iface.set_channel':
                del x['examples'][0]['params'][1]
        with self.assertRaises(objgen.ObjGenError) as cm:
            objgen.render(catalog(bad))
        self.assertIn("iface.set_channel: example 'channel 36' lacks the required param 'freq'", str(cm.exception))


class RealCatalog(unittest.TestCase):
    def test_the_repository_catalog_renders_and_binds_every_method(self):
        root = os.path.normpath(os.path.join(HERE, '..', '..'))
        with open(os.path.join(root, 'api', 'openrpc.json'), encoding='utf-8') as f:
            cat = json.load(f)
        with open(os.path.join(root, 'api', 'pending.json'), encoding='utf-8') as f:
            pending = json.load(f)
        compile(objgen.render(cat, pending), '_objects.py', 'exec')
        compile(objgen.render(cat), '_objects.py', 'exec')
        self.assertEqual(sorted(b['op'] for b in objgen.binding(cat)), sorted(x['name'] for x in cat['methods']))


if __name__ == '__main__':
    unittest.main()
