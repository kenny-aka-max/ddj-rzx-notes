# Network protocol (USB-network link)

The i.MX6 side of the unit (see
[`hardware-overview.md`](hardware-overview.md)) enumerates to the
host PC as a USB network/Ethernet-class device. Once connected, it
sits on a small private subnet with the PC (observed as
`192.168.110.1` for the controller and a PC-assigned address on the
same `/24` for the host - your addressing may differ).

## Device discovery: `PDJ-Netsearch`

Shortly after the link comes up, and periodically afterward, both the
controller and any DJ software connected to it exchange **UDP
broadcast** packets on **port 45123**, sent to the subnet's broadcast
address. The payload is a short, NUL-padded ASCII string of the form:

```
PDJ-Netsearch:<device-name>
```

The controller announces itself with its own product name; software
on the PC side announces itself with its own identifying string in
the same field (observed: a legacy/compatibility identifier rather
than the actual application name, used for interoperating with
software expecting a specific Pioneer host). This looks like Pioneer
DJ's own device-discovery beacon for this product line - broadly the
same idea as their public "Pro DJ Link" announcement protocol used on
other gear, just a product-specific variant here. Any third-party
tool wanting the controller to recognize it as a legitimate host
should probably emit a packet in this form.

## Per-screen image streaming: ports 45123-45128

When (and only when) a connected application is actively driving the
unit's on-screen content, TCP ports open on the controller in the
`45123`-`45128` range - one per physical screen/zone (only three of
these, `45123`/`45124`/`45125`, are used in practice by official
software; see below). (Port `45123` is shared: it's the same port
number used for the UDP discovery beacon above, used for an unrelated
TCP service here - the two don't conflict because they're different
transport protocols.)

They do **not** exist at all until a host application is actively
driving the screens - with nothing connected and driving content, all
six ports are closed. Once open, they accept a TCP connection but
**send nothing unprompted** - the connecting PC is expected to push
rendered image data in, not request it. Traffic is **event/change-
driven, not a continuous video stream** - nothing is sent while the
on-screen content is held static.

**The exact wire format - which port maps to which screen, the
message framing, and the full session handshake needed to drive the
screens independently of the official software - is fully documented
in [`screen-protocol.md`](screen-protocol.md), confirmed against real
hardware and independently reimplemented twice.**

## Other observed network behavior

A full port scan (TCP 1-65535 and UDP 1-65535) with no DJ software
driving the screens found no other open ports; the three ports used
by the official PC-side firmware updater utility are a separate,
unrelated TCP conversation only used during a firmware update and not
relevant to normal operation.
