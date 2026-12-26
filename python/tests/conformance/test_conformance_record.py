# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The recorder: raw generic netlink framing, and fixtures that leave the machine scrubbed."""
import contextlib
import errno
import inspect
import io
import json
import os
import struct
import tempfile
import unittest

from rtl8814au.conformance import linux, record
from rtl8814au.conformance.check import RealFS
from rtl8814au.manifest import load

M = load()
CMD = dict((n, v) for n, v in M.enums['nl80211_commands'])
ATTR = dict((n, v) for n, v in M.enums['nl80211_attrs'])
IFX = 'wl' 'x001122334455'  # a predictable name that embeds a MAC (built so no source line is one)


def a(name, payload):
    return linux.nla(ATTR[name], payload)


def u32(v):
    return struct.pack('=I', v)


def kmsg(typ, flags, seq, body):
    return linux.NLHDR.pack(linux.NLHDR.size + len(body), typ, flags, seq, 0) + body + b'\0' * (-len(body) % 4)


class Framing(unittest.TestCase):
    def test_pack_is_a_request_with_ack_and_dump(self):
        raw = linux.pack(30, 5, b'', 7, dump=True)
        n, typ, flags, seq, pid = linux.NLHDR.unpack_from(raw)
        self.assertEqual((n, typ, seq, pid), (len(raw), 30, 7, 0))
        self.assertEqual(flags, linux.NLM_F_REQUEST | linux.NLM_F_ACK | linux.NLM_F_DUMP)
        self.assertEqual(raw[16:20], b'\x05\x00\x00\x00')

    def test_parse_replies_and_done_of_its_own_sequence_only(self):
        body = linux.GENLHDR.pack(7, 1, 0) + a('NL80211_ATTR_IFINDEX', u32(3))
        buf = kmsg(30, linux.NLM_F_MULTI, 9, body) + kmsg(30, linux.NLM_F_MULTI, 8, body) \
            + kmsg(linux.NLMSG_DONE, linux.NLM_F_MULTI, 9, struct.pack('=i', 0))
        replies, done, err = linux.parse(buf, 9)
        self.assertEqual(replies, [(7, 1, a('NL80211_ATTR_IFINDEX', u32(3)))])
        self.assertTrue(done)
        self.assertIsNone(err)

    def test_parse_error_with_extack(self):
        orig = linux.NLHDR.pack(20, 30, 5, 9, 0)
        tlv = linux.nla(linux.NLMSGERR_ATTR_MSG, b'No such device\0') + linux.nla(linux.NLMSGERR_ATTR_OFFS, u32(20))
        body = struct.pack('=i', -19) + orig + tlv
        _, done, err = linux.parse(kmsg(linux.NLMSG_ERROR, linux.NLM_F_CAPPED | linux.NLM_F_ACK_TLVS, 9, body), 9)
        self.assertTrue(done)
        self.assertEqual((err.errno, err.extack_msg, err.extack_offset), (19, 'No such device', 20))

    def test_rtnetlink_request_is_one_ifinfomsg_with_ack(self):
        raw = linux.pack_rtnl(linux.RTM_NEWLINK, linux.ifinfomsg(index=7, flags=1, change=1), 3)
        n, typ, flags, seq, pid = linux.NLHDR.unpack_from(raw)
        self.assertEqual((n, typ, flags, seq, pid), (len(raw), 16, linux.NLM_F_REQUEST | linux.NLM_F_ACK, 3, 0))
        self.assertEqual(linux.IFINFOMSG.unpack(raw[16:]), (0, 0, 7, 1, 1))

    def test_ack_is_done_without_error(self):
        body = struct.pack('=i', 0) + linux.NLHDR.pack(20, 30, 5, 9, 0)
        replies, done, err = linux.parse(kmsg(linux.NLMSG_ERROR, linux.NLM_F_CAPPED, 9, body), 9)
        self.assertEqual((replies, done, err), ([], True, None))


class FakeGenl(object):
    """Two wiphys: 0 is ours, 1 another driver's. Real-looking replies with a real MAC, SSID and names."""

    def __init__(self):
        self.sent = []

    def request(self, cmd, attrs=b'', dump=False):
        self.sent.append((cmd, attrs, dump))
        if cmd == CMD['NL80211_CMD_GET_WIPHY'] and not dump:
            return [], linux.NetlinkError(19, 'no such wiphy', None)
        if cmd == CMD['NL80211_CMD_GET_WIPHY']:
            w0 = a('NL80211_ATTR_WIPHY', u32(0)) + a('NL80211_ATTR_WIPHY_NAME', b'phy3\0') \
                + a('NL80211_ATTR_HT_CAPABILITY_MASK', b'\xff' * 4)
            w1 = a('NL80211_ATTR_WIPHY', u32(1)) + a('NL80211_ATTR_WIPHY_NAME', b'phy1\0')
            return [(CMD['NL80211_CMD_NEW_WIPHY'], 1, w0), (CMD['NL80211_CMD_NEW_WIPHY'], 1, w1)], None
        if cmd == CMD['NL80211_CMD_GET_INTERFACE'] and not dump and attrs == a('NL80211_ATTR_IFINDEX', u32(4)):
            return [(CMD['NL80211_CMD_NEW_INTERFACE'], 1, a('NL80211_ATTR_IFINDEX', u32(4))
                     + a('NL80211_ATTR_IFNAME', IFX.encode() + b'\0') + a('NL80211_ATTR_WIPHY', u32(0)))], None
        if cmd == CMD['NL80211_CMD_GET_INTERFACE'] and not dump:
            return [], linux.NetlinkError(19, None, None)
        if cmd == CMD['NL80211_CMD_GET_INTERFACE']:
            i0 = a('NL80211_ATTR_IFINDEX', u32(4)) + a('NL80211_ATTR_IFNAME', IFX.encode() + b'\0') \
                + a('NL80211_ATTR_WIPHY', u32(0)) + a('NL80211_ATTR_MAC', bytes.fromhex('001122334455')) \
                + a('NL80211_ATTR_SSID', b'HomeNet')
            i1 = a('NL80211_ATTR_IFINDEX', u32(9)) + a('NL80211_ATTR_WIPHY', u32(1))
            return [(CMD['NL80211_CMD_NEW_INTERFACE'], 1, i0), (CMD['NL80211_CMD_NEW_INTERFACE'], 1, i1)], None
        if cmd == CMD['NL80211_CMD_GET_PROTOCOL_FEATURES']:
            return [(cmd, 1, a('NL80211_ATTR_PROTOCOL_FEATURES', u32(1)))], None
        raise AssertionError('unexpected request %d' % cmd)


def sysfs(root):
    def put(rel, text):
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w') as f:
            f.write(text)
    put('proc/sys/kernel/osrelease', '6.1.21+\n')
    put('sys/module/8814au/srcversion', '0123456789ABCDEF01234567\n')
    put('sys/module/8814au/parameters/rtw_led_ctrl', '1\n')
    put('sys/module/8814au/parameters/rtw_country_code', 'DE\n')
    put('sys/module/8814au/parameters/rtw_hold', '0\n')
    os.chmod(os.path.join(root, 'sys/module/8814au/parameters/rtw_hold'), 0o200)  # write-only: not readable
    put('sys/module/8814au/parameters/rtw_initmac', ':'.join(['00', '11', '22', '33', '44', '55']) + '\n')
    put('sys/module/8814au/version', 'v5.8.5.1_test\n')
    put('proc/sys/kernel/hostname', 'riggy\n')
    for k, v in (('idVendor', '0bda'), ('idProduct', '8813'), ('bcdDevice', '0000'), ('speed', '5000'),
                 ('serial', 'SERIAL123'), ('devpath', '1-1.2')):
        put('sys/class/ieee80211/phy3/%s' % k, v + '\n')  # phy3/device/.. in this tree is phy3
    os.makedirs(os.path.join(root, 'sys/module/other'))
    for phy, idx, mod in (('phy3', 0, '8814au'), ('phy1', 1, 'other')):
        put('sys/class/ieee80211/%s/index' % phy, '%d\n' % idx)
        os.makedirs(os.path.join(root, 'sys/class/ieee80211/%s/device/driver' % phy))
        os.symlink(os.path.join(root, 'sys/module', mod),
                   os.path.join(root, 'sys/class/ieee80211/%s/device/driver/module' % phy))
    put('sys/class/net/%s/ifindex' % IFX, '4\n')
    put('sys/class/net/%s/type' % IFX, '1\n')
    os.symlink(os.path.join(root, 'sys/class/ieee80211/phy3'), os.path.join(root, 'sys/class/net/%s/phy80211' % IFX))


