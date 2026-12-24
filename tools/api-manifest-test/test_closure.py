# SPDX-License-Identifier: GPL-2.0
"""closure.py, rule C3: the catalog and the nl80211 map name only what the facts and the uAPI names have."""
import copy
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import closure  # noqa: E402

NAMES = {
    'nl80211_commands': [['NL80211_CMD_UNSPEC', 0], ['NL80211_CMD_GET_WIPHY', 1], ['NL80211_CMD_SET_INTERFACE', 6],
                         ['NL80211_CMD_NEW_INTERFACE', 7]],
    'nl80211_attrs': [['NL80211_ATTR_UNSPEC', 0], ['NL80211_ATTR_WIPHY', 1], ['NL80211_ATTR_IFINDEX', 3],
                      ['NL80211_ATTR_IFTYPE', 5], ['NL80211_ATTR_MNTR_FLAGS', 23]],
    'nl80211_iftype': [['NL80211_IFTYPE_UNSPECIFIED', 0], ['NL80211_IFTYPE_STATION', 2], ['NL80211_IFTYPE_MONITOR', 6]],
    'nl80211_mntr_flags': [['__NL80211_MNTR_FLAG_INVALID', 0], ['NL80211_MNTR_FLAG_FCSFAIL', 1]],
}
FACTS = {
    'nl80211': {'ops': [{'member': 'change_virtual_intf'}, {'member': 'add_virtual_intf'}, {'member': 'suspend'}],
                'interface_modes': [{'name': 'NL80211_IFTYPE_STATION', 'op': 'set'}],
                'software_iftypes': [{'name': 'NL80211_IFTYPE_MONITOR', 'op': 'set'}],
                'monitor_flags_read': []},
    'counters': {'counters': [{'name': 'rx_x'}]},
    'params': {'params': [{'name': 'rtw_a'}]},
}
MAP = {
    'advertised_commands': ['NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_SET_INTERFACE'],
    'ops': {'change_virtual_intf': ['NL80211_CMD_SET_INTERFACE'], 'add_virtual_intf': ['NL80211_CMD_NEW_INTERFACE'],
            'suspend': []},
    'sets': {'nl80211_attrs': {'NL80211_ATTR_IFINDEX': 'u32', 'NL80211_ATTR_IFTYPE': 'u32',
                               'NL80211_ATTR_MNTR_FLAGS': 'flags:nl80211_mntr_flags'}},
}


def method(name, **kw):
    m = {'name': name, 'params': [{'name': 'ifname', 'required': True, 'schema': {'type': 'string'}},
                                  {'name': 'flags', 'required': False, 'schema': {'type': 'array'}},
                                  {'name': 'iftype', 'required': False,
                                   'schema': {'enum': ['station', 'monitor'], 'x-uapi-enum': 'nl80211_iftype'}}],
         'x-transport': [{'kind': 'nl80211', 'cmd': 'NL80211_CMD_SET_INTERFACE', 'attrs': ['NL80211_ATTR_IFINDEX']}],
         'errors': [{'code': i + 1, 'message': c} for i, c in enumerate(closure.CODES)],
         'x-privilege': 'CAP_NET_ADMIN', 'x-safety': 'reversible', 'x-idempotent': True,
         'x-requires': [{'cmd': 'NL80211_CMD_SET_INTERFACE'}, {'iftype': 'monitor'}], 'x-since': '1.0',
         'x-conformance': name.replace('.', '_'), 'x-previous': {'type': 'object'}}
    m.update(kw)
    return m


REF = '#/components/schemas/'


def twin(x):
    return {'anyOf': [{'$ref': REF + x}, {'type': 'string', 'pattern': '^unknown:[0-9]+$'}],
            'description': 'what a result reports'}


CAT = {'openrpc': '1.3.2', 'methods': [method('iface.set_type')]}
PENDING = {'pending': []}


