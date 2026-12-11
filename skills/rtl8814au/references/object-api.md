<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Object API

Python objects instead of envelopes: which method runs which op, arguments, `Reply`, and the exception classes.

Parent skill: rtl8814au

The package carries one typed method per op this build implements, generated from the catalog by
`tools/api-manifest/objgen.py` (rule C11 of `make check` keeps the two equal). Every method runs `rtl8814au.call`, so its checks, refusals and dry runs are
exactly the command line's.

```python
import rtl8814au

for iface in rtl8814au.interfaces():           # iface.list, as Interface objects
    print(iface, iface.info()["iftype"])

wlan1 = rtl8814au.Interface("wlan1")
wlan1.link.set_state(False, allow="disruptive")  # a disruptive op runs only with allow
wlan1.set_type("monitor", allow="disruptive")
wlan1.link.set_state(True, allow="disruptive")
caps = rtl8814au.Adapter("phy0").capabilities()  # what this adapter offers now
free = [f for b in caps["bands"].values() for f in b["freqs"]
        if f not in b["disabled"] and str(f) not in b["flags"]]
freq = free[0]                                   # a frequency taken from the answer (20 MHz by default)
r = wlan1.set_channel(freq, dry_run=True)
print(r.would_send)                              # the request it would send; nothing was sent
r = wlan1.set_channel(freq)
print(r["freq"], r.changed, r.previous)
print(wlan1.counters.read()["counters"])
print(caps["iftypes"])
```

## Which method runs which op

One rule, with no exceptions:

- An op that takes `ifname` is a method of `Interface(ifname)`. A `monitor.*` op that takes `ifname` is a
  method of `Monitor(ifname)`, also reached as `Interface(ifname).monitor`. An op that takes `adapter` is a
  method of `Adapter(ref)`, where `ref` is a phy name or the name of one of the adapter's interfaces.
- An op of the object's own group is a method named by its verb (`iface.set_channel` is
  `Interface.set_channel`). An op of another group sits under its group's name (`counters.read` is
  `Interface.counters.read`, `link.set_state` is `Interface.link.set_state`, `iface.add_monitor` is
  `Adapter.iface.add_monitor`). A verb that is a Python keyword gets a trailing underscore (`iface.del` is
  `Interface.del_`).
- Every op is also on the client, under its group, with every parameter explicit:
  `rtl8814au.client().iface.set_channel("wlan1", freq)`. The ops that take no interface or adapter
  (`driver.identity`, `ops.list`, `params.read`, ...) are only there: `rtl8814au.client().driver.identity()`.
- The Python column of [operations.md](operations.md), and each `op-*.md`, name the method of every op. An op
  marked `pending` has no method yet (nor a tool): the catalog lists it ahead of this build's code.

## Arguments, results, errors

Arguments: required parameters are positional, in catalog order; optional ones are keyword-only. An optional
parameter with a catalog default takes that default; one without a default that you leave out (or pass as
`None`) is left out of the request. Every method also takes `timeout_ms`, the deadline of that one call (the
client's when omitted: 30000 ms by default); a long op needs a longer one. A write op takes `dry_run=True`. A
`disruptive`, `transmit` or `persistent` op runs only with `allow` set to its class, for example
`allow="disruptive"` (a list of classes works too); a dry run needs none.

Results: a method returns a `Reply`, which is the [envelope](envelope.md)'s `result` as a dict, with the rest of the envelope
as attributes: `changed`, `previous`, `warnings`, `api`, `dry_run`, `would_send`, and `envelope` itself.

Errors: an error envelope raises an exception. Each code of [error-codes.md](error-codes.md) has its own class,
named by the code in CamelCase (`wrong_state` raises `rtl8814au.WrongState`, `not_found` raises
`rtl8814au.NotFound`), and every class is a subclass of `rtl8814au.Rtl8814auError`. The exception carries the
error's fields (`code`, `message`, `errno`, `extack`, `hint`, `retryable`, `transport`) and the whole
`envelope`. Branch on the class or on `code`, never on the text.

```python
try:
    rtl8814au.Interface("wlan1").set_channel(freq)
except rtl8814au.WrongState as e:  # wlan1 is not a monitor interface; nothing was sent
    print(e.hint)                  # names iface.set_type
```

A `rtl8814au.Client` sets the timeout (`timeout_ms`) and strict mode (`strict`) of every op it runs; objects
take it as `client=`, and its `call(op, args)` returns the envelope. Each method's docstring
(`help(rtl8814au.Interface.set_channel)`) holds the op's summary, parameters, safety class, preconditions, the
errors it can raise and the catalog's examples.

Envelopes instead, which never raise: `rtl8814au.call("iface.info", {"ifname": "wlan1"})` returns the
envelope as a dict ([cli.md](cli.md)).