class Record(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self.tmp.name, 'root')
        sysfs(self.root)
        self.out = os.path.join(self.tmp.name, 'out')
        self.golden = os.path.join(self.tmp.name, 'golden.json')
        self.genl = FakeGenl()
        rc = record.main(['--out', self.out, '--golden', self.golden], genl=self.genl, fs=RealFS(self.root),
                         ethtool=lambda ifname: (['rx_drop_runt', 'tx_acked'], [1, 2]), stdout=io.StringIO())
        self.assertEqual(rc, 0)

    def tearDown(self):
        self.tmp.cleanup()

    def load(self, name):
        with open(os.path.join(self.out, name + '.json')) as f:
            return json.load(f)

    def test_seven_fixtures_and_only_reads_were_sent(self):
        self.assertEqual(sorted(os.listdir(self.out)), sorted(
            [n + '.json' for n in ('get_wiphy_split', 'get_wiphy', 'get_interface', 'get_protocol_features',
                                   'error_get_interface_enodev', 'error_get_wiphy_enodev', 'get_interface_ifindex')]
            + ['ethtool', 'files']))
        self.assertEqual(len(self.load('get_interface_ifindex')['replies']), 1)
        gets = set(v for n, v in CMD.items() if n.startswith('NL80211_CMD_GET_'))
        self.assertTrue(all(c in gets for c, _, _ in self.genl.sent))

    def test_other_drivers_wiphys_are_dropped(self):
        fx = self.load('get_interface')
        self.assertEqual(len(fx['replies']), 1)
        self.assertEqual(len(self.load('get_wiphy_split')['replies']), 1)

    def test_nothing_identifying_reaches_a_file(self):
        blob = ''
        for d, _, names in os.walk(self.out):
            for n in names:
                with open(os.path.join(d, n)) as f:
                    blob += f.read()
        with open(self.golden) as f:
            blob += f.read()
        for bad in ('001122334455', '00:11:22', 'HomeNet'.encode().hex(), 'wlx', 'phy3'.encode().hex()):
            self.assertNotIn(bad, blob.lower())
        i = bytes.fromhex(self.load('get_interface')['replies'][0]['attrs'])
        self.assertIn(bytes.fromhex('020000000001'), i)
        self.assertIn(b'rtl8814au-test', i)
        self.assertIn(b'wlan0\0', i)

    def test_errors_are_recorded_with_their_errno(self):
        e = self.load('error_get_wiphy_enodev')
        self.assertEqual((e['replies'], e['error']['errno'], e['error']['errno_name']), ([], 19, 'ENODEV'))
        self.assertEqual(e['error']['extack']['msg'], 'no such wiphy')

    def test_ethtool_values_come_from_the_same_read_as_the_names(self):
        with open(os.path.join(self.out, 'ethtool', 'ethtool_stats.json')) as f:
            fx = json.load(f)
        self.assertEqual((fx['fixture'], fx['source'], fx['kernel'], fx['names'], fx['values']),
                         ('ethtool_stats', 'recorded', '6.1', ['rx_drop_runt', 'tx_acked'], [1, 2]))

    def test_the_plan_rows_never_name_the_rigs_region(self):
        # reg_country: a country becomes ZZ; 0 (a plan chosen by id) and 00 stay. reg_chplan, the plan's ID, names
        # the region of the adapter's own plan however it was chosen (a country's plan, or one by id from the
        # EEPROM): its name and value leave the values together, nothing stands in for them, and the golden keeps
        # the name and counts the drop. The other rows as read
        names = ['tx_acked', 'reg_chplan', 'reg_country']
        for country, kept in ((ord('F') * 256 + ord('R'), 0x5a5a), (0, 0), (0x3030, 0x3030)):
            out = os.path.join(self.tmp.name, 'out%d' % country)
            golden = os.path.join(self.tmp.name, 'g%d.json' % country)
            rc = record.main(['--out', out, '--golden', golden], genl=FakeGenl(), fs=RealFS(self.root),
                             stdout=io.StringIO(), ethtool=lambda ifname, c=country: (names, [5, 0x34, c]))
            self.assertEqual(rc, 0)
            with open(os.path.join(out, 'ethtool', 'ethtool_stats.json')) as f:
                fx = json.load(f)
            self.assertEqual((fx['names'], fx['values']), (['tx_acked', 'reg_country'], [5, kept]))
            with open(golden) as f:
                g = json.load(f)
            self.assertEqual((g['ethtool_stats'], g['dropped'].get('ethtool.reg_chplan')), (names, 1))

    def test_the_sysfs_snapshot_keeps_what_the_fake_reads_and_nothing_that_identifies_the_rig(self):
        with open(os.path.join(self.out, 'files', 'sysfs_files.json')) as f:
            fx = json.load(f)
        self.assertEqual(sorted(fx), ['fixture', 'kernel', 'module', 'osrelease', 'parameters', 'source', 'usb'])
        self.assertEqual(fx['module'], {'name': '8814au', 'version': 'v5.8.5.1_test',
                                        'srcversion': '0123456789ABCDEF01234567'})
        # rtw_initmac is the adapter's address: the same pseudonym as in the netlink fixtures; a country is ZZ.
        # rtw_hold, write-only, is listed; its value is the next test's
        params = dict(fx['parameters'])
        self.assertIn('rtw_hold', params)
        del params['rtw_hold']
        self.assertEqual(params, {'rtw_initmac': '02:00:00:00:00:01', 'rtw_led_ctrl': '1',
                                  'rtw_country_code': 'ZZ'})
        self.assertEqual(fx['usb'], {'idVendor': '0bda', 'idProduct': '8813', 'bcdDevice': '0000', 'speed': '5000'})
        self.assertEqual(fx['osrelease'], '6.1.21+')
        blob = json.dumps(fx)
        for bad in ('SERIAL123', '1-1.2', 'riggy', '"DE"'):
            self.assertNotIn(bad, blob)

    @unittest.skipIf(os.geteuid() == 0, 'root reads a file of mode 0200: the fixture cannot make rtw_hold write-only')
    def test_a_parameter_that_cannot_be_read_is_none_in_the_snapshot(self):
        with open(os.path.join(self.out, 'files', 'sysfs_files.json')) as f:
            fx = json.load(f)
        self.assertIsNone(fx['parameters']['rtw_hold'])

    def test_the_parameters_that_name_a_region_are_dropped(self):
        # rtw_channel_plan (a plan's ID) and rtw_dfs_region_domain (FCC, MKK or ETSI) name the region the module was
        # loaded for, as the plan rows do: their values never reach the snapshot, in no form, set or not; the
        # golden keeps their names and counts the drops
        for n, v in (('rtw_channel_plan', '52'), ('rtw_dfs_region_domain', '3')):
            with open(os.path.join(self.root, 'sys/module/8814au/parameters', n), 'w') as f:
                f.write(v + '\n')
        out, golden = os.path.join(self.tmp.name, 'out2'), os.path.join(self.tmp.name, 'g2.json')
        said = io.StringIO()
        rc = record.main(['--out', out, '--golden', golden], genl=FakeGenl(), fs=RealFS(self.root), stdout=said,
                         ethtool=lambda ifname: (['tx_acked'], [1]))
        self.assertEqual(rc, 0)
        with open(os.path.join(out, 'files', 'sysfs_files.json')) as f:
            self.assertEqual(sorted(json.load(f)['parameters']),
                             ['rtw_country_code', 'rtw_hold', 'rtw_initmac', 'rtw_led_ctrl'])
        with open(golden) as f:
            g = json.load(f)
        self.assertEqual(g['params'], ['rtw_channel_plan', 'rtw_country_code', 'rtw_dfs_region_domain', 'rtw_hold',
                                       'rtw_initmac', 'rtw_led_ctrl'])
        self.assertEqual((g['dropped'].get('parameters.rtw_channel_plan'),
                          g['dropped'].get('parameters.rtw_dfs_region_domain')), (1, 1))
        self.assertIn('parameters.rtw_channel_plan x1', said.getvalue())

    def test_the_region_parameters_are_the_catalogs(self):
        # named by the driver's parameters as the manifest has them: a rename fails here, never leaks a value
        from rtl8814au.manifest import load
        names = set(p['name'] for p in load().params['params'])
        self.assertTrue(record.REGION_PARAMS and set(record.REGION_PARAMS) <= names, record.REGION_PARAMS)

    def test_golden_has_names_never_values(self):
        with open(self.golden) as f:
            g = json.load(f)
        self.assertEqual(g['params'], ['rtw_country_code', 'rtw_hold', 'rtw_initmac', 'rtw_led_ctrl'])
        self.assertEqual(g['ethtool_stats'], ['rx_drop_runt', 'tx_acked'])
        self.assertEqual(g['kernel'], '6.1')
        self.assertEqual(g['recorded_from']['srcversion'], '0123456789ABCDEF01234567')
        self.assertIn('nl80211_attrs.NL80211_ATTR_HT_CAPABILITY_MASK', g['dropped'])


def enum(e, name):
    return M.value(e, name)


VHT_NO_160 = 0x03C051B2  # the recorded adapter's VHT_CAPA: supported channel width set 0, no extended NSS BW
BANDS_24_5 = {0: {'freqs': [(2412, False), (2437, False), (2462, False)]},
              1: {'freqs': [(f, False) for f in range(5180, 5321, 20)] + [(5500, True)], 'vht': VHT_NO_160}}
BANDS_5_ONLY = {1: {'freqs': [(f, False) for f in range(5180, 5321, 20)], 'vht': VHT_NO_160}}


def wiphy_bands(bands):
    """NL80211_ATTR_WIPHY_BANDS as the kernel nests it: band -> FREQS (an indexed list of (MHz, disabled[, max
    mBm])) and VHT_CAPA."""
    out = b''
    for band, b in sorted(bands.items()):
        freqs = b''.join(linux.nla(i, linux.nla(enum('nl80211_frequency_attr', 'NL80211_FREQUENCY_ATTR_FREQ'), u32(f[0]))
                                   + (linux.nla(enum('nl80211_frequency_attr', 'NL80211_FREQUENCY_ATTR_DISABLED'), b'')
                                      if f[1] else b'')
                                   + (linux.nla(enum('nl80211_frequency_attr', 'NL80211_FREQUENCY_ATTR_MAX_TX_POWER'),
                                                u32(f[2])) if len(f) > 2 else b''))
                         for i, f in enumerate(b['freqs']))
        body = linux.nla(enum('nl80211_band_attr', 'NL80211_BAND_ATTR_FREQS'), freqs)
        if b.get('vht') is not None:
            body += linux.nla(enum('nl80211_band_attr', 'NL80211_BAND_ATTR_VHT_CAPA'), u32(b['vht']))
        out += linux.nla(band, body)
    return a('NL80211_ATTR_WIPHY_BANDS', out)


class RefusingGenl(FakeGenl):
    """Interface 4 (IFTYPE given) answers GET_INTERFACE; wiphy 0 has BANDS; the writes are refused as the v6.1
    kernel refuses them, unless ACCEPT names a command, which then changes the interface (a kernel that did not
    refuse)."""

    def __init__(self, iftype, accept=None, vif=False, user=False, root=None, bands=None):
        FakeGenl.__init__(self)
        self.iftype, self.freq, self.accept, self.vif, self.user, self.root = iftype, 2412, accept, vif, user, root
        self.bands = BANDS_24_5 if bands is None else bands
        self.second = False

    def _dump(self):
        out = FakeGenl.request(self, CMD['NL80211_CMD_GET_INTERFACE'], b'', True)[0]
        for name, ix, on in (('mon0', 6, self.vif), ('rtwconf1', 7, self.second)):
            if on:
                out.append((CMD['NL80211_CMD_NEW_INTERFACE'], 1, a('NL80211_ATTR_IFINDEX', u32(ix))
                            + a('NL80211_ATTR_IFNAME', name.encode() + b'\0') + a('NL80211_ATTR_WIPHY', u32(0))))
        return out

    def request(self, cmd, attrs=b'', dump=False):
        got = dict(linux.attrs_of(attrs))
        if cmd == CMD['NL80211_CMD_GET_WIPHY'] and dump:
            self.sent.append((cmd, attrs, dump))
            w0 = a('NL80211_ATTR_WIPHY', u32(0)) + a('NL80211_ATTR_WIPHY_NAME', b'phy3\0') + wiphy_bands(self.bands)
            w1 = a('NL80211_ATTR_WIPHY', u32(1)) + wiphy_bands(BANDS_24_5)  # another driver's
            return [(CMD['NL80211_CMD_NEW_WIPHY'], 1, w0), (CMD['NL80211_CMD_NEW_WIPHY'], 1, w1)], None
        if cmd == CMD['NL80211_CMD_GET_INTERFACE'] and not dump and got.get(ATTR['NL80211_ATTR_IFINDEX']) == u32(4):
            self.sent.append((cmd, attrs, dump))
            return [(CMD['NL80211_CMD_NEW_INTERFACE'], 1, a('NL80211_ATTR_IFINDEX', u32(4))
                     + a('NL80211_ATTR_IFNAME', IFX.encode() + b'\0') + a('NL80211_ATTR_IFTYPE', u32(self.iftype))
                     + a('NL80211_ATTR_WIPHY', u32(0)) + a('NL80211_ATTR_WIPHY_FREQ', u32(self.freq)))], None
        if cmd == CMD['NL80211_CMD_GET_INTERFACE'] and dump:
            self.sent.append((cmd, attrs, dump))
            return self._dump(), None
        if cmd in (CMD['NL80211_CMD_NEW_INTERFACE'], CMD['NL80211_CMD_DEL_INTERFACE']) and self.user:
            self.sent.append((cmd, attrs, dump))
            return [], linux.NetlinkError(errno.EPERM)  # genl's admin check, before any lookup
        if cmd == CMD['NL80211_CMD_NEW_INTERFACE']:
            self.sent.append((cmd, attrs, dump))
            if cmd != self.accept:
                return [], linux.NetlinkError(errno.EBUSY)
            self.second = True
            os.makedirs(os.path.join(self.root, 'sys/class/net/rtwconf1'))
            with open(os.path.join(self.root, 'sys/class/net/rtwconf1/ifindex'), 'w') as f:
                f.write('7\n')
            return [], None
        if cmd == CMD['NL80211_CMD_DEL_INTERFACE']:
            self.sent.append((cmd, attrs, dump))
            self.second = False
            return [], None
        if cmd in (CMD['NL80211_CMD_SET_CHANNEL'], CMD['NL80211_CMD_SET_INTERFACE']):
            self.sent.append((cmd, attrs, dump))
            if self.user:
                return [], linux.NetlinkError(errno.EPERM)
            if cmd == self.accept:
                self.freq = 2437
                return [], None
            if cmd == CMD['NL80211_CMD_SET_CHANNEL'] and self.iftype == 2:
                return [], linux.NetlinkError(errno.EOPNOTSUPP)
            if cmd == CMD['NL80211_CMD_SET_CHANNEL'] and ATTR['NL80211_ATTR_CHANNEL_WIDTH'] in got:
                return [], linux.NetlinkError(errno.EINVAL, '(extension) channel is disabled')
            if cmd == CMD['NL80211_CMD_SET_CHANNEL']:
                return [], linux.NetlinkError(errno.EINVAL, 'Channel is disabled', 36)
            return [], linux.NetlinkError(errno.EINVAL)
        return FakeGenl.request(self, cmd, attrs, dump)