class Closure(unittest.TestCase):
    def errs(self, cat=CAT, mp=MAP, facts=FACTS, pending=PENDING, lock='1.0'):
        return closure.check(cat, mp, facts, NAMES, pending, lock)[0]

    def test_clean(self):
        self.assertEqual(self.errs(), [])

    def test_map_row_missing_and_extra(self):
        mp = copy.deepcopy(MAP)
        del mp['ops']['suspend']
        mp['ops']['no_such_member'] = []
        e = self.errs(mp=mp)
        self.assertTrue(any('suspend: no row' in x for x in e), e)
        self.assertTrue(any('no_such_member' in x and 'not a member' in x for x in e), e)

    def test_map_names_must_be_uapi(self):
        mp = copy.deepcopy(MAP)
        mp['ops']['suspend'] = ['NL80211_CMD_NOPE']
        mp['sets']['nl80211_attrs']['NL80211_ATTR_NOPE'] = 'u32'
        mp['sets']['nl80211_attrs']['NL80211_ATTR_IFINDEX'] = 'nested:no_set'
        e = self.errs(mp=mp)
        for want in ('NL80211_CMD_NOPE', 'NL80211_ATTR_NOPE', 'no_set'):
            self.assertTrue(any(want in x for x in e), (want, e))

    def test_requires_must_exist(self):
        cat = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [
            {'cmd': 'NL80211_CMD_GET_WIPHY'}, {'iftype': 'ap'}, {'counter': 'rx_nope'}, {'param': 'rtw_nope'},
            {'monitor_flag': 'FCSFAIL'}]})]}
        e = self.errs(cat=cat)
        for want in ('NL80211_CMD_GET_WIPHY', "iftype 'ap'", 'rx_nope', 'rtw_nope', 'FCSFAIL'):
            self.assertTrue(any(want in x for x in e), (want, e))

    def test_pending_admits_and_is_listed(self):
        cat = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [{'monitor_flag': 'FCSFAIL'}]})]}
        pend = {'pending': [{'requires': {'monitor_flag': 'FCSFAIL'}, 'until': 'x'}]}
        errs, listed = closure.check(cat, MAP, FACTS, NAMES, pend, '1.0')
        self.assertEqual(errs, [])
        self.assertEqual(listed, ['monitor_flag FCSFAIL'])

    def test_pending_goes_stale(self):
        facts = copy.deepcopy(FACTS)
        facts['nl80211']['monitor_flags_read'] = ['FCSFAIL']
        pend = {'pending': [{'requires': {'monitor_flag': 'FCSFAIL'}, 'until': 'x'}]}
        e = self.errs(facts=facts, pending=pend)
        self.assertTrue(any('stale' in x for x in e), e)

    def test_param_forms(self):
        ok = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [
            {'iftype': '$param:iftype'}, {'monitor_flag': 'FCSFAIL', 'when': {'param': 'flags', 'contains': 'fcsfail'}}]})]}
        pend = {'pending': [{'requires': {'monitor_flag': 'FCSFAIL'}, 'until': 'x'}]}
        self.assertEqual(closure.check(ok, MAP, FACTS, NAMES, pend, '1.0')[0], [])
        bad = copy.deepcopy(ok)
        bad['methods'][0]['x-requires'][0]['iftype'] = '$param:kind'
        bad['methods'][0]['x-requires'][1]['when']['param'] = 'nope'
        e = closure.check(bad, MAP, FACTS, NAMES, pend, '1.0')[0]
        self.assertTrue(any('$param:kind: no such param' in x for x in e), e)
        self.assertTrue(any("'nope'" in x for x in e), e)

    def test_when_iface_role(self):
        pend = {'pending': [{'requires': {'monitor_flag': 'FCSFAIL'}, 'until': 'x'}]}
        ok = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [
            {'monitor_flag': 'FCSFAIL', 'when': {'iface_role': 'vif'}}]})]}
        self.assertEqual(closure.check(ok, MAP, FACTS, NAMES, pend, '1.0')[0], [])
        for bad in ({'iface_role': 'primary'}, {'iface_role': 'vif', 'param': 'flags'}):
            cat = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [
                {'monitor_flag': 'FCSFAIL', 'when': bad}]})]}
            e = closure.check(cat, MAP, FACTS, NAMES, pend, '1.0')[0]
            self.assertTrue(any('iface_role is adapter or vif' in x for x in e), (bad, e))

    def test_advertised_commands_come_from_the_vendored_kernel(self):
        src = {'file': 'net/wireless/nl80211.c', 'tag': 'v6.12', 'sha256': '0' * 64}
        names = {'file': 'include/uapi/linux/nl80211.h', 'tag': 'v6.12', 'sha256': '1' * 64}
        self.assertEqual(closure.advertised_source(dict(MAP, advertised_source=src), names), [])
        e = closure.advertised_source(MAP, names)
        self.assertTrue(any('no advertised_source' in x for x in e), e)
        for bad in (dict(src, file='nl80211.c'), dict(src, sha256='abc'), dict(src, extra=1)):
            e = closure.advertised_source(dict(MAP, advertised_source=bad), names)
            self.assertTrue(any('no advertised_source' in x for x in e), (bad, e))
        e = closure.advertised_source(dict(MAP, advertised_source=dict(src, tag='v6.1')), names)
        self.assertTrue(any('read both from one kernel' in x for x in e), e)

    def test_when_param_needs_contains(self):
        # Live.evaluate applies a param `when` only through its contains: without one the requirement is never
        # judged, so C3 refuses it (as it refuses any other key beside param)
        pend = {'pending': [{'requires': {'monitor_flag': 'FCSFAIL'}, 'until': 'x'}]}
        ok = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [
            {'monitor_flag': 'FCSFAIL', 'when': {'param': 'flags', 'contains': 'fcsfail'}}]})]}
        self.assertEqual(closure.check(ok, MAP, FACTS, NAMES, pend, '1.0')[0], [])
        for bad in ({'param': 'flags'}, {'param': 'flags', 'equals': 'fcsfail'},
                    {'param': 'flags', 'contains': 'fcsfail', 'iface_role': 'vif'}):
            cat = {'openrpc': '1.3.2', 'methods': [method('a.b', **{'x-requires': [
                {'monitor_flag': 'FCSFAIL', 'when': bad}]})]}
            e = closure.check(cat, MAP, FACTS, NAMES, pend, '1.0')[0]
            self.assertTrue(any('when' in x and 'contains' in x for x in e), (bad, e))

    def test_an_op_on_the_module_requires_only_what_the_module_has(self):
        # an op without ifname or adapter (on_module) is judged with no wiphy: only api and param requirements
        # can be decided there; a cmd, iftype, monitor_flag or counter needs an adapter
        params = [{'name': 'name', 'required': True, 'schema': {'type': 'string'}}]
        for req, good in (({'api': '>=1.0'}, True), ({'param': '$param:name'}, True),
                          ({'cmd': 'NL80211_CMD_SET_INTERFACE'}, False), ({'iftype': 'monitor'}, False)):
            m = method('a.b', params=params, **{'x-requires': [req]})
            e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
            hit = [x for x in e if 'acts on no interface or adapter' in x]
            self.assertEqual(bool(hit), not good, (req, e))

    def test_x_fields_transport_and_since(self):
        m = method('a.b', **{'x-since': '1.1'})
        del m['x-safety']
        m['x-transport'][0]['attrs'] = ['NL80211_ATTR_WIPHY']
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
        for want in ('x-safety', 'NL80211_ATTR_WIPHY', 'x-since 1.1'):
            self.assertTrue(any(want in x for x in e), (want, e))

    def test_a_param_named_like_a_call_option(self):
        for name in ('allow', 'dry_run', 'timeout_ms', 'strict'):
            m = method('a.b')
            m['params'].append({'name': name, 'required': False, 'schema': {'type': 'integer'}})
            e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
            self.assertTrue(any('param %s is a call option' % name in x for x in e), (name, e))

    def test_a_file_effect_needs_a_path_param(self):
        m = method('a.b')
        m['x-effects'] = ['file']
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
        self.assertTrue(any('x-effects file needs a path param' in x for x in e), e)
        m['params'].append({'name': 'path', 'required': True, 'schema': {'type': 'string'}})
        self.assertEqual(self.errs(cat={'openrpc': '1.3.2', 'methods': [m]}), [])

    def test_a_write_op_declares_its_previous(self):
        m = method('a.b')
        del m['x-previous']
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
        self.assertTrue(any('a write op needs x-previous' in x for x in e), e)
        r = method('a.c', **{'x-safety': 'read'})
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [r]})
        self.assertTrue(any('x-previous on a read op' in x for x in e), e)

    def test_a_cmd_requirement_must_be_advertised(self):
        # SUPPORTED_COMMANDS is the kernel's frozen list; a command outside it can never be proven at run time
        mp = dict(MAP, advertised_commands=['NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_SET_INTERFACE'])
        ok = closure.check(CAT, mp, FACTS, NAMES, PENDING, '1.0')[0]
        self.assertEqual(ok, [])
        mp = dict(MAP, advertised_commands=['NL80211_CMD_NEW_INTERFACE'])
        e = closure.check(CAT, mp, FACTS, NAMES, PENDING, '1.0')[0]
        self.assertTrue(any('NL80211_CMD_SET_INTERFACE is not advertised' in x for x in e), e)
        mp = dict(MAP, advertised_commands=['NL80211_CMD_NOPE'])
        e = closure.check(CAT, mp, FACTS, NAMES, PENDING, '1.0')[0]
        self.assertTrue(any('advertised_commands names NL80211_CMD_NOPE' in x for x in e), e)

    def test_declared_errors_cover_what_the_call_path_returns(self):
        m = method('a.b', errors=[{'code': 1, 'message': 'not_found'}])
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
        miss = [x for x in e if 'does not declare' in x]
        self.assertTrue(miss, e)
        for code in ('invalid_argument', 'timeout', 'permission', 'drift', 'not_our_driver', 'unavailable',
                     'kernel', 'no_device'):
            self.assertTrue(any(code in x for x in miss), (code, miss))

    def test_no_hand_bound_on_a_param(self):
        # a param's minimum, maximum or enum is a copy of a hardware or regulatory fact unless it is SDK policy
        # (x-policy) or a uAPI enum (x-uapi-enum, equal to the vendored names)
        for sch in ({'type': 'integer', 'minimum': 2300}, {'type': 'integer', 'maximum': 7200}, {'enum': [20, 40]}):
            m = method('a.b')
            m['params'].append({'name': 'freq', 'required': False, 'schema': sch})
            e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
            self.assertTrue(any('param freq bounds its values by hand' in x for x in e), (sch, e))
        m = method('a.b')
        m['params'].append({'name': 'n', 'required': False,
                            'schema': {'type': 'integer', 'minimum': 1, 'x-policy': 'an SDK limit'}})
        self.assertEqual(self.errs(cat={'openrpc': '1.3.2', 'methods': [m]}), [])

    def test_a_uapi_enum_equals_the_vendored_names(self):
        cat = {'openrpc': '1.3.2', 'methods': [method('a.b')], 'components': {'schemas': {
            'Iftype': {'enum': ['unspecified', 'station', 'monitor'], 'x-uapi-enum': 'nl80211_iftype'},
            'IftypeResult': twin('Iftype')}}}
        self.assertEqual(self.errs(cat=cat), [])
        cat['components']['schemas']['Iftype']['enum'] = ['station', 'monitor']
        e = self.errs(cat=cat)
        self.assertTrue(any('Iftype is not the vendored nl80211_iftype' in x for x in e), e)

    def uapi_cat(self, result, params=None, previous=None, twin_schema=None):
        m = method('a.b', result={'name': 'r', 'schema': result})
        if params is not None:
            m['params'] = params
        if previous is not None:
            m['x-previous'] = previous
        schemas = {'Iftype': {'enum': ['unspecified', 'station', 'monitor'], 'x-uapi-enum': 'nl80211_iftype'},
                   'View': {'type': 'object', 'properties': {'iftype': {'$ref': REF + 'Iftype'}}},
                   'ViewResult': {'type': 'object', 'properties': {'iftype': {'$ref': REF + 'IftypeResult'}}}}
        if twin_schema is not False:
            schemas['IftypeResult'] = twin_schema or twin('Iftype')
        return {'openrpc': '1.3.2', 'methods': [m], 'components': {'schemas': schemas}}

    def test_a_uapi_enum_has_its_result_twin(self):
        ok = {'$ref': REF + 'ViewResult'}
        self.assertEqual(self.errs(cat=self.uapi_cat(ok)), [])
        e = self.errs(cat=self.uapi_cat(ok, twin_schema=False))
        self.assertTrue(any('Iftype has no result twin IftypeResult' in x for x in e), e)
        bad = twin('Iftype')
        bad['anyOf'][1]['pattern'] = '^unknown:.*$'
        e = self.errs(cat=self.uapi_cat(ok, twin_schema=bad))
        self.assertTrue(any('IftypeResult is not the result twin of Iftype' in x for x in e), e)
        e = self.errs(cat=self.uapi_cat(ok, twin_schema={'anyOf': [{'$ref': REF + 'Iftype'}]}))
        self.assertTrue(any('IftypeResult is not the result twin of Iftype' in x for x in e), e)

    def test_a_result_reads_a_uapi_enum_through_its_twin(self):
        for res in ({'$ref': REF + 'Iftype'}, {'$ref': REF + 'View'},
                    {'type': 'array', 'items': {'$ref': REF + 'Iftype'}},
                    {'enum': ['station'], 'x-uapi-enum': 'nl80211_iftype'}):
            e = self.errs(cat=self.uapi_cat(res))
            self.assertTrue(any('a.b: the result reads the uAPI enum' in x and 'IftypeResult' in x for x in e),
                            (res, e))
        e = self.errs(cat=self.uapi_cat({'$ref': REF + 'ViewResult'},
                                        previous={'type': 'object', 'properties': {'t': {'$ref': REF + 'Iftype'}}}))
        self.assertTrue(any('a.b: x-previous reads the uAPI enum' in x for x in e), e)

    def test_a_param_never_takes_a_result_twin(self):
        params = [{'name': 'iftype', 'required': False, 'schema': {'$ref': REF + 'IftypeResult'}}]
        e = self.errs(cat=self.uapi_cat({'$ref': REF + 'ViewResult'}, params=params))
        self.assertTrue(any('a.b: param iftype takes IftypeResult' in x for x in e), e)
        params = [{'name': 'v', 'required': False, 'schema': {'$ref': REF + 'ViewResult'}}]
        e = self.errs(cat=self.uapi_cat({'$ref': REF + 'ViewResult'}, params=params))
        self.assertTrue(any('a.b: param v takes IftypeResult' in x for x in e), e)

    def test_gauge_names_are_counters_of_the_facts_or_pending(self):
        cat = {'openrpc': '1.3.2', 'methods': [method('a.b')], 'x-gauges': {'fcsfail_if': 'rx_x'}}
        self.assertEqual(self.errs(cat=cat), [])
        cat['x-gauges']['fcsfail_vif'] = 'mon_fcsfail_vif'
        e = self.errs(cat=cat)
        self.assertTrue(any('x-gauges fcsfail_vif names counter mon_fcsfail_vif' in x for x in e), e)
        pend = {'pending': [{'requires': {'counter': 'mon_fcsfail_vif'}, 'until': 'the driver reports the fcsfail gauges'}]}
        self.assertEqual(closure.check(cat, MAP, FACTS, NAMES, pend, '1.0')[0], [])

    def regplan_cat(self, **edit):
        rp = {'chplan': {'counter': 'rx_x'}, 'country': {'counter': 'reg_country'},
              'user_hint': {'param': 'rtw_regd_user_hint'}}
        rp.update(edit)
        m = method('a.b', **{'x-transport': [{'kind': 'sysfs', 'paths': ['/sys/module/MODULE/parameters/rtw_regd_user_hint']}]})
        return {'openrpc': '1.3.2', 'methods': [m], 'x-regplan': rp}

    REGPLAN_PEND = {'pending': [{'requires': {'counter': 'reg_country'}, 'until': 'x'},
                                {'requires': {'param': 'rtw_regd_user_hint'}, 'until': 'x'}]}

    def test_regplan_names_facts_or_pending_entries_which_it_uses(self):
        self.assertEqual(self.errs(cat=self.regplan_cat(), pending=self.REGPLAN_PEND), [])
        e = self.errs(cat=self.regplan_cat())
        self.assertTrue(any('x-regplan country names counter reg_country, which is not in the facts' in x for x in e), e)
        self.assertTrue(any('x-regplan user_hint names param rtw_regd_user_hint, which is not in the facts' in x
                            for x in e), e)

    def test_regplan_pending_entry_goes_stale_with_the_facts(self):
        facts = copy.deepcopy(FACTS)
        facts['counters']['counters'].append({'name': 'reg_country'})
        e = self.errs(cat=self.regplan_cat(), facts=facts, pending=self.REGPLAN_PEND)
        self.assertTrue(any('counter reg_country is stale' in x for x in e), e)

    def test_regplan_role_of_the_wrong_kind(self):
        e = self.errs(cat=self.regplan_cat(user_hint={'counter': 'rtw_regd_user_hint'}), pending=self.REGPLAN_PEND)
        self.assertTrue(any('x-regplan user_hint names a counter; the role is a param' in x for x in e), e)

    def test_regplan_names_every_role_and_no_other(self):
        cat = self.regplan_cat()
        del cat['x-regplan']['chplan']
        e = self.errs(cat=cat, pending=self.REGPLAN_PEND)
        self.assertTrue(any('x-regplan names the roles chplan, country, user_hint, nothing else' in x for x in e), e)
        e = self.errs(cat=self.regplan_cat(extra={'counter': 'rx_x'}), pending=self.REGPLAN_PEND)
        self.assertTrue(any('x-regplan names the roles' in x for x in e), e)
        e = self.errs(cat=self.regplan_cat(chplan={'counter': 'rx_x', 'param': 'y'}), pending=self.REGPLAN_PEND)
        self.assertTrue(any('x-regplan chplan is one {"counter": NAME}' in x for x in e), e)

    def test_regplan_user_hint_is_a_sysfs_path_an_op_reads(self):
        cat = self.regplan_cat()
        cat['methods'][0]['x-transport'] = [{'kind': 'sysfs', 'paths': ['/sys/module/MODULE/parameters/rtw_other']}]
        e = self.errs(cat=cat, pending=self.REGPLAN_PEND)
        self.assertTrue(any('x-regplan user_hint rtw_regd_user_hint is no sysfs parameter path' in x for x in e), e)

    def test_a_root_op_declares_permission(self):
        m = method('a.b', **{'x-privilege': 'root'})
        m['errors'] = [e for e in m['errors'] if e['message'] != 'permission']
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [m]})
        self.assertTrue(any('does not declare permission' in x for x in e), e)

    def test_duplicate_method(self):
        e = self.errs(cat={'openrpc': '1.3.2', 'methods': [method('a.b'), method('a.b')]})
        self.assertTrue(any('twice' in x for x in e), e)


