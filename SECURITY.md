# Security policy

## Reporting a vulnerability

Report a suspected vulnerability privately: open this repository's **Security** tab and choose
**Report a vulnerability**, or go straight to
<https://github.com/Andrei-Dr/8814au/security/advisories/new>.

Do not open a public issue for it, and do not post the details in a pull request, until a release with the
fix is out.

This driver runs in the kernel and parses frames from anyone in radio range, so all of these are in scope:

- memory safety: a read or write outside a buffer, a use after free, a double free;
- traffic accepted or sent without the keys it needs, or a key used where it does not belong;
- a frame from a sender that has not authenticated changing the state of a link;
- a transmission that the regulatory channel plan in force does not allow;
- anything a local program without privileges can do through the driver's interfaces.

A useful report names the release tag or commit, the kernel version and architecture, the adapter, the
interface mode (station, access point, monitor), what you observed (kernel log, a capture if you have one) and
how to reproduce it. A proof of concept helps and is not required.

## What happens next

1. The report is answered in the private advisory thread. Questions and the fix are discussed there.
2. The fix is developed in private, tested on hardware and shipped in a tagged release.
3. The advisory is published with that release. The release notes say what the flaw was, who could reach it,
   in which builds and since when. They do not give steps to reproduce it. Reporters are credited unless they
   ask not to be.

## Supported versions

Fixes land on `main` and ship in the next tagged release. Only the latest release is supported: older tags get
no backports.