class FakeRtnl(object):
    """rtnetlink as a user without CAP_NET_ADMIN sees it: every write is EPERM (rtnetlink_rcv_msg)."""

    def __init__(self):
        self.sent = []

    def request(self, typ, body):
        self.sent.append((typ, body))
        return [], linux.NetlinkError(errno.EPERM)


class Refusals(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self.tmp.name, 'root')
        sysfs(self.root)
        self.out = os.path.join(self.tmp.name, 'out')
        self.rtnl = FakeRtnl()

    def tearDown(self):
        self.tmp.cleanup()

    def run_kind(self, kind, genl, euid=0, mode='--refusals'):
        err = io.StringIO()
        try:
            rc = record.main(['--out', self.out, mode, kind, '--ifname', IFX], genl=genl,
                             fs=RealFS(self.root), stdout=io.StringIO(), euid=euid, rtnl=self.rtnl)
        except SystemExit as e:
            rc, err = e.code, e.code
        return rc, err

    def load(self, name):
        with open(os.path.join(self.out, name + '.json')) as f:
            return json.load(f)

    def test_station_refusals_are_recorded_with_the_kernels_errno(self):
        g = RefusingGenl(2)
        self.assertEqual(self.run_kind('station', g)[0], 0)
        self.assertEqual(sorted(os.listdir(self.out)), ['refuse_set_channel_station.json',
                                                        'refuse_set_interface_flags_station.json'])
        ch, fl = self.load('refuse_set_channel_station'), self.load('refuse_set_interface_flags_station')
        # errno 95 on Linux has two names and the errno module gives ENOTSUP (as the recorded station fixture
        # says); macOS numbers EOPNOTSUPP apart from ENOTSUP: the recorder names an errno as the host does
        self.assertEqual((ch['error']['errno'], ch['error']['errno_name'], fl['error']['errno_name']),
                         (errno.EOPNOTSUPP, errno.errorcode[errno.EOPNOTSUPP], 'EINVAL'))
        req = dict(linux.attrs_of(bytes.fromhex(fl['request']['attrs'])))
        self.assertNotIn(ATTR['NL80211_ATTR_IFTYPE'], req)  # flags alone: a request that cannot change the type
        self.assertEqual(req[ATTR['NL80211_ATTR_MNTR_FLAGS']], linux.nla(1, b''))
        self.assertNotIn(IFX.encode().hex(), json.dumps([ch, fl]))

    def freq_of(self, name):
        req = dict(linux.attrs_of(bytes.fromhex(self.load(name)['request']['attrs'])))
        return struct.unpack('=I', req[ATTR['NL80211_ATTR_WIPHY_FREQ']])[0]

    def test_monitor_refusal_is_a_frequency_with_no_channel(self):
        g = RefusingGenl(6)
        self.assertEqual(self.run_kind('monitor', g)[0], 0)
        fx = self.load('refuse_set_channel_no_channel')
        self.assertEqual((fx['error']['errno_name'], fx['error']['extack']['msg']), ('EINVAL', 'Channel is disabled'))
        listed = [f for b in BANDS_24_5.values() for f, _ in b['freqs']]  # the disabled one is listed too
        self.assertNotIn(self.freq_of('refuse_set_channel_no_channel'), listed)

    def test_frequencies_come_from_this_adapters_wiphy(self):
        """A 5 GHz-only adapter: every SET_CHANNEL the recorder sends names a frequency of its own (or, for the
        no-channel refusal, one it does not list), never one typed in for another adapter."""
        five = [f for f, _ in BANDS_5_ONLY[1]['freqs']]
        self.assertEqual(self.run_kind('station', RefusingGenl(2, bands=BANDS_5_ONLY))[0], 0)
        self.assertIn(self.freq_of('refuse_set_channel_station'), five)
        self.assertEqual(self.run_kind('unprivileged', RefusingGenl(2, user=True, vif=True, bands=BANDS_5_ONLY),
                                       euid=1000)[0], 0)
        self.assertIn(self.freq_of('refuse_set_channel_unprivileged'), five)
        self.assertEqual(self.run_kind('monitor', RefusingGenl(6, bands=BANDS_5_ONLY))[0], 0)
        self.assertNotIn(self.freq_of('refuse_set_channel_no_channel'), five)

    def test_width_refusal_is_160_mhz_on_a_block_this_adapter_lists(self):
        """VHT_CAPA without 160 MHz: cfg80211_chandef_usable refuses inside nl80211_parse_chandef (EINVAL), before
        any driver op. The block is the first one of eight enabled 5 GHz channels, its center 70 MHz up."""
        self.assertEqual(self.run_kind('width', RefusingGenl(6))[0], 0)
        self.assertEqual(sorted(os.listdir(self.out)), ['refuse_set_channel_160.json'])
        fx = self.load('refuse_set_channel_160')
        self.assertEqual((fx['error']['errno_name'], fx['error']['extack']['msg']),
                         ('EINVAL', '(extension) channel is disabled'))
        req = dict(linux.attrs_of(bytes.fromhex(fx['request']['attrs'])))
        self.assertEqual((req[ATTR['NL80211_ATTR_WIPHY_FREQ']], req[ATTR['NL80211_ATTR_CHANNEL_WIDTH']],
                          req[ATTR['NL80211_ATTR_CENTER_FREQ1']]),
                         (u32(5180), u32(enum('nl80211_chan_width', 'NL80211_CHAN_WIDTH_160')), u32(5250)))

    def test_width_refusal_sends_nothing_unless_it_must_be_refused(self):
        sets = lambda g: [c for c, _, _ in g.sent if c == CMD['NL80211_CMD_SET_CHANNEL']]  # noqa: E731
        g = RefusingGenl(2)
        rc, err = self.run_kind('width', g)
        self.assertIn('is not a monitor', str(err))
        self.assertFalse(sets(g))
        wide = {0: BANDS_24_5[0], 1: dict(BANDS_24_5[1], vht=VHT_NO_160 | 0x4)}  # supported channel width set 1
        g = RefusingGenl(6, bands=wide)
        rc, err = self.run_kind('width', g)
        self.assertIn('advertises 160 MHz', str(err))
        self.assertFalse(sets(g))
        gap = {0: BANDS_24_5[0], 1: {'freqs': [(f, f == 5260) for f in range(5180, 5321, 20)], 'vht': VHT_NO_160}}
        g = RefusingGenl(6, bands=gap)
        rc, err = self.run_kind('width', g)
        self.assertIn('no 160 MHz block', str(err))
        self.assertFalse(sets(g))
        self.assertFalse(os.path.exists(self.out))

    def test_a_160_mhz_request_the_kernel_accepts_fails_the_run(self):
        g = RefusingGenl(6, accept=CMD['NL80211_CMD_SET_CHANNEL'])
        rc, err = self.run_kind('width', g)
        self.assertIn('the kernel did not refuse refuse_set_channel_160', str(err))
        self.assertIn('NL80211_ATTR_WIPHY_FREQ', str(err))
        self.assertFalse(os.path.exists(self.out))

    def test_the_recorded_adapter_has_no_160_and_its_block_is_5180(self):
        """The oracle's decode of the real recording (python/tests/fixtures/nl80211/get_wiphy_split.json)."""
        here = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'fixtures', 'nl80211')
        with open(os.path.join(here, 'get_wiphy_split.json')) as f:
            fx = json.load(f)
        ch = record.wiphy_channels([bytes.fromhex(r['attrs']) for r in fx['replies']], M)
        self.assertEqual((len(ch['freqs'][0]), len(ch['freqs'][1])), (14, 28))
        self.assertEqual(ch['vht'][1][0], VHT_NO_160)
        self.assertEqual(record.wide_160(ch, M), (5180, 5250, None))

    def test_the_wrong_type_sends_nothing(self):
        g = RefusingGenl(6)
        rc, err = self.run_kind('station', g)
        self.assertIn('is not a station', str(err))
        self.assertFalse([c for c, _, _ in g.sent if c != CMD['NL80211_CMD_GET_INTERFACE']])
        self.assertFalse(os.path.exists(self.out))

    def test_a_request_the_kernel_accepts_fails_the_run_and_names_the_change(self):
        g = RefusingGenl(2, accept=CMD['NL80211_CMD_SET_CHANNEL'])
        rc, err = self.run_kind('station', g)
        self.assertIn('NL80211_ATTR_WIPHY_FREQ', str(err))
        self.assertIn('the kernel did not refuse refuse_set_channel_station', str(err))
        self.assertFalse(os.path.exists(self.out))

    def test_a_second_vif_is_refused_with_ebusy(self):
        self.assertEqual(self.run_kind('vif', RefusingGenl(6, vif=True))[0], 0)
        fx = self.load('refuse_new_interface_second_vif')
        self.assertEqual(fx['error']['errno_name'], 'EBUSY')
        req = dict(linux.attrs_of(bytes.fromhex(fx['request']['attrs'])))
        self.assertEqual((req[ATTR['NL80211_ATTR_WIPHY']], req[ATTR['NL80211_ATTR_IFTYPE']]), (u32(0), u32(6)))

    def test_no_vif_sends_nothing(self):
        g = RefusingGenl(6)
        rc, err = self.run_kind('vif', g)
        self.assertIn('no monitor vif', str(err))
        self.assertNotIn(CMD['NL80211_CMD_NEW_INTERFACE'], [c for c, _, _ in g.sent])

    def test_a_second_vif_that_was_created_is_deleted_and_fails_the_run(self):
        g = RefusingGenl(6, vif=True, accept=CMD['NL80211_CMD_NEW_INTERFACE'], root=self.root)
        rc, err = self.run_kind('vif', g)
        self.assertIn('interfaces CHANGED', str(err))
        self.assertIn('deleted rtwconf1 again: ok', str(err))
        self.assertFalse(g.second)
        self.assertFalse(os.path.exists(self.out))

    def test_unprivileged_refusals_are_eperm_and_never_run_as_root(self):
        self.assertEqual(self.run_kind('unprivileged', RefusingGenl(2, user=True, vif=True), euid=1000)[0], 0)
        self.assertEqual(sorted(os.listdir(self.out)), ['refuse_del_interface_unprivileged.json',
                                                        'refuse_new_interface_unprivileged.json',
                                                        'refuse_set_channel_unprivileged.json',
                                                        'refuse_set_interface_unprivileged.json', 'rtnetlink'])
        for n in ('set_channel', 'set_interface', 'new_interface', 'del_interface'):
            self.assertEqual(self.load('refuse_%s_unprivileged' % n)['error']['errno_name'], 'EPERM', n)
        g, self.rtnl = RefusingGenl(2, vif=True), FakeRtnl()
        rc, err = self.run_kind('unprivileged', g, euid=0)
        self.assertIn('other than root', str(err))
        self.assertFalse([c for c, _, _ in g.sent if c != CMD['NL80211_CMD_GET_INTERFACE']])
        self.assertFalse(self.rtnl.sent)

    def test_unprivileged_writes_aim_at_nobody(self):
        """NEW_INTERFACE, DEL_INTERFACE and RTM_NEWLINK name the nobody index: the privilege check comes before
        any lookup, so a kernel that let one through would answer ENODEV and change nothing. The refused name is the
        second vif's, wlan2 beside the adapter (wlan0) and its vif (wlan1)."""
        self.assertEqual(self.run_kind('unprivileged', RefusingGenl(2, user=True, vif=True), euid=1000)[0], 0)
        new = dict(linux.attrs_of(bytes.fromhex(self.load('refuse_new_interface_unprivileged')['request']['attrs'])))
        self.assertEqual((new[ATTR['NL80211_ATTR_WIPHY']], new[ATTR['NL80211_ATTR_IFNAME']],
                          new[ATTR['NL80211_ATTR_IFTYPE']]),
                         (u32(record.NOBODY), b'wlan2\0', u32(enum('nl80211_iftype', 'NL80211_IFTYPE_MONITOR'))))
        dl = dict(linux.attrs_of(bytes.fromhex(self.load('refuse_del_interface_unprivileged')['request']['attrs'])))
        self.assertEqual(dl, {ATTR['NL80211_ATTR_IFINDEX']: u32(record.NOBODY)})
        with open(os.path.join(self.out, 'rtnetlink', 'refuse_newlink_unprivileged.json')) as f:
            fx = json.load(f)
        self.assertEqual((fx['fixture'], fx['source'], fx['request']['type'], fx['request']['flags'],
                          fx['request']['attrs'], fx['replies'], fx['error']['errno_name']),
                         ('refuse_newlink_unprivileged', 'recorded', 'RTM_NEWLINK', ['request', 'ack'], '', [],
                          'EPERM'))
        self.assertEqual(sorted(fx), ['error', 'fixture', 'kernel', 'replies', 'request', 'source'])
        self.assertEqual(fx['request']['ifinfomsg'], {'family': 0, 'type': 0, 'index': record.NOBODY,
                                                      'flags': 1, 'change': 1})
        self.assertEqual([t for t, _ in self.rtnl.sent], [linux.RTM_NEWLINK])

    def test_unprivileged_needs_the_vif_and_no_net_admin(self):
        g = RefusingGenl(2, user=True)
        rc, err = self.run_kind('unprivileged', g, euid=1000)
        self.assertIn('vif', str(err))
        os.makedirs(os.path.join(self.root, 'proc/self'))
        with open(os.path.join(self.root, 'proc/self/status'), 'w') as f:
            f.write('Name:\tpython3\nCapEff:\t%016x\n' % (1 << 12))
        g2 = RefusingGenl(2, user=True, vif=True)
        rc, err = self.run_kind('unprivileged', g2, euid=1000)
        self.assertIn('CAP_NET_ADMIN', str(err))
        for x in (g, g2):
            self.assertFalse([c for c, _, _ in x.sent if c != CMD['NL80211_CMD_GET_INTERFACE']])
        self.assertFalse(self.rtnl.sent)
        self.assertFalse(os.path.exists(self.out))

    def test_snapshot_records_the_interfaces_as_they_are(self):
        g = RefusingGenl(2, vif=True)
        self.assertEqual(self.run_kind('station_down', g, mode='--snapshot')[0], 0)
        self.assertEqual(sorted(os.listdir(self.out)), ['get_interface_ifindex_station_down.json',
                                                        'get_interface_station_down.json'])
        self.assertEqual(len(self.load('get_interface_station_down')['replies']), 2)  # ours: wlan and its vif
        self.assertNotEqual(self.run_kind('Bad-Name', RefusingGenl(2), mode='--snapshot')[0], 0)
        gets = set(v for n, v in CMD.items() if n.startswith('NL80211_CMD_GET_'))
        self.assertTrue(g.sent and all(c in gets for c, _, _ in g.sent))

    def test_the_adapter_is_wlan0_whatever_order_the_dump_lists_it_in(self):
        """The kernel may dump a vif before the adapter's interface; the scrubber is seeded by ifindex first, so the
        adapter (ifindex 4) is wlan0 in the dump and in its own GET_INTERFACE, and the vif (6) is wlan1."""
        g = RefusingGenl(2, vif=True)
        g._dump = lambda: list(reversed(RefusingGenl._dump(g)))
        self.assertEqual(self.run_kind('with_vif', g, mode='--snapshot')[0], 0)
        names = lambda fx: [(struct.unpack('=I', d[ATTR['NL80211_ATTR_IFINDEX']])[0],  # noqa: E731
                             d[ATTR['NL80211_ATTR_IFNAME']]) for d in
                            (dict(linux.attrs_of(bytes.fromhex(r['attrs']))) for r in fx['replies'])]
        self.assertEqual(names(self.load('get_interface_with_vif')), [(6, b'wlan1\0'), (4, b'wlan0\0')])
        self.assertEqual(names(self.load('get_interface_ifindex_with_vif')), [(4, b'wlan0\0')])

    def run_frames(self, genl, frames):
        calls = []

        def capture(ifname, n, wait_s):
            calls.append((ifname, n, wait_s))
            return frames
        try:
            rc = record.main(['--out', self.out, '--frames', '3', '--wait-ms', '2000', '--ifname', IFX], genl=genl,
                             fs=RealFS(self.root), stdout=io.StringIO(), capture=capture)
        except SystemExit as e:
            rc = e.code
        return rc, calls

    def test_frames_are_cut_scrubbed_and_timed_from_the_first(self):
        with open(os.path.join(self.root, 'sys/class/net', IFX, 'type'), 'w') as f:
            f.write('803\n')
        rtap = struct.pack('<BBHI', 0, 0, 8, 0)
        hdr = struct.pack('<H', 0x80) + b'\0\0' + b'\xff' * 6 + bytes.fromhex('001122334455') * 2 + b'\0\0'
        body = b'\x00\x07HomeNet'
        rc, calls = self.run_frames(RefusingGenl(6), [(rtap + hdr + body, 200, 5 * 10 ** 9 + 7),
                                                      (rtap + b'\x0c\x00', 14, 6 * 10 ** 9),
                                                      (rtap + hdr, 32, 7 * 10 ** 9 + 9)])
        self.assertEqual((rc, calls), (0, [(IFX, 3, 2.0)]))
        with open(os.path.join(self.out, 'frames', 'monitor_sample.json')) as f:
            fx = json.load(f)
        self.assertEqual((fx['fixture'], fx['source'], fx['linktype']), ('monitor_sample', 'recorded', 803))
        cut = (rtap + struct.pack('<H', 0x80) + b'\0\0' + b'\xff' * 6 + bytes.fromhex('020000000001') * 2 + b'\0\0')
        self.assertEqual(fx['frames'], [{'data': cut.hex(), 'wire': 200, 'sec': 0, 'nsec': 0},
                                        {'data': cut.hex(), 'wire': 32, 'sec': 2, 'nsec': 2}])
        self.assertNotIn('001122334455', json.dumps(fx))

    def test_frames_need_a_radiotap_monitor_of_this_driver(self):
        rc, calls = self.run_frames(RefusingGenl(6), [])
        self.assertIn('not radiotap', str(rc))
        with open(os.path.join(self.root, 'sys/class/net', IFX, 'type'), 'w') as f:
            f.write('803\n')
        rc2, calls2 = self.run_frames(RefusingGenl(2), [])
        self.assertIn('not a monitor', str(rc2))
        self.assertEqual(calls + calls2, [])
        self.assertFalse(os.path.exists(self.out))

    def test_refusals_need_the_interface_and_take_no_golden(self):
        for argv in (['--out', self.out, '--refusals', 'station'],
                     ['--out', self.out, '--refusals', 'station', '--ifname', IFX, '--golden', 'g.json']):
            with self.assertRaises(SystemExit):
                record.main(argv, genl=RefusingGenl(2), fs=RealFS(self.root), stdout=io.StringIO())