class CipherNames(unittest.TestCase):
    """The map names the suite selector of every cipher the driver offers."""

    def facts(self, names):
        f = copy.deepcopy(FACTS)
        f['nl80211']['ciphers'] = [{'name': n} for n in names]
        return f

    def test_every_offered_cipher_has_a_selector(self):
        mp = dict(MAP, ciphers={'WLAN_CIPHER_SUITE_CCMP': '00-0f-ac:4'})
        self.assertEqual(closure.check(CAT, mp, self.facts(['WLAN_CIPHER_SUITE_CCMP']), NAMES, {}, '1.0')[0], [])
        e = closure.check(CAT, mp, self.facts(['WLAN_CIPHER_SUITE_CCMP', 'WLAN_CIPHER_SUITE_GCMP']), NAMES, {}, '1.0')[0]
        self.assertTrue(any('WLAN_CIPHER_SUITE_GCMP' in x and 'selector' in x for x in e), e)

    def test_a_selector_the_driver_defines_is_the_maps(self):
        # the driver's own #define of a suite (WLAN_CIPHER_SUITE_SMS4) is the source the map row must equal
        f = copy.deepcopy(FACTS)
        f['nl80211']['ciphers'] = [{'name': 'WLAN_CIPHER_SUITE_SMS4', 'selector': '00-14-72:1'}]
        mp = dict(MAP, ciphers={'WLAN_CIPHER_SUITE_SMS4': '00-14-72:1'})
        self.assertEqual(closure.check(CAT, mp, f, NAMES, {}, '1.0')[0], [])
        mp = dict(MAP, ciphers={'WLAN_CIPHER_SUITE_SMS4': '00-14-72:2'})
        e = closure.check(CAT, mp, f, NAMES, {}, '1.0')[0]
        self.assertTrue(any('WLAN_CIPHER_SUITE_SMS4' in x and '00-14-72:1' in x for x in e), e)


