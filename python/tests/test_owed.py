# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""tests/owed.json: the answers the fake still models, each with what to record. The list may only shrink."""
import json
import os

import pytest

import fake
from rtl8814au import ops
from rtl8814au.manifest import load

M = load()
HERE = os.path.dirname(os.path.abspath(__file__))
# The modeled answers as of the first recordings. An id leaves this set when its recording lands; one is never
# added here without a review saying why no recording can cover it.
# (write_ack and files_links_stats were split into one id per modeled answer)
# get_interface_by_ifindex, get_interface_station, get_interface_vif and new_interface_ebusy left with the second
# recording session, which records each of them.
# packet_ring came with monitor.sample reaching its packet socket through the transport: the conformance cases run
# the op over the fake, and no capture is recorded yet. Its model is the capture engine's own test kernel (the
# uAPI's ring rules) hearing nothing, so no frame is invented; the recording is owed to the recorder's owner.
PINNED = {'get_interface_enodev', 'get_interface_channel', 'get_interface_no_channel', 'wiphy_variant',
          'foreign_wiphy', 'write_ack_set_interface', 'write_ack_set_channel', 'write_ack_new_interface',
          'write_ack_del_interface', 'write_eperm', 'files', 'link_state', 'ethtool_values', 'fcsfail_gauges',
          'packet_ring',
          # station.link: GET_STATION of the AP by its BSSID, the doit `iw link` sends (the driver registers its
          # dump only with CONFIG_AP_MODE); no station was linked when the fixtures were recorded
          'station_get',
          # the recorder reads no driver information (ETHTOOL_GDRVINFO), and the recorded module reported no
          # firmware in it: driver.identity's firmware is tested over the answer fake.py models
          'ethtool_drvinfo',
          # the regulatory ops (reg.get, reg.set): no GET_REG recording yet; the recorder is asked for one
          'get_reg', 'req_set_reg',
          # iface.set_txpower: a write; recorded only by its conformance case, which needs a module with rtw_api
          'set_wiphy_txpower',
          # params.set: a sysfs write; recorded only by its conformance case, which needs a module with rtw_api
          'sysfs_param_write',
          # reg.get, reg.set: the channel plan rows of a module with the driver's user-hint change (not on the recorded
          # module); recorded by the reg.set conformance case on such a module
          'reg_plan_rows',
          # added in review: the second session's interface reply carries no TX power level, so the set_txpower tests
          # model a driver that knows a base power (fake.MODELED_BASE_MBM) until a reply carrying one is recorded
          'base_tx_power',
          # added in review: no two adapters of this driver were ever present to record, so the ops that choose an
          # adapter are tested over a second one derived from the recorded one (fake.with_second_adapter)
          'second_adapter',
          # added in review: a recording keeps no channel's flags, maximum power or DFS state (they name the region
          # the recorder ran in, so the scrubber drops them); the tests that need them use fake.synthetic_channels
          'channel_regulatory',
          # added in review: no station was linked when the fixtures were recorded, so station.list is tested over
          # the dump fake.with_stations models (the STA_INFO a test gives) until a joined station's dump is recorded
          'station_dump',
          # added in review: no scan had run when the fixtures were recorded (and a real scan names the networks
          # around the recorder), so scan.results is tested over the dump fake.with_bsses models
          'scan_dump',
          # added in review: no power save exchange was recorded, so iface.set_power_save and iface.info's
          # power_save are tested over the state nl80211.c keeps (wdev->ps) as fake.py models it
          'power_save',
          # added in review: no address change was recorded (it would put the recorder's own address in the
          # fixtures), so iface.set_mac is tested over the exchange fake.set_address models
          'set_mac',
          # added in review: no scan was recorded (its results name the networks around the recorder, and an active
          # scan transmits), so scan.run is tested over the trigger and scan events fake.with_scan models
          'scan_run',
          # adapter.set_wiphy_params: a write recorded only by its conformance case, on a module with rtw_api 1.5
          'wiphy_params',
          # iface.set_bitrates: no rate mask was recorded, and the recording predates the typing of the bands' rates
          'band_rates', 'tx_bitrate_mask',
          # monitor.inject: no AF_PACKET send is recorded yet; the model is the real sending loop
          # (transport_linux.run_inject) over a scripted kernel that accepts what the world does not fail, so no
          # kernel answer is invented; the recording is owed to the recorder's owner
          'packet_inject',
          # added in review: the ops that drive wpa_supplicant and hostapd (sta.*, ap.status) run over a modeled
          # control interface (tests/wpamodel.py) until a session with the daemons on the rig is recorded
          'wpa_ctrl',
          # added in review: no nl80211 multicast datagram was ever recorded (a connect names the network the
          # recorder joined), so events.watch is tested over the datagrams and overruns fake.with_events models
          'events_watch',
          # added in review: iface.send_frame. The recording predates the map's typing of the wiphy's TX frame
          # types (a dump re-recorded replaces mgmt_frame_types), and no recording session sends a frame, so the
          # frame transmit exchange and its TX status are modeled (mgmt_tx)
          'mgmt_frame_types', 'mgmt_tx'}


def owed():
    with open(os.path.join(HERE, 'owed.json'), encoding='utf-8') as f:
        return json.load(f)['owed']


def test_the_list_only_shrinks():
    ids = [x['id'] for x in owed()]
    assert len(ids) == len(set(ids))
    assert set(ids) <= PINNED, set(ids) - PINNED


def test_each_entry_says_what_it_models_and_what_to_record():
    for x in owed():
        assert sorted(x) == ['id', 'models', 'record'] and x['models'] and x['record'], x


def test_an_answer_neither_recorded_nor_owed_fails():
    with pytest.raises(AssertionError, match='owed.json has no'):
        fake.FakeTransport().model('get_scan')


def test_the_recorded_adapter_reads_with_nothing_modeled_in_nl80211():
    t = fake.FakeTransport()
    c = ops.Caller(M, ops.REGISTRY, t)
    for op, args in (('adapter.list', {}), ('adapter.capabilities', {'adapter': 'phy0'}),
                     ('iface.list', {'adapter': 'phy0'})):
        assert c.call(op, args)['ok'] is True, op
    # the other driver's wiphy is in every dump (foreign_wiphy); the rest came from recordings
    assert t.modeled <= {'files', 'foreign_wiphy'}, t.modeled


def test_a_station_and_the_vif_are_recorded():
    for w in (fake.world(iftype='station'), fake.world(with_vif=True)):
        t = fake.FakeTransport(w)
        assert ops.Caller(M, ops.REGISTRY, t).call('iface.list', {})['ok'] is True
        assert t.modeled <= {'files', 'foreign_wiphy'}, t.modeled


def test_the_modeled_base_power_goes_once_a_reply_carries_one():
    """Fails closed: when the recorded interface reply carries a TX power level, the base power is no longer
    modeled and its owed entry must go."""
    ids = [x['id'] for x in owed()]
    assert ('base_tx_power' in ids) == (fake.RECORDED_POWER is None)