class RegGenl(FakeGenl):
    """FakeGenl with a kernel's regulatory state: the domain in force (the box's own, FR), a hint applied after
    APPLY_AFTER GET_REG polls (never with None), GET_REG doit / doit+WIPHY / dumpit."""

    def __init__(self, alpha2='FR', apply_after=2):
        FakeGenl.__init__(self)
        self.alpha2, self.pending, self.polls, self.apply_after = alpha2, None, 0, apply_after

    def reg(self):
        return a('NL80211_ATTR_REG_ALPHA2', self.alpha2.encode() + b'\0') + a('NL80211_ATTR_DFS_REGION', b'\x01')

    def request(self, cmd, attrs=b'', dump=False):
        if cmd == CMD['NL80211_CMD_REQ_SET_REG']:
            self.sent.append((cmd, attrs, dump))
            self.pending, self.polls = attrs[4:6].decode(), 0
            return [], None
        if cmd == CMD['NL80211_CMD_GET_REG']:
            self.sent.append((cmd, attrs, dump))
            if self.pending is not None and self.apply_after is not None:
                self.polls += 1
                if self.polls >= self.apply_after:
                    self.alpha2, self.pending = self.pending, None
            body = self.reg() + (attrs if attrs else b'')
            return [(cmd, 1, body)], None
        return FakeGenl.request(self, cmd, attrs, dump)