class Preconditions(unittest.TestCase):
    """x-preconditions name an interface type the driver sets and an op that takes that type."""

    def cat(self, pre):
        setter = method('iface.set_type')
        target = method('iface.set_channel', params=[{'name': 'ifname', 'required': True, 'schema': {'type': 'string'}}])
        target['x-preconditions'] = pre
        return {'openrpc': '1.3.2', 'methods': [setter, target]}

    def errs(self, pre):
        return closure.check(self.cat(pre), MAP, FACTS, NAMES, {}, '1.0')[0]

    def test_good(self):
        self.assertEqual(self.errs([{'iface_type': 'station', 'fixed_by': 'iface.set_type'}]), [])

    def test_a_type_the_driver_does_not_set(self):
        e = self.errs([{'iface_type': 'ap', 'fixed_by': 'iface.set_type'}])
        self.assertTrue(any('iface_type ap' in x for x in e), e)

    def test_a_fix_that_is_not_a_method(self):
        e = self.errs([{'iface_type': 'station', 'fixed_by': 'iface.set_mode'}])
        self.assertTrue(any('fixed_by iface.set_mode' in x for x in e), e)

    def test_a_precondition_needs_an_ifname_param(self):
        cat = self.cat([{'iface_type': 'station', 'fixed_by': 'iface.set_type'}])
        cat['methods'][1]['params'] = []
        e = closure.check(cat, MAP, FACTS, NAMES, {}, '1.0')[0]
        self.assertTrue(any('x-preconditions need an ifname parameter' in x for x in e), e)

    def test_up_ifaces_is_fixed_by_link_set_state(self):
        cat = self.cat([{'up_ifaces': 'monitors_only', 'fixed_by': 'link.set_state'}])
        cat['methods'].append(method('link.set_state'))
        self.assertEqual(closure.check(cat, MAP, FACTS, NAMES, {}, '1.0')[0], [])
        e = self.errs([{'up_ifaces': 'monitors_only', 'fixed_by': 'iface.set_type'}])
        self.assertTrue(any('up_ifaces is fixed_by link.set_state' in x for x in e), e)
        e = self.errs([{'up_ifaces': 'monitors_only', 'iface_type': 'station', 'fixed_by': 'iface.set_type'}])
        self.assertTrue(any('exactly one of iface_type, up_ifaces, link' in x for x in e), e)

    def test_up_ifaces_names_the_one_value_the_call_path_checks(self):
        cat = self.cat([{'up_ifaces': 'all', 'fixed_by': 'link.set_state'}])
        cat['methods'].append(method('link.set_state'))
        e = closure.check(cat, MAP, FACTS, NAMES, {}, '1.0')[0]
        self.assertTrue(any('up_ifaces all: the call path checks monitors_only only' in x for x in e), e)

    def test_link_up_is_fixed_by_link_set_state(self):
        cat = self.cat([{'link': 'up', 'fixed_by': 'link.set_state'}])
        cat['methods'].append(method('link.set_state'))
        self.assertEqual(closure.check(cat, MAP, FACTS, NAMES, {}, '1.0')[0], [])
        e = self.errs([{'link': 'up', 'fixed_by': 'iface.set_type'}])
        self.assertTrue(any('link up is fixed_by link.set_state' in x for x in e), e)
        cat = self.cat([{'link': 'down', 'fixed_by': 'link.set_state'}])
        cat['methods'].append(method('link.set_state'))
        e = closure.check(cat, MAP, FACTS, NAMES, {}, '1.0')[0]
        self.assertTrue(any('link down: the call path checks up only' in x for x in e), e)

    def test_a_fix_that_cannot_set_the_type(self):
        e = self.errs([{'iface_type': 'station', 'fixed_by': 'iface.set_channel'}])
        self.assertTrue(any('cannot set iftype station' in x for x in e), e)


