<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Examples: first calls

The discovery calls of a session as ops and args, then on the CLI, with Python objects, and with envelopes.

Parent skill: rtl8814au

The calls, in order (what each answer tells you: [discovery.md](discovery.md)):

- op `driver.identity`: is 8814au loaded, which build, does its `rtw_api` match the SDK;
- op `driver.doctor`: what this process may do here;
- op `ops.list`, args `{"available_only": true}`: the ops available now, and why the others are not;
- op `iface.list`: this driver's interfaces;
- op `monitor.profile`, args `{"ifname": "wlan1"}`.

On the CLI each line prints one envelope; `ok` says whether it worked.

CLI:

```sh
python -m rtl8814au driver.identity       # is 8814au loaded, which build, does its rtw_api match the SDK
python -m rtl8814au driver.doctor         # what this process may do here
python -m rtl8814au ops --available       # the ops available now, and why the others are not
python -m rtl8814au iface.list            # this driver's interfaces
python -m rtl8814au monitor.profile --args '{"ifname": "wlan1"}'
```

The same from Python, with objects. Each method returns the op's result, and a refusal raises the error class
of its code.

Python:

```python
import rtl8814au

print(rtl8814au.client().driver.identity())
print(rtl8814au.client().ops.list(available_only=True))
for iface in rtl8814au.interfaces():
    print(iface.info())
    print(iface.monitor.profile())
```

Or with envelopes, which never raise.

Python:

```python
import rtl8814au

r = rtl8814au.call("iface.info", {"ifname": "wlan1"})
if r["ok"]:
    print(r["result"])
else:
    print(r["error"]["code"], r["error"]["hint"])
```

Every op's own examples, each a recorded run with its answer, are in its `op-*.md` (see [index.md](index.md)).