class Regulatory(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self.tmp.name, 'root')
        sysfs(self.root)
        with open(os.path.join(self.root, 'sys/module/8814au/parameters/rtw_regd_user_hint'), 'w') as f:
            f.write('1\n')
        self.out = os.path.join(self.tmp.name, 'out')
        self.now = [0.0]

    def tearDown(self):
        self.tmp.cleanup()

    def run_reg(self, genl, country='DE', euid=0, ethtool=None, extra=()):
        def sleep(s):
            self.now[0] += s
        out = io.StringIO()
        try:
            rc = record.main(['--out', self.out, '--regulatory', country, '--ifname', IFX] + list(extra), genl=genl,
                             fs=RealFS(self.root), stdout=out, euid=euid, sleep=sleep, clock=lambda: self.now[0],
                             ethtool=ethtool or (lambda ifname: (['tx_acked', 'reg_chplan', 'reg_country'],
                                                                 [7, 32, 0x4445])))
        except SystemExit as e:
            return e.code, out.getvalue()
        return rc, out.getvalue()

    def hints(self, genl):
        return [attrs[4:6].decode() for cmd, attrs, _ in genl.sent if cmd == CMD['NL80211_CMD_REQ_SET_REG']]

    def alpha2(self, name):
        with open(os.path.join(self.out, 'regulatory', name + '.json')) as f:
            fx = json.load(f)
        reply = bytes.fromhex(fx['replies'][0]['attrs'])
        return [v.rstrip(b'\0').decode() for t, v in linux.attrs_of(reply) if t == ATTR['NL80211_ATTR_REG_ALPHA2']]

    def test_the_plan_rows_and_their_parameter_are_read_under_the_catalogs_names(self):
        # x-regplan names them (rule C3 holds the names to the facts): rows under other names are read, the
        # country row under its name is the one scrubbed and the plan row under its name the one dropped
        import copy
        from rtl8814au.manifest import load
        m = copy.copy(load())
        m.catalog = dict(m.catalog, **{'x-regplan': {'chplan': {'counter': 'plan_x'}, 'country': {'counter': 'ctry_x'},
                                                     'user_hint': {'param': 'hint_x'}}})
        with open(os.path.join(self.root, 'sys/module/8814au/parameters/hint_x'), 'w') as f:
            f.write('0\n')
        r = record.Recorder(RegGenl(), RealFS(self.root), manifest=m, euid=0,
                            ethtool=lambda ifname: (['tx_acked', 'plan_x', 'ctry_x', 'reg_country'],
                                                    [7, 32, 0x4a50, 0x4a50]))
        plan = r._plan('reg_plan_x', IFX)
        self.assertEqual(plan['rows'], {'ctry_x': record.REG_COUNTRY_SCRUBBED})
        self.assertEqual(r.scrubber.dropped, {'ethtool.plan_x': 1})
        self.assertEqual(plan['hint_x'], '0')
        self.assertNotIn('rtw_regd_user_hint', plan)

    def test_the_hints_their_reads_and_the_domain_put_back(self):
        g = RegGenl()
        rc, said = self.run_reg(g)
        self.assertEqual(rc, 0, said)
        self.assertEqual(self.hints(g), ['DE', 'DE', '00', 'FR'])
        self.assertEqual(g.alpha2, 'FR')
        # the box's own domain never reaches a fixture: only the country chosen and 00 stay
        self.assertEqual([self.alpha2('get_reg_' + t) for t in ('before', 'country', 'repeat', 'world', 'restore')],
                         [['ZZ'], ['DE'], ['DE'], ['00'], ['ZZ']])
        names = sorted(os.listdir(os.path.join(self.out, 'regulatory')))
        for t in ('before', 'country', 'repeat', 'world'):
            for f in ('get_reg_', 'get_reg_wiphy_', 'get_reg_dump_', 'get_wiphy_split_', 'reg_plan_'):
                self.assertIn(f + t + '.json', names)
        with open(os.path.join(self.out, 'regulatory', 'reg_plan_country.json')) as f:
            plan = json.load(f)
        self.assertEqual((plan['rows'], plan['rtw_regd_user_hint']), ({'reg_country': 0x4445}, '1'))
        with open(os.path.join(self.out, 'regulatory', 'req_set_reg_restore.json')) as f:
            self.assertNotIn(b'FR', bytes.fromhex(json.load(f)['request']['attrs']))
        self.assertIn('the domain found put back: yes', said)
        # which build recorded them
        with open(os.path.join(self.out, 'regulatory', 'provenance.json')) as f:
            prov = json.load(f)
        self.assertEqual((prov['srcversion'], prov['rtw_api'], prov['kernel']), ('0123456789ABCDEF01234567', None, '6.1'))

    def test_a_domain_no_hint_restores_is_refused_with_nothing_sent(self):
        g = RegGenl(alpha2='98')
        rc, _ = self.run_reg(g)
        self.assertIn('98', str(rc))
        self.assertEqual(self.hints(g), [])

    def test_not_root_or_not_a_country_sends_nothing(self):
        for g, kw in ((RegGenl(), {'euid': 1000}), (RegGenl(), {'country': 'de'}), (RegGenl(), {'country': '00'})):
            rc, _ = self.run_reg(g, **kw)
            self.assertNotEqual(rc, 0)
            self.assertEqual(self.hints(g), [])

    def test_hints_not_in_force_are_said_and_a_domain_that_does_not_come_back_exits_4(self):
        g = RegGenl(apply_after=None)  # no hint is ever applied: the domain found stays, so it is back
        rc, said = self.run_reg(g)
        self.assertEqual((rc, self.hints(g)), (0, ['DE', 'DE', '00', 'FR']))
        self.assertIn('hints in force: country NO, repeat NO, world NO', said)

        class NoWayBack(RegGenl):
            def request(self, cmd, attrs=b'', dump=False):
                if cmd == CMD['NL80211_CMD_REQ_SET_REG'] and attrs[4:6] == b'FR':
                    self.sent.append((cmd, attrs, dump))
                    return [], linux.NetlinkError(errno.EINVAL, None, None)
                return RegGenl.request(self, cmd, attrs, dump)
        g = NoWayBack()
        rc, said = self.run_reg(g)
        self.assertEqual((rc, g.alpha2), (4, '00'))
        self.assertIn('NOT PUT BACK', said)

    def test_a_run_that_fails_after_a_hint_still_puts_the_domain_back(self):
        class FailsAfterHint(RegGenl):
            """GET_REG's dumpit fails once a hint was sent: the run stops in the middle."""

            def request(self, cmd, attrs=b'', dump=False):
                if cmd == CMD['NL80211_CMD_GET_REG'] and dump and \
                        any(c == CMD['NL80211_CMD_REQ_SET_REG'] for c, _, _ in self.sent):
                    self.sent.append((cmd, attrs, dump))
                    return [], linux.NetlinkError(errno.EIO, None, None)
                return RegGenl.request(self, cmd, attrs, dump)
        g = FailsAfterHint()
        rc, said = self.run_reg(g)
        self.assertEqual((self.hints(g), g.alpha2), (['DE', 'FR'], 'FR'))
        self.assertIn('get_reg_dump_country', str(rc))
        self.assertIn('the domain found put back: yes', str(rc))
        self.assertFalse(os.path.exists(os.path.join(self.out, 'regulatory')))

        class FailsWithNoWayBack(FailsAfterHint):
            def request(self, cmd, attrs=b'', dump=False):
                if cmd == CMD['NL80211_CMD_REQ_SET_REG'] and attrs[4:6] == b'FR':
                    self.sent.append((cmd, attrs, dump))
                    return [], linux.NetlinkError(errno.EINVAL, None, None)
                return FailsAfterHint.request(self, cmd, attrs, dump)
        g = FailsWithNoWayBack()
        rc, said = self.run_reg(g)
        self.assertEqual((rc, self.hints(g), g.alpha2), (4, ['DE', 'FR'], 'DE'))
        self.assertIn('get_reg_dump_country', said)
        self.assertIn('NOT PUT BACK', said)

    def lagging_rows(self, genl, lag_s=0.3):
        """ethtool -S whose plan rows take the domain in force LAG_S after the kernel applied it (as the driver's
        command thread does); reg_country is the letters (first * 256 + second), 0 for 00 (a plan by id)."""
        seen = {'a2': None, 'at': 0.0, 'rows': None}

        def code(a2):
            return 0 if a2 == '00' else ord(a2[0]) * 256 + ord(a2[1])

        def ethtool(ifname):
            now = self.now[0]
            if genl.alpha2 != seen['a2']:
                seen['a2'], seen['at'] = genl.alpha2, now
            if seen['rows'] is None or now - seen['at'] >= lag_s - 1e-9:
                seen['rows'] = code(seen['a2'])
            return ['tx_acked', 'reg_chplan', 'reg_country'], [7, 32, seen['rows']]
        return ethtool

    def latency(self):
        with open(os.path.join(self.out, 'regulatory', 'reg_latency.json')) as f:
            return json.load(f)

    def test_each_hint_says_when_the_domain_and_then_the_plan_rows_took_it(self):
        g = RegGenl()  # a hint is in force at the second GET_REG after it
        rc, said = self.run_reg(g, ethtool=self.lagging_rows(g))
        self.assertEqual(rc, 0, said)
        lat = self.latency()
        self.assertEqual([h['step'] for h in lat['hints']], ['country', 'repeat', 'world', 'restore'])
        self.assertEqual((lat['poll_ms'], lat['rows_window_ms']), (20.0, 5000.0))
        got = dict((h['step'], h) for h in lat['hints'])
        for step in ('country', 'world', 'restore'):
            self.assertAlmostEqual(got[step]['in_force_ms'], 20.0, places=0)
            self.assertTrue(300.0 <= got[step]['rows_moved_ms'] <= 340.0, got[step])
        # the same country again: in force from the start, and the rows have nothing to take
        self.assertEqual((got['repeat']['in_force_ms'], got['repeat']['rows_moved_ms']), (0.0, None))
        self.assertTrue(all(h['rows'] == 'read' for h in lat['hints']))
        # the box's own domain is named nowhere in it
        self.assertNotIn('FR', json.dumps(lat))
        self.assertIn('hint latency (ms, in force / plan rows moved): country 20.0/', said)

    def test_more_rounds_add_hint_latencies_only(self):
        g = RegGenl()
        rc, said = self.run_reg(g, ethtool=self.lagging_rows(g), extra=('--rounds', '3'))
        self.assertEqual(rc, 0, said)
        self.assertEqual(self.hints(g), ['DE', 'DE', '00', 'DE', '00', 'DE', '00', 'FR'])
        self.assertEqual([h['step'] for h in self.latency()['hints']],
                         ['country', 'repeat', 'world', 'country_2', 'world_2', 'country_3', 'world_3', 'restore'])
        names = os.listdir(os.path.join(self.out, 'regulatory'))
        self.assertFalse([n for n in names if '_2' in n or '_3' in n], names)
        self.assertEqual(g.alpha2, 'FR')

    def test_rounds_take_1_to_20_and_only_with_regulatory(self):
        for extra in (('--rounds', '0'), ('--rounds', '21')):
            g = RegGenl()
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc, _ = self.run_reg(g, extra=extra)
            self.assertEqual((rc, self.hints(g)), (2, []))
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc = None
            try:
                record.main(['--out', self.out, '--snapshot', 'x', '--ifname', IFX, '--rounds', '2'], genl=RegGenl(),
                            fs=RealFS(self.root), stdout=io.StringIO())
            except SystemExit as e:
                rc = e.code
        self.assertEqual(rc, 2)
        self.assertIn('--rounds', err.getvalue())

    def test_a_plan_country_other_than_the_one_chosen_or_00_is_scrubbed(self):
        g = RegGenl()

        def ethtool(ifname):  # the plan rows take the domain in force: its letters, 0 for 00 (a plan by id)
            c = 0 if g.alpha2 == '00' else ord(g.alpha2[0]) * 256 + ord(g.alpha2[1])
            return ['tx_acked', 'reg_chplan', 'reg_country'], [7, 32, c]
        rc, said = self.run_reg(g, ethtool=ethtool)
        self.assertEqual(rc, 0, said)

        def rows(tag):
            with open(os.path.join(self.out, 'regulatory', 'reg_plan_%s.json' % tag)) as f:
                return json.load(f)['rows']['reg_country']
        # before: the box's own FR (0x4652) becomes ZZ; the country chosen and 00's plan by id stay
        self.assertEqual([rows(t) for t in ('before', 'country', 'world')], [0x5a5a, 0x4445, 0])

    def test_no_plan_fixture_has_the_plan_id(self):
        # the plan's ID follows the domain in force (the box's own before and after, the country chosen, 00's plan
        # by id from the EEPROM): each is the adapter's region, so no step writes it, whatever the country row says
        g = RegGenl()
        plan_id = {'FR': 0x2d, 'DE': 0x26, '00': 0x7f}

        def ethtool(ifname):
            c = 0 if g.alpha2 == '00' else ord(g.alpha2[0]) * 256 + ord(g.alpha2[1])
            return ['tx_acked', 'reg_chplan', 'reg_country'], [7, plan_id[g.alpha2], c]
        rc, said = self.run_reg(g, ethtool=ethtool)
        self.assertEqual(rc, 0, said)
        for tag in ('before', 'country', 'repeat', 'world'):
            with open(os.path.join(self.out, 'regulatory', 'reg_plan_%s.json' % tag)) as f:
                self.assertEqual(sorted(json.load(f)['rows']), ['reg_country'], tag)
        self.assertIn('ethtool.reg_chplan x4', said)