class ParamsAnyOf(unittest.TestCase):
    """x-params-any-of: groups of optional params of the method, at least one of each group given per call."""

    def errs(self, groups):
        m = method('monitor.capture')
        m['x-params-any-of'] = groups
        return closure.check({'openrpc': '1.3.2', 'methods': [m]}, MAP, FACTS, NAMES, {}, '1.0')[0]

    def test_good(self):
        self.assertEqual(self.errs([['flags', 'iftype']]), [])

    def test_a_param_the_method_does_not_have(self):
        e = self.errs([['flags', 'max_bytes']])
        self.assertTrue(any('x-params-any-of names max_bytes, which the method does not have' in x for x in e), e)

    def test_a_required_param_makes_the_group_empty(self):
        e = self.errs([['ifname', 'flags']])
        self.assertTrue(any('x-params-any-of names ifname, which is required anyway' in x for x in e), e)

    def test_a_param_with_a_default(self):
        m = method('monitor.capture')
        m['params'][1]['schema']['default'] = []
        m['x-params-any-of'] = [['flags', 'iftype']]
        e = closure.check({'openrpc': '1.3.2', 'methods': [m]}, MAP, FACTS, NAMES, {}, '1.0')[0]
        self.assertTrue(any('x-params-any-of names flags, which has a default' in x for x in e), e)

    def test_a_group_of_one(self):
        e = self.errs([['flags']])
        self.assertTrue(any('x-params-any-of group [flags] needs two or more params' in x for x in e), e)


