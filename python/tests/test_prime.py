# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The session prime (prime.py) over the fake transport: who controls each interface, read from the daemons'
control sockets in their default directories (op_ctrl's), and the block the discovery calls render."""
import errno
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import fake  # noqa: E402
from rtl8814au import ops, prime  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402
from rtl8814au.op_ctrl import HOSTAPD_DIR, SUPPLICANT_DIR  # noqa: E402
from rtl8814au.transport import TransportError  # noqa: E402

M = load()
UNKNOWN = ('unknown (no wpa_supplicant or hostapd control socket in their default directories; see the ownership '
           'reference)')


def sockets(w, directory, *names):
    """W whose DIRECTORY holds a control socket per name (the fake's file model lists them)."""
    for n in names:
        w['files'][directory + '/' + n] = ''
    return w


class Unreadable(fake.FakeTransport):
    """The fake whose listdir of DENIED raises what the Linux transport raises on EACCES."""

    def __init__(self, w, denied):
        fake.FakeTransport.__init__(self, w)
        self.denied = denied

    def listdir(self, path):
        if path == self.denied:
            raise TransportError(errno.EACCES, '%s: Permission denied' % path)
        return fake.FakeTransport.listdir(self, path)


def owners(w, transport=None):
    return prime.owners(transport or fake.FakeTransport(w))


# ---- who controls an interface: the daemons' control sockets ----

def test_a_supplicant_socket_names_wpa_supplicant():
    w, _, ifname = fake.with_second_adapter(fake.world())
    assert owners(sockets(w, SUPPLICANT_DIR, ifname))(ifname) == 'wpa_supplicant (control socket)'


def test_a_hostapd_socket_names_hostapd():
    w, _, ifname = fake.with_second_adapter(fake.world())
    assert owners(sockets(w, HOSTAPD_DIR, ifname))(ifname) == 'hostapd (control socket)'


def test_both_sockets_name_both_daemons():
    w, _, ifname = fake.with_second_adapter(fake.world())
    w = sockets(sockets(w, SUPPLICANT_DIR, ifname), HOSTAPD_DIR, ifname)
    assert owners(w)(ifname) == 'wpa_supplicant and hostapd (control sockets)'


def test_no_socket_directory_reads_unknown_and_says_where_it_looked():
    w, _, ifname = fake.with_second_adapter(fake.world())
    t = fake.FakeTransport(w)
    assert t.listdir(SUPPLICANT_DIR) is None and t.listdir(HOSTAPD_DIR) is None
    assert owners(w)(ifname) == UNKNOWN


def test_an_unreadable_supplicant_directory_reads_unknown_and_still_names_hostapd():
    w, _, ifname = fake.with_second_adapter(fake.world())
    denied = 'unknown (/run/wpa_supplicant is not readable by this process)'
    assert owners(w, Unreadable(w, SUPPLICANT_DIR))(ifname) == denied
    w = sockets(w, HOSTAPD_DIR, ifname)
    assert owners(w, Unreadable(w, SUPPLICANT_DIR))(ifname) == 'hostapd (control socket); ' + denied


def test_a_socket_is_matched_by_the_exact_interface_name_never_a_prefix():
    w, _, ifname = fake.with_second_adapter(fake.world())
    assert ifname == 'wlan1'
    assert owners(sockets(w, SUPPLICANT_DIR, 'wlan10'))(ifname) == UNKNOWN


def test_the_probe_reads_each_directory_once_through_the_transport():
    w, _, ifname = fake.with_second_adapter(fake.world())
    t = fake.FakeTransport(w)
    of = prime.owners(t)
    of(ifname), of('wlan0')
    assert [c for c in t.calls if c[1] in (SUPPLICANT_DIR, HOSTAPD_DIR)] == [
        ('sysfs', SUPPLICANT_DIR), ('sysfs', HOSTAPD_DIR)]


# ---- the block ----

def caller(w, transport=None):
    return ops.Caller(M, ops.REGISTRY, transport or fake.FakeTransport(w))


def result(w, op, args=None):
    env = caller(w).call(op, args or {})
    assert env['ok'] is True, env
    return env['result']


def section(lines, head):
    """The indented lines under HEAD."""
    i = lines.index(head)
    out = []
    for line in lines[i + 1:]:
        if not line.startswith('  '):
            break
        out.append(line[2:])
    return out


def test_the_block_renders_every_discovery_answer_in_order():
    w = fake.world()
    text = prime.prime(caller(w))
    lines = text.splitlines()
    ident, doctor = result(w, 'driver.identity'), result(w, 'driver.doctor')
    mod = ident['module']
    assert lines[0] == '# rtl8814au session prime'
    assert lines[1] == 'module: loaded, version %s, srcversion %s, rtw_api %s, match %s' % (
        mod['version'], mod['srcversion'], mod['rtw_api'], ident['match'])
    from rtl8814au import __version__
    assert lines[2] == 'sdk: %s, catalog %s, api %d.%d' % (__version__, M.catalog['info']['version'],
                                                           M.ident['major'], M.ident['minor'])
    assert lines[3] == 'privileges: ' + ', '.join(
        '%s %s' % (k, 'yes' if v else 'no') for k, v in sorted(doctor['capabilities'].items()))
    heads = [line for line in lines if not line.startswith('  ')]
    assert heads[heads.index(lines[3]) + 1:] == ['ops by safety class:', 'adapters:', 'interfaces:', prime.NEXT]
    classes = M.schemas['Safety']['enum']
    listed = result(w, 'ops.list')['ops']
    want = ['%s: %s' % (c, ', '.join(o['name'] for o in listed if o['safety'] == c and o['available']))
            for c in classes if any(o['safety'] == c and o['available'] for o in listed)]
    assert section(lines, 'ops by safety class:') == want      # every op available in the full world
    usb = dict((a['phy'], a['usb']) for a in ident['adapters'])
    adapters = result(w, 'adapter.list')['adapters']
    assert section(lines, 'adapters:') == ['%s wiphy %d usb %s:%s' % (
        a['phy'], a['wiphy'], usb[a['phy']]['id_vendor'], usb[a['phy']]['id_product']) for a in adapters]
    phy = dict((a['wiphy'], a['phy']) for a in adapters)
    assert section(lines, 'interfaces:') == ['%s ifindex %d %s %s %s owner: %s' % (
        i['ifname'], i['ifindex'], phy[i['wiphy']], i['iftype'],
        'up' if result(w, 'iface.info', {'ifname': i['ifname']})['up'] else 'down', UNKNOWN)
        for i in result(w, 'iface.list')['interfaces']]
    assert prime.NEXT == ('next: driver.identity, driver.doctor and ops.list answer in full; read the skill '
                          'reference ownership before any write.')
    assert text.endswith('\n') and len(text.encode('utf-8')) <= prime.MAX_BYTES


def test_the_block_is_the_same_bytes_every_time():
    assert prime.prime(caller(fake.world())) == prime.prime(caller(fake.world()))


def test_the_worst_block_fits_in_1500_tokens_at_4_utf8_bytes_each():
    w, _, _ = fake.with_second_adapter(fake.world(caps=()))
    first = w['ifaces']['wlan0']
    for k in range(20):
        w['ifaces']['wlx%012d' % k] = dict(first, ifindex=1000 + k, mac='02:00:00:00:20:%02x' % k)
    assert all(len('wlx%012d' % k) == 15 for k in range(20))
    text = prime.prime(caller(w))
    assert prime.MAX_BYTES == 1500 * 4
    assert len(text.encode('utf-8')) <= prime.MAX_BYTES, len(text.encode('utf-8'))
    shown = section(text.splitlines(), 'interfaces:')
    total = len(result(w, 'iface.list')['interfaces'])
    assert total >= 20
    assert len(shown) == 17 and shown[-1] == 'and %d more: iface.list lists them' % (total - 16)
    listed = result(w, 'ops.list')['ops']
    reasons = []
    for o in listed:
        if not o['available'] and o['reason'] not in reasons:
            reasons.append(o['reason'])
    unavailable = [x for x in section(text.splitlines(), 'ops by safety class:') if x.startswith('unavailable')]
    assert unavailable == ['unavailable (%s): %s' % (r, ', '.join(o['name'] for o in listed
                                                                  if not o['available'] and o['reason'] == r))
                           for r in reasons]
    assert len(reasons) >= 2


def test_a_block_too_big_for_its_budget_is_cut_to_whole_lines_with_a_marked_line(self):
    """The budget is a run-time property, not an accident of the worst fake world: a host with 120 adapters
    of this driver has more to say than MAX_BYTES, and the session block must still fit the MCP start
    prompt: whole lines kept from the front, then one marked truncated line naming what was dropped."""
    w = fake.world()
    for _ in range(120):
        w, _, _ = fake.with_second_adapter(w)
    text = prime.prime(caller(w))
    assert len(text.encode('utf-8')) <= prime.MAX_BYTES, len(text.encode('utf-8'))
    assert text.endswith('\n')
    lines = text.splitlines()
    assert lines[0] == '# rtl8814au session prime'      # nothing is lost from the front
    assert lines[-1].startswith('truncated: ') and '%d byte budget' % prime.MAX_BYTES in lines[-1], lines[-1]
    assert 'truncated:' not in '\n'.join(lines[:-1])    # the cut is the last line, once
    assert 'ops by safety class:' in lines              # the kept lines are whole rendered lines, in order


def test_a_module_not_loaded_says_so_and_the_rest_still_renders():
    w = fake.world()
    w['files'] = {k: v for k, v in w['files'].items() if not k.startswith(fake.SYS_MODULE)}
    del w['wiphys'][fake.WIPHY]
    w['ifaces'] = {k: v for k, v in w['ifaces'].items() if v['wiphy'] != fake.WIPHY}
    lines = prime.prime(caller(w)).splitlines()
    assert lines[1] == 'module: not loaded'
    assert lines[2].startswith('sdk: ') and 'ops by safety class:' in lines and lines[-1] == prime.NEXT
    assert any(line.startswith('problem: module ') for line in lines)


class Failing(object):
    """A caller whose OP answers an error (a long message), every other call the fake's."""

    def __init__(self, inner, op, message='x' * 100 + ' the rest'):
        self.inner, self.op, self.m, self.t, self.message = inner, op, inner.m, inner.t, message

    def call(self, op, args=None, **kw):
        if op == self.op:
            from rtl8814au.errors import Rtl8814auError
            return ops.error_envelope(self.m, op, Rtl8814auError('timeout', self.message))
        return self.inner.call(op, args, **kw)


def test_a_discovery_call_that_answers_an_error_is_named_in_its_place():
    lines = prime.prime(Failing(caller(fake.world()), 'iface.list')).splitlines()
    assert 'iface.list: error timeout: ' + 'x' * 80 in lines
    assert 'interfaces:' not in lines and lines[-1] == prime.NEXT


def test_an_error_message_of_several_lines_stays_on_its_one_line():
    text = prime.prime(Failing(caller(fake.world()), 'iface.list', 'no answer\nfrom the kernel:\r\n\tgone'))
    assert 'iface.list: error timeout: no answer from the kernel: gone' in text.splitlines()
    assert len(text.splitlines()) == len(prime.prime(Failing(caller(fake.world()), 'iface.list')).splitlines())


# ---- python -m rtl8814au prime ----

def run_cli(argv, c):
    import io
    from rtl8814au import cli
    out = io.StringIO()
    return cli.main(argv, caller=c, stdout=out), out.getvalue()


def test_the_prime_command_prints_the_block_and_exits_0():
    rc, text = run_cli(['prime'], caller(fake.world()))
    assert rc == 0 and text == prime.prime(caller(fake.world()))


def test_the_prime_command_exits_0_when_a_discovery_call_answered_an_error():
    rc, text = run_cli(['prime'], Failing(caller(fake.world()), 'iface.list'))
    assert rc == 0 and 'iface.list: error timeout: ' in text


def test_the_prime_command_takes_no_argument():
    import json
    rc, text = run_cli(['prime', '--all'], caller(fake.world()))
    env = json.loads(text)
    assert rc == 2 and env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert 'prime takes no argument' in env['error']['message']