IFF_DOWN, IFF_UP = '0x1002\n', '0x1003\n'
# enabled channels' maxima 2000, 2000 and 2300 mBm; the disabled 5500 MHz has a lower one, which must not count
BANDS_TXP = {0: {'freqs': [(2412, False, 2000), (2437, False, 2000)]},
             1: {'freqs': [(5180, False, 2300), (5500, True, 1000)], 'vht': VHT_NO_160}}
INT32_MAX = 0x7fffffff


class TxGenl(FakeGenl):
    """Interface 4 on wiphy 0 (BANDS_TXP) and the driver's TX power as cfg80211_rtw_set_txpower/_get_txpower answer:
    automatic always taken; limited and fixed EINVAL outside -10000..10000 mBm and EOPNOTSUPP without a base power;
    the power in force (BASE at automatic, capped by a limit, the fixed level) on GET_INTERFACE, none without a base.
    UP_AT: the interface comes up (sysfs flags) after that many SET_WIPHY."""

    def __init__(self, root, base=1800, up_at=None, freq=None):
        FakeGenl.__init__(self)
        self.root, self.base, self.up_at, self.request_now = root, base, up_at, (0, None)
        self.freq = freq  # the channel the interface is on (GET_INTERFACE's WIPHY_FREQ), None: on none

    def sets(self):
        out = []
        for cmd, attrs, _ in self.sent:
            if cmd == CMD['NL80211_CMD_SET_WIPHY']:
                got = dict(linux.attrs_of(attrs))
                lvl = got.get(ATTR['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'])
                out.append((struct.unpack('=I', got[ATTR['NL80211_ATTR_WIPHY_TX_POWER_SETTING']])[0],
                            None if lvl is None else struct.unpack('=I', lvl)[0],
                            got.get(ATTR['NL80211_ATTR_IFINDEX'])))
        return out

    def power(self):
        kind, mbm = self.request_now
        if self.base is None:
            return None
        return {0: self.base, 1: min(self.base, mbm or 0), 2: mbm}[kind]

    def set_txpower(self, kind, mbm):
        if kind != 0:
            if mbm is None or not -10000 <= mbm <= 10000:
                return linux.NetlinkError(errno.EINVAL)
            if self.base is None:
                return linux.NetlinkError(errno.EOPNOTSUPP)
        self.request_now = (kind, mbm)
        return None

    def request(self, cmd, attrs=b'', dump=False):
        got = dict(linux.attrs_of(attrs))
        if cmd == CMD['NL80211_CMD_GET_WIPHY'] and dump:
            self.sent.append((cmd, attrs, dump))
            w0 = a('NL80211_ATTR_WIPHY', u32(0)) + a('NL80211_ATTR_WIPHY_NAME', b'phy3\0') + wiphy_bands(BANDS_TXP)
            w1 = a('NL80211_ATTR_WIPHY', u32(1)) + wiphy_bands(BANDS_24_5)  # another driver's
            return [(CMD['NL80211_CMD_NEW_WIPHY'], 1, w0), (CMD['NL80211_CMD_NEW_WIPHY'], 1, w1)], None
        if cmd == CMD['NL80211_CMD_GET_INTERFACE'] and not dump and got.get(ATTR['NL80211_ATTR_IFINDEX']) == u32(4):
            self.sent.append((cmd, attrs, dump))
            p = self.power()
            return [(CMD['NL80211_CMD_NEW_INTERFACE'], 1, a('NL80211_ATTR_IFINDEX', u32(4))
                     + a('NL80211_ATTR_IFNAME', IFX.encode() + b'\0') + a('NL80211_ATTR_WIPHY', u32(0))
                     + a('NL80211_ATTR_MAC', bytes.fromhex('001122334455'))
                     + (a('NL80211_ATTR_WIPHY_FREQ', u32(self.freq)) if self.freq is not None else b'')
                     + (a('NL80211_ATTR_WIPHY_TX_POWER_LEVEL', struct.pack('=i', p)) if p is not None else b''))], None
        if cmd == CMD['NL80211_CMD_SET_WIPHY']:
            self.sent.append((cmd, attrs, dump))
            lvl = got.get(ATTR['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'])
            err = self.set_txpower(struct.unpack('=I', got[ATTR['NL80211_ATTR_WIPHY_TX_POWER_SETTING']])[0],
                                   None if lvl is None else struct.unpack('=i', lvl)[0])
            if self.up_at is not None and len(self.sets()) == self.up_at:
                with open(os.path.join(self.root, 'sys/class/net/%s/flags' % IFX), 'w') as f:
                    f.write(IFF_UP)
            return [], err
        return FakeGenl.request(self, cmd, attrs, dump)


class TxBase(unittest.TestCase):
    """A tree with rtw_api, IFX with FLAGS; KIND is the recorder's flag and its directory under OUT."""
    FLAGS, KIND = IFF_DOWN, 'txpower'

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.join(self.tmp.name, 'root')
        sysfs(self.root)
        self.put('sys/module/8814au/parameters/rtw_api', '1.0\n')
        self.put('sys/class/net/%s/flags' % IFX, self.FLAGS)
        self.out = os.path.join(self.tmp.name, 'out')

    def tearDown(self):
        self.tmp.cleanup()

    def put(self, rel, text):
        with open(os.path.join(self.root, rel), 'w') as f:
            f.write(text)

    def run_txp(self, genl, euid=0, iw=None, extra=()):
        out = io.StringIO()
        try:
            rc = record.main(['--out', self.out, '--' + self.KIND.replace('_', '-'), '--ifname', IFX] + list(extra),
                             genl=genl, fs=RealFS(self.root), stdout=out, euid=euid, iw=iw or (lambda ifname: None))
        except SystemExit as e:
            return e.code, out.getvalue()
        return rc, out.getvalue()

    def load(self, name):
        with open(os.path.join(self.out, self.KIND, name + '.json')) as f:
            return json.load(f)

    def level_of(self, name):
        fx = self.load(name)
        got = dict(linux.attrs_of(bytes.fromhex(fx['replies'][0]['attrs'])))
        lvl = got.get(ATTR['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'])
        return None if lvl is None else struct.unpack('=i', lvl)[0]