RADIOTAP = {'rx': {'fields': [
    {'field': 'flags', 'word': 'common'}, {'field': 'channel', 'word': 'common'}, {'field': 'rate', 'word': 'common'},
    {'field': 'ext', 'word': 'common'}, {'field': 'namespace', 'word': 'common'},
    {'field': 'vendor_namespace', 'word': 'common', 'when': 'vendor'},
    {'field': 'dbm_antsignal', 'word': 'per_chain'}]}}
RTAP_CAT = {'x-rtap': {'it_len': 'header', 'flags': 'flags', 'fcs_ok': 'flags', 'freq': 'channel',
                       'rate_kbps': 'rate', 'chains': 'per_chain', 'vendor': 'vendor_namespace',
                       'quality': 'vendor_namespace'},
            'components': {'schemas': {'Rtap': {'properties': {k: {} for k in
                                                               ('it_len', 'flags', 'fcs_ok', 'freq', 'rate_kbps',
                                                                'chains', 'vendor', 'quality')}}}}}


class RtapFields(unittest.TestCase):
    """x-rtap maps every Rtap key to the radiotap field it is read from; both sides closed."""

    def errs(self, cat=None, rt=None):
        return closure.check_rtap(cat or RTAP_CAT, rt or RADIOTAP)

    def test_good(self):
        self.assertEqual(self.errs(), [])

    def test_a_key_without_a_field(self):
        cat = copy.deepcopy(RTAP_CAT)
        cat['components']['schemas']['Rtap']['properties']['ampdu_ref'] = {}
        self.assertTrue(any('ampdu_ref' in e for e in self.errs(cat)), self.errs(cat))

    def test_a_mapping_without_a_key(self):
        cat = copy.deepcopy(RTAP_CAT)
        cat['x-rtap']['vht'] = 'vht'
        self.assertTrue(any('vht' in e for e in self.errs(cat)))

    def test_a_field_the_driver_does_not_write(self):
        cat = copy.deepcopy(RTAP_CAT)
        cat['x-rtap']['freq'] = 'tsft'
        self.assertTrue(any('tsft' in e for e in self.errs(cat)))

    def test_a_new_driver_field_no_key_reads(self):
        rt = copy.deepcopy(RADIOTAP)
        rt['rx']['fields'].append({'field': 'mcs', 'word': 'common'})
        self.assertTrue(any('mcs' in e for e in self.errs(rt=rt)))

    def test_the_vendor_namespace_is_a_field_some_key_reads(self):
        cat = copy.deepcopy(RTAP_CAT)
        for key in ('vendor', 'quality'):
            del cat['x-rtap'][key]
            del cat['components']['schemas']['Rtap']['properties'][key]
        self.assertTrue(any('writes vendor_namespace and no Rtap key reads it' in e for e in self.errs(cat)),
                        self.errs(cat))

    def test_a_key_that_reads_a_vendor_namespace_the_driver_does_not_write(self):
        rt = copy.deepcopy(RADIOTAP)
        rt['rx']['fields'] = [f for f in rt['rx']['fields'] if f['field'] != 'vendor_namespace']
        self.assertTrue(any("reads 'vendor_namespace', which api/radiotap.json does not write" in e
                            for e in self.errs(rt=rt)), self.errs(rt=rt))

    def test_per_chain_needs_per_chain_words(self):
        rt = copy.deepcopy(RADIOTAP)
        rt['rx']['fields'] = [f for f in rt['rx']['fields'] if f['word'] != 'per_chain']
        self.assertTrue(any('per_chain' in e for e in self.errs(rt=rt)))

    def test_no_x_rtap(self):
        cat = copy.deepcopy(RTAP_CAT)
        del cat['x-rtap']
        self.assertTrue(self.errs(cat))


if __name__ == '__main__':
    unittest.main()
