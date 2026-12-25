# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The part of Kismet's REST API the examples use, over the standard library's HTTP client.

Checked against Kismet release tag kismet-2026-10-R1 (datasourcetracker.cc, kis_net_beast_httpd.cc):

  GET  /datasource/all_sources.json                        every source, one map each
  POST /datasource/by-uuid/<uuid>/set_channel.cmd          {"channel": "2437"}: lock the source to one channel,
                                                           which also stops its hopping
  POST /datasource/by-uuid/<uuid>/set_hop.cmd              hop again over the channel list the source already holds
  GET  /datasource/pcap/by-uuid/<uuid>/packets.pcapng      a pcapng stream of the packets of the source

A route registered with the extension "cmd" answers only a path that ends in .cmd. A POST body is either
application/json or a form whose `json` field holds the document; this module sends the form, which older
releases also read. The login is a session token (cookie KISMET=<token>; Kismet's web UI shows it as an API key) or
a user and password (HTTP Basic), taken from the environment, never from this file:

  KISMET_URL       default http://127.0.0.1:2501
  KISMET_TOKEN     the session token, or
  KISMET_USER and KISMET_PASSWORD

The PyPI package kismet-rest is not used: its last release is from 2020.
"""
import base64
import json
import urllib.error
import urllib.parse
import urllib.request

DEFAULT_URL = 'http://127.0.0.1:2501'
_P = 'kismet.datasource.'


class KismetError(Exception):
    """Kismet could not be reached, refused the login, or answered with an error status."""


class Kismet(object):
    def __init__(self, url=DEFAULT_URL, token=None, user=None, password=None, timeout=10):
        self.url = url.rstrip('/')
        self.token = token
        self.user = user
        self.password = password
        self.timeout = timeout

    @classmethod
    def from_env(cls, env):
        """A client from KISMET_URL and the login the environment holds."""
        token = env.get('KISMET_TOKEN')
        user, password = env.get('KISMET_USER'), env.get('KISMET_PASSWORD')
        if not token and not (user and password):
            raise KismetError('no Kismet login: set KISMET_TOKEN, or KISMET_USER and KISMET_PASSWORD')
        return cls(env.get('KISMET_URL') or DEFAULT_URL, token, user, password)

    def headers(self):
        if self.token:
            return {'Cookie': 'KISMET=' + self.token}
        raw = ('%s:%s' % (self.user, self.password)).encode()
        return {'Authorization': 'Basic ' + base64.b64encode(raw).decode()}

    def _open(self, path, form=None):
        data = None
        headers = self.headers()
        if form is not None:
            data = urllib.parse.urlencode({'json': json.dumps(form)}).encode()
            headers['Content-Type'] = 'application/x-www-form-urlencoded'
        request = urllib.request.Request(self.url + path, data=data, headers=headers,
                                         method='POST' if form is not None else 'GET')
        try:
            return urllib.request.urlopen(request, timeout=self.timeout)
        except urllib.error.HTTPError as e:
            raise KismetError('Kismet answered %d for %s' % (e.code, path)) from None
        except (urllib.error.URLError, OSError) as e:
            raise KismetError('cannot reach Kismet at %s: %s' % (self.url, e)) from None

    def sources(self):
        """Every datasource Kismet holds, as its maps (keys kismet.datasource.*)."""
        with self._open('/datasource/all_sources.json') as r:
            return json.loads(r.read().decode())

    def lock_channel(self, uuid, channel):
        """Lock the source to CHANNEL (a string in Kismet's syntax: a channel number, or a frequency in MHz) and
        stop its hopping."""
        with self._open('/datasource/by-uuid/%s/set_channel.cmd' % uuid, {'channel': str(channel)}) as r:
            return json.loads(r.read().decode())

    def hop(self, uuid):
        """Let the source hop again over the channel list it already holds."""
        with self._open('/datasource/by-uuid/%s/set_hop.cmd' % uuid, {}) as r:
            return json.loads(r.read().decode())

    def pcap_head(self, uuid, nbytes):
        """The first NBYTES of the pcapng stream of the source (the stream is closed after that)."""
        with self._open('/datasource/pcap/by-uuid/%s/packets.pcapng' % uuid) as r:
            return r.read(nbytes)


def source_on(sources, ifname):
    """The running source opened on IFNAME (as the interface Kismet was given, or the one it captures on), or None.
    A source that is not running holds nothing."""
    for s in sources:
        if s.get(_P + 'running') and ifname in (s.get(_P + 'interface'), s.get(_P + 'capture_interface')):
            return s
    return None


def field(source, name, default=None):
    return source.get(_P + name, default)


def hopping(source):
    """Whether the source is changing channels now (running, not paused, hopping)."""
    return bool(field(source, 'running') and not field(source, 'paused') and field(source, 'hopping'))