class TxPower(TxBase):
    def test_each_setting_its_read_back_and_automatic_put_back(self):
        g = TxGenl(self.root)
        rc, said = self.run_txp(g)
        self.assertEqual(rc, 0, said)
        # limited and fixed at the lowest enabled channel's maximum less 3 dB (2000 - 300), read from the wiphy
        self.assertEqual([s[:2] for s in g.sets()],
                         [(0, None), (1, 1700), (2, 1700), (2, INT32_MAX), (2, 10001), (0, None)])
        self.assertTrue(all(s[2] == u32(4) for s in g.sets()))  # the interface's index, as iface.set_txpower sends
        tags = ('automatic', 'limited', 'fixed', 'fixed_int32_max', 'fixed_10001', 'restore')
        self.assertEqual(sorted(os.listdir(os.path.join(self.out, 'txpower'))), sorted(
            ['set_wiphy_txpower_%s.json' % t for t in tags] + ['get_interface_txpower_%s.json' % t for t in tags]
            + ['get_interface_txpower_before.json', 'iw_txpower.json', 'provenance.json']))
        self.assertEqual([self.level_of('get_interface_txpower_' + t) for t in ('before',) + tags],
                         [1800, 1800, 1700, 1700, 1700, 1700, 1800])
        for t, mbm in (('fixed_int32_max', INT32_MAX), ('fixed_10001', 10001)):
            fx = self.load('set_wiphy_txpower_' + t)
            self.assertEqual(fx['error']['errno_name'], 'EINVAL')
            req = dict(linux.attrs_of(bytes.fromhex(fx['request']['attrs'])))  # the request survives the scrubber
            self.assertEqual((req[ATTR['NL80211_ATTR_WIPHY_TX_POWER_SETTING']], req[ATTR['NL80211_ATTR_WIPHY_TX_POWER_LEVEL']]),
                             (u32(2), u32(mbm)))
        self.assertIsNone(self.load('set_wiphy_txpower_restore')['error'])
        text = json.dumps([self.load('get_interface_txpower_' + t) for t in ('before',) + tags])
        self.assertNotIn(IFX, text)
        self.assertNotIn('001122334455', text)
        prov = self.load('provenance')
        self.assertEqual((prov['srcversion'], prov['rtw_api']), ('0123456789ABCDEF01234567', '1.0'))
        self.assertIn('before 1800 mBm, after the restore 1800 mBm: compared, the same', said)
        self.assertIn('%s stayed down: yes' % IFX, said)

    def test_iw_keeps_only_its_txpower_line_and_a_failed_iw_is_a_failure(self):
        seen = []

        def iw(ifname):
            seen.append(ifname)
            if len(seen) == 3:
                return 1, 'command failed: No such device (-19)\n'
            # the address is built, so that no source line is one
            return 0, ('Interface %s\n\tifindex 4\n\taddr %s\n\ttype monitor\n\twiphy 3\n\ttxpower 18.00 dBm\n'
                       % (IFX, ':'.join(['00', '11', '22', '33', '44', '55'])))
        rc, said = self.run_txp(TxGenl(self.root), iw=iw)
        self.assertEqual(rc, 0, said)
        got = self.load('iw_txpower')
        self.assertEqual(got['lines']['before'], {'rc': 0, 'txpower': 'txpower 18.00 dBm'})
        self.assertEqual(got['lines']['limited'], {'rc': 1, 'txpower': None})
        self.assertEqual(len(got['lines']), 7)
        self.assertNotIn('00:11:22', json.dumps(got))

    def test_no_iw_is_said(self):
        rc, said = self.run_txp(TxGenl(self.root))
        self.assertEqual((rc, self.load('iw_txpower')['lines']), (0, None))

    def test_refused_with_nothing_sent(self):
        def no_set(g):
            self.assertEqual(g.sets(), [])
        g = TxGenl(self.root)
        rc, _ = self.run_txp(g, euid=1000)
        self.assertIn('root', str(rc))
        no_set(g)
        self.put('sys/class/net/%s/flags' % IFX, IFF_UP)
        g = TxGenl(self.root)
        rc, _ = self.run_txp(g)
        self.assertIn('is up', str(rc))
        no_set(g)
        self.put('sys/class/net/%s/flags' % IFX, IFF_DOWN)
        os.remove(os.path.join(self.root, 'sys/module/8814au/parameters/rtw_api'))
        g = TxGenl(self.root)
        rc, _ = self.run_txp(g)
        self.assertIn('rtw_api', str(rc))
        no_set(g)

    def test_an_interface_that_comes_up_stops_the_run_puts_automatic_back_and_exits_4(self):
        g = TxGenl(self.root, up_at=2)
        rc, said = self.run_txp(g)
        self.assertEqual(rc, 4, said)
        self.assertEqual([s[:2] for s in g.sets()], [(0, None), (1, 1700), (0, None)])
        self.assertIn('%s stayed down: NO' % IFX, said)
        self.assertIn('NOT RESTORED', said)

    def test_levels_are_compared_only_when_both_reads_carry_one(self):
        g = TxGenl(self.root, base=None)  # no base power: the driver reports no level, limited and fixed EOPNOTSUPP
        rc, said = self.run_txp(g)
        self.assertEqual(rc, 0, said)
        self.assertEqual(self.load('set_wiphy_txpower_fixed')['error']['errno_name'],
                         errno.errorcode[errno.EOPNOTSUPP])  # the host's name: Linux calls 95 ENOTSUP
        self.assertIn('not compared: the driver reports no level before and after the restore', said)

    def test_a_power_that_does_not_come_back_exits_4(self):
        class Sticky(TxGenl):
            def set_txpower(self, kind, mbm):
                err = TxGenl.set_txpower(self, kind, mbm)
                if kind == 0 and len(self.sets()) > 1:
                    self.base = 1500  # automatic taken, but not the power it had
                return err
        rc, said = self.run_txp(Sticky(self.root))
        self.assertEqual(rc, 4, said)
        self.assertIn('before 1800 mBm, after the restore 1500 mBm', said)
        self.assertIn('NOT RESTORED', said)

    def test_a_driver_that_refuses_automatic_gets_nothing_else(self):
        class NoAuto(TxGenl):
            def set_txpower(self, kind, mbm):
                return linux.NetlinkError(errno.EOPNOTSUPP) if kind == 0 else TxGenl.set_txpower(self, kind, mbm)
        g = NoAuto(self.root)
        rc, said = self.run_txp(g)
        self.assertEqual([s[:2] for s in g.sets()], [(0, None)])
        self.assertIn('automatic', str(rc))
        self.assertIn('nothing else sent', str(rc))

    def test_a_restore_the_driver_refuses_exits_4(self):
        class NoWayBack(TxGenl):
            def set_txpower(self, kind, mbm):
                if kind == 0 and len(self.sets()) > 1:
                    return linux.NetlinkError(errno.EIO)
                return TxGenl.set_txpower(self, kind, mbm)
        rc, said = self.run_txp(NoWayBack(self.root))
        self.assertEqual(rc, 4, said)
        self.assertIn('restore (automatic): EIO', said)


class TxPowerUp(TxBase):
    """--txpower-up --level MBM: the level the kit gives (per path), never above the maximum of the channel an up
    interface is on, read back, automatic back and read back."""
    FLAGS, KIND = IFF_UP, 'txpower_up'

    def run_up(self, genl, euid=0, iw=None, level=1500):
        return self.run_txp(genl, euid=euid, iw=iw, extra=() if level is None else ('--level', str(level)))

    def test_the_level_given_is_read_back_and_automatic_comes_back(self):
        g = TxGenl(self.root, freq=5180)  # 5180 MHz allows 2300 mBm
        rc, said = self.run_up(g, level=1500)
        self.assertEqual(rc, 0, said)
        self.assertEqual([s[:2] for s in g.sets()], [(2, 1500), (0, None)])
        self.assertEqual(sorted(os.listdir(os.path.join(self.out, 'txpower_up'))), sorted(
            ['get_interface_txpower_up_%s.json' % t for t in ('before', 'fixed', 'restore')]
            + ['set_wiphy_txpower_up_%s.json' % t for t in ('fixed', 'restore')] + ['iw_txpower.json', 'provenance.json']))
        self.assertEqual([self.level_of('get_interface_txpower_up_' + t) for t in ('before', 'fixed', 'restore')],
                         [1800, 1500, 1800])
        self.assertIn('read back after fixed 1500 mBm (5180 MHz, maximum 2300 mBm): 1500 mBm', said)
        self.assertIn('before 1800 mBm, after the restore 1800 mBm: compared, the same', said)
        self.assertNotIn('stayed down', said)
        self.assertEqual(self.load('provenance')['txpower_up_level_mbm'], 1500)

    def test_the_channels_maximum_itself_is_taken(self):
        g = TxGenl(self.root, freq=5180)
        rc, said = self.run_up(g, level=2300)
        self.assertEqual(rc, 0, said)
        self.assertEqual([s[:2] for s in g.sets()], [(2, 2300), (0, None)])

    def test_refused_with_nothing_sent(self):
        for g, flags, level, want in ((TxGenl(self.root, freq=5180), IFF_DOWN, 1500, 'is down'),
                                      (TxGenl(self.root), IFF_UP, 1500, 'no channel'),
                                      (TxGenl(self.root, freq=5500), IFF_UP, 1500, 'no maximum'),  # disabled
                                      (TxGenl(self.root, freq=5200), IFF_UP, 1500, 'no maximum'),  # not listed
                                      (TxGenl(self.root, freq=5180), IFF_UP, 2301, 'above')):  # 5180 allows 2300
            self.put('sys/class/net/%s/flags' % IFX, flags)
            rc, _ = self.run_up(g, level=level)
            self.assertIn(want, str(rc))
            self.assertEqual(g.sets(), [])
            self.assertFalse(os.path.exists(os.path.join(self.out, 'txpower_up')))
        rc, _ = self.run_up(TxGenl(self.root, freq=5180), euid=1000)
        self.assertIn('root', str(rc))

    def test_the_level_is_required_and_only_with_txpower_up(self):
        g = TxGenl(self.root, freq=5180)
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, _ = self.run_up(g, level=None)
        self.assertEqual(rc, 2)
        self.assertIn('--level', err.getvalue())
        self.KIND = 'txpower'
        self.put('sys/class/net/%s/flags' % IFX, IFF_DOWN)
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc, _ = self.run_txp(g, extra=('--level', '1500'))
        self.assertEqual(rc, 2)
        self.assertIn('--level', err.getvalue())
        self.assertEqual(g.sent, [])

    def test_no_level_read_back_is_said_and_not_compared(self):
        g = TxGenl(self.root, base=None, freq=5180)
        rc, said = self.run_up(g)
        self.assertEqual(rc, 0, said)
        self.assertEqual([s[:2] for s in g.sets()], [(2, 1500), (0, None)])
        self.assertIn('2300 mBm): none', said)
        self.assertIn('not compared', said)

    def test_a_restore_the_driver_refuses_exits_4(self):
        class NoWayBack(TxGenl):
            def set_txpower(self, kind, mbm):
                return linux.NetlinkError(errno.EIO) if kind == 0 else TxGenl.set_txpower(self, kind, mbm)
        rc, said = self.run_up(NoWayBack(self.root, freq=5180))
        self.assertEqual(rc, 4, said)
        self.assertIn('restore (automatic): EIO', said)
        self.assertIn('NOT RESTORED', said)


class WriteJson(unittest.TestCase):
    """The recorder runs as root and writes into a directory it may not own: a name planted there never redirects a
    write, and what it writes is readable by its owner only."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = self.tmp.name
        self.victim = os.path.join(self.d, 'victim')
        with open(self.victim, 'w') as f:
            f.write('ORIGINAL\n')
        self.path = os.path.join(self.d, 'get_wiphy.json')

    def tearDown(self):
        self.tmp.cleanup()

    def victim_kept(self):
        with open(self.victim) as f:
            self.assertEqual(f.read(), 'ORIGINAL\n')

    def written(self):
        self.assertFalse(os.path.islink(self.path))
        with open(self.path) as f:
            self.assertEqual(json.load(f), {'x': 1})
        self.assertEqual(os.stat(self.path).st_mode & 0o777, 0o600)
        self.assertEqual(sorted(os.listdir(self.d)), ['get_wiphy.json', 'victim'])

    def test_a_planted_link_at_the_old_temporary_name_is_never_written_through(self):
        os.symlink(self.victim, self.path + '.tmp')
        record.write_json(self.d, 'get_wiphy.json', {'x': 1})
        self.victim_kept()
        os.unlink(self.path + '.tmp')
        self.written()

    def test_a_planted_link_at_the_fixture_s_name_is_replaced_not_followed(self):
        os.symlink(self.victim, self.path)
        record.write_json(self.d, 'get_wiphy.json', {'x': 1})
        self.victim_kept()
        self.written()

    def test_a_write_that_fails_leaves_nothing_behind(self):
        with self.assertRaises(TypeError):
            record.write_json(self.d, 'get_wiphy.json', {'x': object()})
        self.assertEqual(os.listdir(self.d), ['victim'])
        # and one that fails once its temporary file is made (a directory holds the name): that file goes too
        os.makedirs(os.path.join(self.path, 'in'))
        with self.assertRaises(OSError):
            record.write_json(self.d, 'get_wiphy.json', {'x': 1})
        self.assertEqual(sorted(os.listdir(self.d)), ['get_wiphy.json', 'victim'])

    def test_a_link_planted_for_a_directory_is_refused_never_written_through(self):
        # the directories below the one the user named (ethtool/, files/, regulatory/ ...) are the recorder's: a
        # link planted for one, to a directory or to a file, stops the write with nothing written anywhere
        elsewhere = os.path.join(self.d, 'elsewhere')
        os.mkdir(elsewhere)
        for sub, to in (('ethtool', elsewhere), ('files', self.victim)):
            os.symlink(to, os.path.join(self.d, sub))
            with self.assertRaises(SystemExit) as e:
                record.write_json(self.d, sub + '/x.json', {'x': 1})
            self.assertIn(os.path.join(self.d, sub), str(e.exception.code))
        self.assertEqual(os.listdir(elsewhere), [])
        self.victim_kept()

    def test_a_file_planted_for_a_directory_is_refused(self):
        with open(os.path.join(self.d, 'regulatory'), 'w') as f:
            f.write('x')
        with self.assertRaises(SystemExit):
            record.write_json(self.d, 'regulatory/get_reg_before.json', {'x': 1})

    def test_the_directories_below_are_made_when_missing(self):
        record.write_json(self.d, 'regulatory/deeper/get_reg_before.json', {'x': 1})
        p = os.path.join(self.d, 'regulatory', 'deeper', 'get_reg_before.json')
        self.assertFalse(os.path.islink(os.path.join(self.d, 'regulatory')))
        with open(p) as f:
            self.assertEqual(json.load(f), {'x': 1})
        self.assertEqual(os.stat(p).st_mode & 0o777, 0o600)
        self.assertEqual(os.listdir(os.path.dirname(p)), ['get_reg_before.json'])

    def test_the_recorder_writes_nothing_through_a_link_planted_under_out(self):
        root = os.path.join(self.d, 'root')
        sysfs(root)
        out, elsewhere = os.path.join(self.d, 'out'), os.path.join(self.d, 'elsewhere')
        os.makedirs(out)
        os.mkdir(elsewhere)
        os.symlink(elsewhere, os.path.join(out, 'files'))
        with self.assertRaises(SystemExit):
            record.main(['--out', out, '--golden', os.path.join(self.d, 'g.json')], genl=FakeGenl(),
                        fs=RealFS(root), stdout=io.StringIO(), ethtool=lambda ifname: (['tx_acked'], [1]))
        self.assertEqual(os.listdir(elsewhere), [])

    def test_out_moved_between_two_writes_takes_no_write_to_a_link_at_its_name(self):
        # OUT is opened once: whoever owns the directory it sits in can rename it and plant a link at its name between
        # two fixtures, and every later fixture still goes to the directory opened, none through the link
        root = os.path.join(self.d, 'root')
        sysfs(root)
        out, elsewhere = os.path.join(self.d, 'out'), os.path.join(self.d, 'elsewhere')
        os.mkdir(elsewhere)
        real, calls = record.write_json, []

        def swap_after_first(top, rel, obj, *rest, **kw):
            real(top, rel, obj, *rest, **kw)
            calls.append(rel)
            if len(calls) == 1:
                os.rename(out, out + '.moved')
                os.symlink(elsewhere, out)

        record.write_json = swap_after_first
        try:
            rc = record.main(['--out', out, '--golden', os.path.join(self.d, 'g.json')], genl=FakeGenl(),
                             fs=RealFS(root), stdout=io.StringIO(), ethtool=lambda ifname: (['tx_acked'], [1]))
        finally:
            record.write_json = real
        self.assertEqual(rc, 0)
        self.assertGreater(len(calls), 2)
        self.assertEqual(os.listdir(elsewhere), [])
        self.assertIn('files', os.listdir(out + '.moved'))

    def test_a_link_named_as_out_is_refused_with_nothing_written(self):
        # OUT's own name is opened without following a link: whoever owns the directory it sits in can plant one at
        # that name, to a directory or to nothing, before the recorder (as root) starts. Nothing is written through
        # it, nothing is made at its target, and the golden is not written either. A trailing slash or '/.' on the
        # name (either makes the kernel follow the link) changes none of it
        root = os.path.join(self.d, 'root')
        sysfs(root)
        out, elsewhere = os.path.join(self.d, 'out'), os.path.join(self.d, 'elsewhere')
        os.mkdir(elsewhere)
        for to, named in ((elsewhere, out), (elsewhere, out + '/'), (elsewhere, out + '//'),
                          (elsewhere, out + '/.'), (elsewhere, out + '/./'), (elsewhere, out + '/.//.'),
                          (os.path.join(self.d, 'nothing'), out), (os.path.join(self.d, 'nothing'), out + '/.')):
            os.symlink(to, out)
            with self.assertRaises(SystemExit) as e:
                record.main(['--out', named, '--golden', os.path.join(self.d, 'g.json')], genl=FakeGenl(),
                            fs=RealFS(root), stdout=io.StringIO(), ethtool=lambda ifname: (['tx_acked'], [1]))
            self.assertIn(out, str(e.exception.code))
            self.assertIn('nothing written', str(e.exception.code))
            self.assertEqual(os.listdir(elsewhere), [])
            self.assertFalse(os.path.exists(os.path.join(self.d, 'nothing')))
            self.assertFalse(os.path.exists(os.path.join(self.d, 'g.json')))
            os.unlink(out)

    def test_out_ending_in_dotdot_is_refused(self):
        # X/.. names the directory above wherever X leads: a link planted at X takes it anywhere, and O_NOFOLLOW
        # never applies to '..'. Refused as named, a link at X or not, with nothing written and nothing made
        root = os.path.join(self.d, 'root')
        sysfs(root)
        x, elsewhere = os.path.join(self.d, 'x'), os.path.join(self.d, 'elsewhere')
        os.makedirs(os.path.join(elsewhere, 'inner'))
        os.symlink(os.path.join(elsewhere, 'inner'), x)
        for named in (x + '/..', x + '/../', x + '/..//.', os.path.join(self.d, 'plain', '..')):
            with self.assertRaises(SystemExit) as e:
                record.main(['--out', named, '--golden', os.path.join(self.d, 'g.json')], genl=FakeGenl(),
                            fs=RealFS(root), stdout=io.StringIO(), ethtool=lambda ifname: (['tx_acked'], [1]))
            self.assertIn('..', str(e.exception.code), named)
            self.assertIn('nothing written', str(e.exception.code), named)
            self.assertEqual(os.listdir(elsewhere), ['inner'], named)
            self.assertEqual(os.listdir(os.path.join(elsewhere, 'inner')), [], named)
            self.assertFalse(os.path.exists(os.path.join(self.d, 'plain')), named)
            self.assertFalse(os.path.exists(os.path.join(self.d, 'g.json')), named)

    def test_an_empty_out_is_refused_not_taken_as_the_root(self):
        # dropping the trailing slashes of '' must not leave '/': a root recorder would write there
        root = os.path.join(self.d, 'root')
        sysfs(root)
        with self.assertRaises(SystemExit) as e:
            record.main(['--out', '', '--golden', os.path.join(self.d, 'g.json')], genl=FakeGenl(),
                        fs=RealFS(root), stdout=io.StringIO(), ethtool=lambda ifname: (['tx_acked'], [1]))
        self.assertIn('nothing written', str(e.exception.code))
        self.assertFalse(os.path.exists(os.path.join(self.d, 'g.json')))

    def test_out_named_with_a_trailing_slash_is_made_and_written(self):
        root = os.path.join(self.d, 'root')
        sysfs(root)
        out = os.path.join(self.d, 'new', 'out')
        rc = record.main(['--out', out + '/', '--golden', os.path.join(self.d, 'g.json')], genl=FakeGenl(),
                         fs=RealFS(root), stdout=io.StringIO(), ethtool=lambda ifname: (['tx_acked'], [1]))
        self.assertEqual(rc, 0)
        self.assertFalse(os.path.islink(out))
        self.assertIn('files', os.listdir(out))

    def test_every_write_below_out_goes_through_the_fd_opened_once(self):
        # the regulatory and txpower writes too: main never names OUT by its path to write_json
        src = inspect.getsource(record.main)
        self.assertNotIn('write_json(a.out', src)
        self.assertEqual(src.count('_open_out(a.out)'), 1)
        self.assertNotIn('os.open(a.out', src)


# The two patterns of the recorder that see outside text (the --out name on the command line, iw's output) take
# time linear in it: each is held to what the pattern it replaced gave, on every short input of its alphabet or a
# seeded corpus, and timed on the input that made the old one exponential or quadratic.
OLD_TRAILING = r'(/+\.?)+$'
OLD_IW_TXPOWER = r'^\s*(txpower -?\d+\.\d{2} dBm)\s*$'


def test_the_out_name_drops_its_trailing_slashes_and_dots_as_the_pattern_did():
    import itertools
    import re
    for n in range(9):
        for chars in itertools.product('/.a', repeat=n):
            path = ''.join(chars)
            assert record._named(path) == (re.sub(OLD_TRAILING, '', path) or path[:1]), path


def test_the_out_name_is_cut_in_time_linear_in_it():
    import time
    for path in ('/' * 200000 + 'x', '/.' * 100000 + 'x', 'a' + '/' * 200000, 'a' + '/.' * 100000):
        t0 = time.perf_counter()
        named = record._named(path)
        assert time.perf_counter() - t0 < 0.5, len(path)       # the pattern took 0.4 s at 23 slashes, 4x per 2
        assert named == (path if path.endswith('x') else 'a')


def test_the_iw_txpower_line_is_found_as_the_pattern_found_it():
    import random
    import re
    old = re.compile(OLD_IW_TXPOWER, re.M)
    rnd = random.Random(20261226)
    parts = ['txpower 3.00 dBm', 'txpower -1.50 dBm', 'txpower 3.0 dBm', ' ', '\t', '\n', '\r', '\x85', ' ',
             'x', 'Interface wlan0', '\ttxpower 20.00 dBm']
    for _ in range(20000):
        text = ''.join(rnd.choice(parts) for _ in range(rnd.randrange(12)))
        a, b = old.search(text), record.IW_TXPOWER.search(text)
        assert (a and a.group(1)) == (b and b.group(1)), repr(text)


def test_the_iw_txpower_line_is_found_in_time_linear_in_the_output():
    import time
    for text in ('\n' * 200000, ' \n' * 100000, '\n' * 200000 + 'txpower 3.00 dBm', ' ' * 200000):
        t0 = time.perf_counter()
        record.IW_TXPOWER.search(text)
        assert time.perf_counter() - t0 < 0.5, len(text)     # the pattern took 1 s at 20000 newlines, quadratic


if __name__ == '__main__':
    unittest.main()
