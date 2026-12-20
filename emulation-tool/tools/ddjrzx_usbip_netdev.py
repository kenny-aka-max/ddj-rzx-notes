#!/usr/bin/env python3
"""USB/IP virtual DDJ-RZX USBLAN network device (2b73:000f) + L2 bridge.

Option B (findings 149/150/151): expose the i.MX6's real USB-Ethernet
identity to Windows instead of faking the "DDJ-RZX" adapter inside
rekordbox 6.  On the real unit the i.MX6 Linux initramfs loads the stock
kernel Ethernet gadget (decrypted/initramfs_extracted/nc.sh):

    insmod /lib/modules/g_ether.ko 'idVendor=0x2b73 idProduct=0x000f
        iManufacturer="Pioneer DJ Corporation"
        iProduct="DDJ-RZX USBLAN"'
    ifconfig usb0 192.168.110.1 netmask 255.255.255.0 up
    /etc/rc.d/init.d/dhcpd start

The Windows registry entry left by the real hardware
(Enum\\USB\\VID_2B73&PID_000F\\9&8ea26a&0&2) shows:
    HardwareID    USB\\VID_2B73&PID_000F&REV_0319
    CompatibleIDs USB\\COMPAT_VID_2B73&Class_02&SubClass_06&Prot_00  (CDC-ECM)
    OriginalConfigurationValue = 1
    driver oem63.inf -> ddjrzxblan.sys (Belcarra USBLAN, service
    DDJ-RZXBUSBLAN, adapter name "DDJ-RZX", NetCfgInstanceId
    {32AFE5B2-4CDD-4154-B646-4E6C05BD823F}, LastMAC 0E17AC100D01)
    Tcpip: DHCP, lease 192.168.110.254/24 from server 192.168.110.1

So this server presents a high-speed CDC-ECM gadget built from the exact
Linux 3.0 g_ether / f_ecm descriptors in the guest's g_ether.ko, with:
  - interrupt IN 0x83 (CDC notifications)
  - bulk IN 0x81 / bulk OUT 0x02 (raw Ethernet frames, no FCS)
and bridges those frames to QEMU's virtio-net socket netdev (where the
guest i.MX6 lcdapp lives at 192.168.110.1/24).  The QEMU stand-in guest
does not run the unit's dhcpd, so the bridge answers Windows DHCP
Discover/Request as 192.168.110.1 and leases 192.168.110.254/24.

Attach it with usbip-win2, e.g.:

    python tools/ddjrzx_usbip_netdev.py --listen 127.0.0.1:3242 \\
        --qemu-port 45240 --log tools/ddjrzx_usbip_netdev.log
    usbip.exe -t 3242 attach -r 127.0.0.1 -b 1-2 --once

Then run the normal (non-Frida) rekordbox 6: Windows PnP binds the
already-installed Belcarra driver and creates a genuine "DDJ-RZX"
adapter; RB6 enumerates the real device path over its own network stack.
"""
import argparse
import collections
import os
import random
import socket
import struct
import sys
import threading
import time

USBIP_VERSION = 0x0111
OP_REQ_IMPORT, OP_REP_IMPORT = 0x8003, 0x0003
OP_REQ_DEVLIST, OP_REP_DEVLIST = 0x8005, 0x0005
CMD_SUBMIT, CMD_UNLINK, RET_SUBMIT, RET_UNLINK = 1, 2, 3, 4
ECONNRESET, EPIPE = 104, 32
BUSID = b"1-2"
BUSNUM, DEVNUM = 1, 3
SPEED_HIGH = 3

OP_HEADER = struct.Struct(">HHI")
URB_HEADER = struct.Struct(">5I")
CMD_SUBMIT_BODY = struct.Struct(">5I8s")
ISO_DESCRIPTOR = struct.Struct(">4i")
DEVICE_FIELDS = struct.Struct(">256s32s3I3H6B")
REQ_GET_STATUS, REQ_CLEAR_FEATURE, REQ_SET_FEATURE = 0, 1, 3
REQ_GET_DESCRIPTOR = 6
REQ_GET_CONFIGURATION, REQ_SET_CONFIGURATION = 8, 9
REQ_GET_INTERFACE, REQ_SET_INTERFACE = 10, 11
DT_DEVICE, DT_CONFIG, DT_STRING, DT_DEVICE_QUALIFIER, DT_OTHER_SPEED = 1, 2, 3, 6, 7

GUEST_IP = socket.inet_aton("192.168.110.1")
CLIENT_IP = socket.inet_aton("192.168.110.254")
NETMASK = socket.inet_aton("255.255.255.0")
BCAST_IP = socket.inet_aton("192.168.110.255")
ZERO_MAC = b"\x00" * 6

# ---------------------------------------------------------------------------
# Exact 2b73:000f descriptor set (stock g_ether from the guest g_ether.ko;
# g_ether2.ko has identical descriptor templates, see finding 152).
# ---------------------------------------------------------------------------
DEVICE_DESC = bytes.fromhex(
    "12 01 00 02 02 06 00 40 73 2b 0f 00 19 03 01 02 00 01")

# High-speed configuration 1: CDC-ECM (f_ecm.c, kernel 3.0).
CONFIG_HS = bytes.fromhex(
    "09 02 50 00 02 01 00 c0 32 "
    "09 04 00 00 01 02 06 00 03 "                 # comm intf, 1 ep, ECM
    "05 24 00 10 01 "                              # CDC header, bcdCDC 1.10
    "05 24 06 00 01 "                              # union: master 0, slave 1
    "0d 24 0f 05 00 00 00 00 ea 05 00 00 00 "     # ethernet, iMAC=5, 1514
    "07 05 83 03 10 00 09 "                        # notify IN 0x83 int 16, 9
    "09 04 01 00 00 0a 00 00 00 "                  # data alt 0, 0 eps
    "09 04 01 01 02 0a 00 00 04 "                  # data alt 1, 2 eps
    "07 05 81 02 00 02 00 "                        # bulk IN 0x81, 512
    "07 05 02 02 00 02 00")                        # bulk OUT 0x02, 512
assert len(CONFIG_HS) == 0x50

# Full-speed copy (used as OTHER_SPEED_CONFIG, descriptor type 7).
CONFIG_FS = bytes.fromhex(
    "09 02 50 00 02 01 00 c0 32 "
    "09 04 00 00 01 02 06 00 03 "
    "05 24 00 10 01 "
    "05 24 06 00 01 "
    "0d 24 0f 05 00 00 00 00 ea 05 00 00 00 "
    "07 05 83 03 10 00 20 "
    "09 04 01 00 00 0a 00 00 00 "
    "09 04 01 01 02 0a 00 00 04 "
    "07 05 81 02 40 00 00 "
    "07 05 02 02 40 00 00")
assert len(CONFIG_FS) == 0x50
OTHER_SPEED = bytearray(CONFIG_FS)
OTHER_SPEED[1] = DT_OTHER_SPEED

DEVICE_QUALIFIER = bytes.fromhex("0a 06 00 02 02 06 00 40 01 00")

ENDPOINT_NOTIFY = 0x83
ENDPOINT_BULK_IN = 0x81
ENDPOINT_BULK_OUT = 0x02


def usb_string(text):
    data = text.encode("utf-16le")
    return bytes([len(data) + 2, DT_STRING]) + data


def make_strings(mac_string):
    return {
        0: bytes.fromhex("04 03 09 04"),
        1: usb_string("Pioneer DJ Corporation"),
        2: usb_string("DDJ-RZX USBLAN"),
        3: usb_string("CDC Ethernet Control Model (ECM)"),
        4: usb_string("CDC Ethernet Data"),
        5: usb_string(mac_string),
    }


# ---------------------------------------------------------------------------
# USB/IP wire helpers (same layout as tools/ddjrzx_usbip_device.py)
# ---------------------------------------------------------------------------

def read_exact(sock, n):
    chunks = []
    while n:
        b = sock.recv(n)
        if not b:
            raise ConnectionError("peer closed")
        chunks.append(b)
        n -= len(b)
    return b"".join(chunks)


class ProtocolError(Exception):
    pass


def parse_descriptors(device, config):
    interfaces = []
    off = 0
    while off + 2 <= len(config) and config[off]:
        ln = config[off]
        typ = config[off + 1]
        if typ == 4 and off + 9 <= len(config) and config[off + 3] == 0:
            interfaces.append(tuple(config[off + 5:off + 8]))
        if ln == 0:
            break
        off += ln
    return {
        "vid": int.from_bytes(device[8:10], "little"),
        "pid": int.from_bytes(device[10:12], "little"),
        "bcd": int.from_bytes(device[12:14], "little"),
        "class": device[4], "subclass": device[5], "protocol": device[6],
        "configs": device[17], "config_value": config[5],
        "interfaces": interfaces,
    }


def op_header(code, status=0):
    return OP_HEADER.pack(USBIP_VERSION, code, status)


def device_record(info, with_interfaces):
    out = DEVICE_FIELDS.pack(b"/emulated/ddj-rzx-000f", BUSID, BUSNUM, DEVNUM,
                             SPEED_HIGH, info["vid"], info["pid"], info["bcd"],
                             info["class"], info["subclass"], info["protocol"],
                             info["config_value"], info["configs"],
                             len(info["interfaces"]))
    if with_interfaces:
        for cls, sub, proto in info["interfaces"]:
            out += bytes([cls, sub, proto, 0])
    return out


def rep_devlist(info):
    return (op_header(OP_REP_DEVLIST) + struct.pack(">I", 1)
            + device_record(info, True))


def rep_import(info, busid):
    if busid.rstrip(b"\0") != BUSID:
        return op_header(OP_REP_IMPORT, 1)
    return op_header(OP_REP_IMPORT) + device_record(info, False)


def parse_op_request(sock):
    version, code, _status = OP_HEADER.unpack(read_exact(sock, OP_HEADER.size))
    if version != USBIP_VERSION:
        raise ProtocolError("USB/IP version 0x%04x" % version)
    if code == OP_REQ_DEVLIST:
        return code, None
    if code == OP_REQ_IMPORT:
        return code, read_exact(sock, 32)
    raise ProtocolError("operation 0x%04x" % code)


class Submit:
    def __init__(self, seqnum, direction, ep, length, packets, start_frame,
                 interval, setup, data, iso):
        self.seqnum = seqnum
        self.direction = direction
        self.ep = ep
        self.length = length
        self.packets = packets
        self.start_frame = start_frame
        self.interval = interval
        self.setup = setup
        self.data = data
        self.iso = iso

    @property
    def is_control(self):
        return self.ep == 0

    @property
    def is_in(self):
        return bool(self.setup[0] & 0x80) if self.is_control else self.direction == 1

    @property
    def is_iso(self):
        return self.packets not in (0, 0xFFFFFFFF)


def parse_urb(sock):
    command, seqnum, devid, direction, ep = URB_HEADER.unpack(
        read_exact(sock, URB_HEADER.size))
    body = read_exact(sock, 28)
    if command == CMD_UNLINK:
        return ("unlink", seqnum, struct.unpack(">I", body[:4])[0])
    if command != CMD_SUBMIT:
        raise ProtocolError("URB command 0x%08x" % command)
    flags, length, start, packets, interval, setup = CMD_SUBMIT_BODY.unpack(body)
    data = read_exact(sock, length) if direction == 0 else b""
    iso = []
    if packets not in (0, 0xFFFFFFFF):
        raw = read_exact(sock, ISO_DESCRIPTOR.size * packets)
        iso = [ISO_DESCRIPTOR.unpack_from(raw, i * ISO_DESCRIPTOR.size)
               for i in range(packets)]
    return Submit(seqnum, direction, ep, length, packets, start, interval,
                  setup, data, iso)


def ret_submit(seqnum, status, data=b"", actual=None, iso=None, start_frame=0):
    iso = iso or []
    if actual is None:
        actual = len(data)
    packets = len(iso) if iso else 0xFFFFFFFF
    errors = sum(1 for d in iso if d[3])
    out = URB_HEADER.pack(RET_SUBMIT, seqnum, 0, 0, 0)
    out += struct.pack(">iiiIi8x", status, actual, start_frame, packets, errors)
    out += data
    for d in iso:
        out += ISO_DESCRIPTOR.pack(*d)
    return out


def ret_unlink(seqnum, status):
    return URB_HEADER.pack(RET_UNLINK, seqnum, 0, 0, 0) + struct.pack(">i24x", status)


# ---------------------------------------------------------------------------
# DHCP server (guest stand-in has no dhcpd): lease 192.168.110.254/24
# ---------------------------------------------------------------------------

def csum(data):
    if len(data) & 1:
        data += b"\0"
    s = sum((data[i] << 8) | data[i + 1] for i in range(0, len(data), 2))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ipv4_packet(proto, payload, src, dst, ident=None):
    if ident is None:
        ident = random.randrange(1, 0xffff)
    hdr = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(payload), ident,
                      0, 64, proto, 0, src, dst)
    hdr = hdr[:10] + struct.pack(">H", csum(hdr)) + hdr[12:]
    return hdr + payload


def udp_packet(src_ip, src_port, dst_ip, dst_port, payload):
    ulen = 8 + len(payload)
    uh = struct.pack(">HHHH", src_port, dst_port, ulen, 0)
    pseudo = src_ip + dst_ip + struct.pack(">BBH", 0, 17, ulen)
    c = csum(pseudo + uh + payload) or 0xffff
    uh = uh[:6] + struct.pack(">H", c)
    return uh + payload


def ethernet_frame(dst_mac, src_mac, ethertype, payload):
    return dst_mac + src_mac + struct.pack(">H", ethertype) + payload


def parse_dhcp(frame):
    if len(frame) < 14 + 20 + 8 + 240:
        return None
    if frame[12:14] != b"\x08\x00":
        return None
    ip = frame[14:]
    ihl = (ip[0] & 0x0f) * 4
    if ip[9] != 17 or len(ip) < ihl + 8 + 240:
        return None
    udp = ip[ihl:]
    sport, dport, ulen, _ = struct.unpack(">HHHH", udp[:8])
    if dport != 67 or sport != 68:
        return None
    bootp = udp[8:8 + ulen - 8]
    if len(bootp) < 240 or bootp[0] != 1 or bootp[236:240] != b"\x63\x82\x53\x63":
        return None
    return bootp


def dhcp_reply(bootp, msg_type, log=None):
    xid = bootp[4:8]
    flags = struct.unpack(">H", bootp[10:12])[0]
    chaddr = bootp[28:34]
    # parse options
    opts = {}
    i = 240
    while i < len(bootp):
        code = bootp[i]
        if code == 0:
            i += 1
            continue
        if code == 255:
            break
        if i + 1 >= len(bootp):
            break
        ln = bootp[i + 1]
        opts[code] = bootp[i + 2:i + 2 + ln]
        i += 2 + ln
    requested = opts.get(50)
    reply_flags = flags
    out = bytearray(240)
    out[0] = 2                               # BOOTREPLY
    out[1] = bootp[1]                        # htype
    out[2] = bootp[2]                        # hlen
    out[3] = 0                               # hops
    out[4:8] = xid
    out[8:10] = b"\x00\x00"                  # secs
    out[10:12] = struct.pack(">H", reply_flags)
    out[12:16] = b"\x00\x00\x00\x00"         # ciaddr
    out[16:20] = CLIENT_IP                   # yiaddr
    out[20:24] = GUEST_IP                    # siaddr
    out[24:28] = b"\x00\x00\x00\x00"         # giaddr
    out[28:34] = chaddr
    out[236:240] = b"\x63\x82\x53\x63"
    options = bytearray()
    options += bytes([53, 1, msg_type])
    options += bytes([54, 4]) + GUEST_IP
    options += bytes([51, 4]) + struct.pack(">I", 86400)
    options += bytes([58, 4]) + struct.pack(">I", 43200)
    options += bytes([59, 4]) + struct.pack(">I", 75600)
    options += bytes([1, 4]) + NETMASK
    options += bytes([3, 4]) + GUEST_IP
    options += bytes([6, 4]) + GUEST_IP
    options += bytes([28, 4]) + BCAST_IP
    options += b"\xff"
    out += options
    # Ethernet/IP destination: honour the broadcast flag; otherwise unicast
    # to the offered address (MAC is still the client's).
    if flags & 0x8000:
        eth_dst = b"\xff" * 6
        ip_dst = socket.inet_aton("255.255.255.255")
    else:
        eth_dst = chaddr
        ip_dst = CLIENT_IP
    udp = udp_packet(GUEST_IP, 67, ip_dst, 68, bytes(out))
    ip = ipv4_packet(17, udp, GUEST_IP, ip_dst)
    frame = ethernet_frame(eth_dst, bytes.fromhex("525400123456"), 0x0800, ip)
    if len(frame) < 60:
        frame += b"\x00" * (60 - len(frame))
    if log:
        log("DHCP reply type=%d xid=%s requested=%s broadcast=%s" % (
            msg_type, xid.hex(),
            socket.inet_ntoa(requested) if requested and len(requested) == 4 else None,
            bool(flags & 0x8000)))
    return frame


# ---------------------------------------------------------------------------
# CDC-ECM USB device
# ---------------------------------------------------------------------------

class CdcEcmDevice:
    def __init__(self, log=None, mac_string="0E17AC100D01", qemu_send=None,
                 dhcp=True, log_frames=False):
        self.log = log or (lambda s: None)
        self.mac_string = mac_string
        self.strings = make_strings(mac_string)
        self.qemu_send = qemu_send
        self.dhcp = dhcp
        self.log_frames = log_frames
        self.lock = threading.Lock()
        self.session = None
        self.configuration = 0
        self.alt = {0: 0, 1: 0}
        self.data_active = False
        self.bulk_in_pending = collections.deque()   # (session, seqnum, length)
        self.int_in_pending = collections.deque()
        self.other_in_pending = collections.deque()
        self.in_frames = collections.deque(maxlen=512)
        self.notifications = collections.deque()
        self.stats = {"bulk_out": 0, "bulk_in": 0, "dhcp": 0, "int": 0,
                      "dropped_frames": 0}
        self._frame_log_count = 0

    # ---- session notifications ----
    def on_session_open(self, session):
        with self.lock:
            self.session = session
            self.configuration = 1
            self.alt = {0: 0, 1: 1}
            # usbip-win2's UDE layer consumes SET_CONFIGURATION/SET_INTERFACE
            # locally (they never reach this server), then submits the data
            # endpoints directly - so consider the ECM data path active now.
            self.data_active = True
            self.bulk_in_pending.clear()
            self.int_in_pending.clear()
            self.other_in_pending.clear()
            self.in_frames.clear()
            self.notifications.clear()
            self._queue_link_up_locked()
        self.log("usbip client attached to %s (2b73:000f CDC-ECM)" % BUSID.decode())

    def _queue_link_up_locked(self):
        """ECM NETWORK_CONNECTION(up) + SPEED_CHANGE notifications."""
        self.notifications.append(bytes.fromhex("a1 00 00 01 00 00 00 08"))
        rate = 425984000   # 13 * 512 * 8 * 1000 * 8 (high speed)
        data = struct.pack("<II", rate, rate)
        self.notifications.append(
            bytes.fromhex("a1 2a 00 00 00 00 00 08") + data)

    def on_session_close(self, session):
        with self.lock:
            if self.session is session:
                self.session = None
            self.data_active = False
            self.bulk_in_pending = collections.deque(
                x for x in self.bulk_in_pending if x[0] is not session)
            self.int_in_pending = collections.deque(
                x for x in self.int_in_pending if x[0] is not session)
            self.other_in_pending = collections.deque(
                x for x in self.other_in_pending if x[0] is not session)
        self.log("usbip client detached")

    # ---- control plane ----
    def _stall(self):
        return -EPIPE, b""

    def _ok(self, data=b""):
        return 0, data

    def descriptor(self, desc_type, desc_index, length):
        if desc_type == DT_DEVICE and desc_index == 0:
            return self._ok(DEVICE_DESC[:length])
        if desc_type == DT_CONFIG and desc_index == 0:
            return self._ok(CONFIG_HS[:length])
        if desc_type == DT_DEVICE_QUALIFIER and desc_index == 0:
            return self._ok(DEVICE_QUALIFIER[:length])
        if desc_type == DT_OTHER_SPEED and desc_index == 0:
            return self._ok(bytes(OTHER_SPEED)[:length])
        if desc_type == DT_STRING:
            data = self.strings.get(desc_index)
            return self._ok(data[:length]) if data else self._stall()
        return self._stall()

    def control(self, setup, data=b""):
        if len(setup) != 8:
            return self._stall()
        bm, req = setup[0], setup[1]
        value = setup[2] | setup[3] << 8
        index = setup[4] | setup[5] << 8
        length = setup[6] | setup[7] << 8
        recipient = bm & 0x1f
        kind = bm & 0x60
        direction_in = bool(bm & 0x80)
        self.log("control bm=%02x req=%02x val=%04x idx=%04x len=%d%s" % (
            bm, req, value, index, length,
            (" data=" + data.hex()) if data else ""))

        if kind == 0 and recipient == 0:
            if req == REQ_GET_DESCRIPTOR and direction_in:
                desc_type, desc_index = value >> 8, value & 0xff
                return self.descriptor(desc_type, desc_index, length)
            if req == REQ_SET_CONFIGURATION and not direction_in:
                cfg = value & 0xff
                with self.lock:
                    self.configuration = cfg
                    self.alt = {0: 0, 1: 0}
                    self.data_active = (cfg != 0)
                    self.in_frames.clear()
                    self.notifications.clear()
                    if cfg:
                        self.alt[1] = 1
                        self._queue_link_up_locked()
                self.log("SET_CONFIGURATION %d" % cfg)
                return self._ok()
            if req == REQ_GET_CONFIGURATION and direction_in:
                return self._ok(bytes([self.configuration]))
            if req == REQ_GET_STATUS and direction_in:
                return self._ok(b"\x01\x00" if value == 0 else b"\x00\x00")
            if req in (REQ_CLEAR_FEATURE, REQ_SET_FEATURE):
                return self._ok()
            return self._stall()

        if kind == 0 and recipient == 1:      # interface
            intf = index & 0xff
            if req == REQ_GET_INTERFACE and direction_in:
                if intf in self.alt:
                    return self._ok(bytes([self.alt[intf]]))
                return self._stall()
            if req == REQ_SET_INTERFACE and not direction_in:
                alt = value & 0xff
                if intf == 0 and alt == 0:
                    with self.lock:
                        self.alt[0] = 0
                    return self._ok()
                if intf == 1 and alt in (0, 1):
                    with self.lock:
                        self.alt[1] = alt
                        self.data_active = (alt == 1)
                        if alt == 1:
                            self._queue_link_up_locked()
                        else:
                            self.in_frames.clear()
                    self.log("SET_INTERFACE intf=%d alt=%d data_active=%s" % (
                        intf, alt, alt == 1))
                    with self.lock:
                        bulk_done = self._deliver_bulk_in_locked() if alt == 1 else []
                    for s, q, data in bulk_done:
                        s.send(ret_submit(q, 0, data))
                    self._pump_notifications()
                    return self._ok()
                return self._stall()
            if req == REQ_GET_STATUS and direction_in:
                return self._ok(b"\x00\x00")
            if req in (REQ_CLEAR_FEATURE, REQ_SET_FEATURE):
                return self._ok()
            return self._stall()

        if kind == 0 and recipient == 2:      # endpoint
            if req == REQ_GET_STATUS and direction_in:
                return self._ok(b"\x00\x00")
            if req in (REQ_CLEAR_FEATURE, REQ_SET_FEATURE):
                return self._ok()
            return self._stall()

        # CDC class requests to the control interface.
        if kind == 0x20 and recipient == 1:
            if req == 0x43 and not direction_in:      # SET_ETHERNET_PACKET_FILTER
                self.log("SET_ETHERNET_PACKET_FILTER %04x" % value)
                return self._ok()
            if req == 0x44 and direction_in:          # GET_ETHERNET_STATISTIC
                return self._ok(bytes(min(length, 4)))
            if req == 0x41 and direction_in:          # GET_ENCAPSULATED_RESPONSE
                return self._stall()
            if req == 0x40 and not direction_in:      # SEND_ENCAPSULATED_COMMAND
                return self._ok()
            return self._stall()

        return self._stall()

    # ---- data plane ----
    def _pump_notifications_locked(self):
        done = []
        while self.notifications and self.int_in_pending:
            session, seq, length = self.int_in_pending.popleft()
            note = self.notifications.popleft()
            self.stats["int"] += 1
            done.append((session, seq, note[:length]))
        return done

    def _pump_notifications(self):
        with self.lock:
            done = self._pump_notifications_locked()
        for session, seq, data in done:
            session.send(ret_submit(seq, 0, data))

    def _deliver_bulk_in_locked(self):
        done = []
        while self.in_frames and self.bulk_in_pending:
            # take the first URB; find a frame that fits it
            session, seq, length = self.bulk_in_pending[0]
            frame = self.in_frames[0]
            if len(frame) > length:
                # find first pending URB big enough; if none, wait
                idx = None
                for i, (_s, _q, ln) in enumerate(self.bulk_in_pending):
                    if ln >= len(frame):
                        idx = i
                        break
                if idx is None:
                    break
                session, seq, length = self.bulk_in_pending[idx]
                del self.bulk_in_pending[idx]
            else:
                self.bulk_in_pending.popleft()
            self.in_frames.popleft()
            self.stats["bulk_in"] += 1
            done.append((session, seq, frame[:length]))
        return done

    def bulk_in_submit(self, session, seq, length):
        with self.lock:
            if not self.data_active:
                # USB would NAK; hold until alt 1 (or just drop on detach)
                self.bulk_in_pending.append((session, seq, length))
                return
            self.bulk_in_pending.append((session, seq, length))
            done = self._deliver_bulk_in_locked()
        for s, q, data in done:
            s.send(ret_submit(q, 0, data))

    def int_in_submit(self, session, seq, length):
        with self.lock:
            self.int_in_pending.append((session, seq, length))
            done = self._pump_notifications_locked()
        for s, q, data in done:
            s.send(ret_submit(q, 0, data))

    def bulk_out_submit(self, session, seq, data):
        frame = bytes(data)
        self.stats["bulk_out"] += 1
        self._log_frame("win->guest", frame)
        reply = None
        if self.dhcp:
            bootp = parse_dhcp(frame)
            if bootp is not None:
                opts_msg = None
                i = 240
                while i < len(bootp):
                    c = bootp[i]
                    if c == 0:
                        i += 1
                        continue
                    if c == 255 or i + 1 >= len(bootp):
                        break
                    ln = bootp[i + 1]
                    if c == 53 and ln == 1:
                        opts_msg = bootp[i + 2]
                    i += 2 + ln
                if opts_msg in (1, 3, 8):       # DISCOVER, REQUEST, INFORM
                    reply_type = 2 if opts_msg == 1 else 5
                    reply = dhcp_reply(bootp, reply_type, self.log)
                    self.stats["dhcp"] += 1
                    self.log("DHCP from %s type=%d served 192.168.110.254" % (
                        ":".join("%02x" % b for b in frame[6:12]), opts_msg))
                elif opts_msg == 7:             # RELEASE: ignore
                    reply = None
                else:
                    # other DHCP message: forward? guest has no server; drop
                    reply = None
        if reply is not None:
            self.receive_from_guest(reply)
            return 0
        if self.dhcp and parse_dhcp(frame) is not None:
            return 0
        if self.qemu_send and self.data_active:
            self.qemu_send(frame)
        return 0

    def receive_from_guest(self, frame):
        """Frame arrives from the QEMU virtio-net socket (guest side)."""
        if not frame:
            return
        self._log_frame("guest->win", frame)
        with self.lock:
            if not self.data_active:
                return
            self.in_frames.append(bytes(frame))
            done = self._deliver_bulk_in_locked()
        for session, seq, data in done:
            session.send(ret_submit(seq, 0, data))

    def _log_frame(self, direction, frame):
        if not self.log_frames:
            return
        self._frame_log_count += 1
        if self._frame_log_count > 400:
            return
        if len(frame) < 14:
            self.log("frame %s short %d: %s" % (direction, len(frame), frame.hex()))
            return
        et = struct.unpack(">H", frame[12:14])[0]
        src = ":".join("%02x" % b for b in frame[6:12])
        dst = ":".join("%02x" % b for b in frame[0:6])
        extra = ""
        if et == 0x0800 and len(frame) >= 34:
            proto = frame[23]
            src_ip = socket.inet_ntoa(frame[26:30])
            dst_ip = socket.inet_ntoa(frame[30:34])
            extra = " ip %s %s->%s" % ({6: "TCP", 17: "UDP", 1: "ICMP"}.get(proto, str(proto)),
                                        src_ip, dst_ip)
            ihl = (frame[14] & 0xf) * 4
            if proto == 17 and len(frame) >= 14 + ihl + 8:
                sp, dp = struct.unpack(">HH", frame[14 + ihl:14 + ihl + 4])
                extra += " %d->%d" % (sp, dp)
                if dp == 45123 or sp == 45123:
                    payload = frame[14 + ihl + 8:]
                    if payload[:12] == b"PDJ-Netsearc":
                        extra += " " + payload[:32].split(b"\0")[0].decode("latin1")
            elif proto == 6 and len(frame) >= 14 + ihl + 4:
                sp, dp = struct.unpack(">HH", frame[14 + ihl:14 + ihl + 4])
                flags = frame[14 + ihl + 13]
                extra += " %d->%d flags=%02x" % (sp, dp, flags)
        elif et == 0x0806:
            extra = " ARP"
        self.log("frame %s %s -> %s type=%04x len=%d%s" % (
            direction, src, dst, et, len(frame), extra))

    def handle_unlink(self, session, seq):
        with self.lock:
            for q in (self.bulk_in_pending, self.int_in_pending,
                      self.other_in_pending):
                for item in list(q):
                    if item[0] is session and item[1] == seq:
                        q.remove(item)
                        break

    def stats_line(self):
        with self.lock:
            s = dict(self.stats)
            s["pending_in"] = len(self.bulk_in_pending)
            s["queued_in"] = len(self.in_frames)
        return " ".join("%s=%s" % kv for kv in sorted(s.items()))


# ---------------------------------------------------------------------------
# Sessions + server
# ---------------------------------------------------------------------------

class Session:
    def __init__(self, conn, device):
        self.conn = conn
        self.device = device
        self.send_lock = threading.Lock()
        self.alive = True

    def send(self, data):
        with self.send_lock:
            try:
                self.conn.sendall(data)
            except OSError:
                self.alive = False

    def serve(self):
        self.device.on_session_open(self)
        try:
            while self.alive:
                req = parse_urb(self.conn)
                if isinstance(req, tuple):      # unlink
                    self.device.handle_unlink(self, req[2])
                    self.send(ret_unlink(req[1], 0))
                    continue
                if req.is_control:
                    status, data = self.device.control(req.setup, req.data)
                    if req.is_in:
                        self.send(ret_submit(req.seqnum, status, data[:req.length],
                                             actual=min(len(data), req.length)))
                    else:
                        self.send(ret_submit(req.seqnum, status,
                                             actual=len(req.data)))
                elif req.is_in:
                    # USB/IP carries the endpoint NUMBER here (no direction
                    # bit; direction is in the URB header): 1=0x81 bulk IN,
                    # 3=0x83 notify IN.
                    if req.ep == 0x01:
                        self.device.bulk_in_submit(self, req.seqnum, req.length)
                    elif req.ep == 0x03:
                        self.device.int_in_submit(self, req.seqnum, req.length)
                    else:
                        self.device.log("unsolicited IN ep %02x len %d" % (
                            req.ep, req.length))
                        # hold like a NAKing endpoint (no data ever)
                        with self.device.lock:
                            self.device.other_in_pending.append(
                                (self, req.seqnum, req.length))
                else:
                    status = 0
                    # OUT ep 2 = bulk OUT (endpoint address 0x02).
                    if req.ep == 0x02:
                        status = self.device.bulk_out_submit(
                            self, req.seqnum, req.data)
                    else:
                        self.device.log("OUT ep %02x len %d (ignored)" % (
                            req.ep, len(req.data)))
                    self.send(ret_submit(req.seqnum, status,
                                         actual=len(req.data)))
        except (ConnectionError, OSError, ProtocolError) as e:
            self.device.log("usbip session ended: %s" % (e,))
        finally:
            self.alive = False
            self.device.on_session_close(self)
            try:
                self.conn.close()
            except OSError:
                pass


class NetServer:
    def __init__(self, device, verbose=True):
        self.device = device
        self.verbose = verbose
        self.info = parse_descriptors(DEVICE_DESC, CONFIG_HS)

    def handle(self, conn):
        try:
            code, busid = parse_op_request(conn)
            if code == OP_REQ_DEVLIST:
                conn.sendall(rep_devlist(self.info))
                return
            reply = rep_import(self.info, busid)
            conn.sendall(reply)
            if len(reply) > OP_HEADER.size:
                Session(conn, self.device).serve()
        except (ConnectionError, OSError, ProtocolError) as e:
            self.device.log("usbip client error: %s" % (e,))
        finally:
            try:
                conn.close()
            except OSError:
                pass

    def listen(self, address, stop=lambda: False):
        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(address)
        srv.listen(4)
        srv.settimeout(0.5)
        self.device.log("usbip: listening on %s:%d, bus id %s (2b73:000f CDC-ECM)" % (
            address[0], address[1], BUSID.decode()))
        try:
            while not stop():
                try:
                    conn, _ = srv.accept()
                except socket.timeout:
                    continue
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                threading.Thread(target=self.handle, args=(conn,),
                                 daemon=True).start()
        finally:
            srv.close()


# ---------------------------------------------------------------------------
# Bridge to QEMU's stream socket netdev (4-byte BE length prefix)
# ---------------------------------------------------------------------------

class QemuBridge:
    def __init__(self, device, qemu_host, qemu_port, log):
        self.device = device
        self.qemu_host = qemu_host
        self.qemu_port = qemu_port
        self.log = log
        self.sock = None
        self.send_lock = threading.Lock()
        self.stop_event = threading.Event()
        self.device.qemu_send = self.send_frame
        self.link_lock = threading.Lock()

    def connect(self, timeout=120.0):
        deadline = time.monotonic() + timeout
        last = None
        while time.monotonic() < deadline and not self.stop_event.is_set():
            try:
                s = socket.create_connection((self.qemu_host, self.qemu_port),
                                             timeout=2)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                with self.link_lock:
                    self.sock = s
                self.log("bridge: connected to QEMU netdev %s:%d" % (
                    self.qemu_host, self.qemu_port))
                return s
            except OSError as e:
                last = e
                time.sleep(0.2)
        self.log("bridge: could not connect to QEMU netdev: %r" % (last,))
        return None

    def start(self):
        threading.Thread(target=self._run, daemon=True,
                         name="qemu-bridge").start()

    def send_frame(self, frame):
        with self.link_lock:
            s = self.sock
        if s is None:
            return
        with self.send_lock:
            try:
                s.sendall(struct.pack(">I", len(frame)) + frame)
            except OSError:
                pass

    def _read_exact(self, s, n):
        buf = b""
        while len(buf) < n:
            chunk = s.recv(n - len(buf))
            if not chunk:
                return None
            buf += chunk
        return buf

    def _run(self):
        while not self.stop_event.is_set():
            s = self.connect()
            if s is None:
                return
            try:
                while not self.stop_event.is_set():
                    hdr = self._read_exact(s, 4)
                    if hdr is None:
                        break
                    n = struct.unpack(">I", hdr)[0]
                    if n > 65536:
                        self.log("bridge: bad frame length %d" % n)
                        break
                    frame = self._read_exact(s, n)
                    if frame is None:
                        break
                    self.device.receive_from_guest(frame)
            except OSError:
                pass
            with self.link_lock:
                if self.sock is s:
                    self.sock = None
            try:
                s.close()
            except OSError:
                pass
            if not self.stop_event.is_set():
                self.log("bridge: QEMU netdev link closed, reconnecting")
                time.sleep(0.2)


# ---------------------------------------------------------------------------
# Self test
# ---------------------------------------------------------------------------

def selftest():
    events = []
    dev = CdcEcmDevice(log=lambda s: events.append(s), dhcp=True)
    # descriptor requests
    st, d = dev.control(bytes.fromhex("80 06 00 01 00 00 12 00"))
    assert st == 0 and d == DEVICE_DESC, (st, d.hex())
    st, d = dev.control(bytes.fromhex("80 06 00 02 00 00 50 00"))
    assert st == 0 and d == CONFIG_HS
    st, d = dev.control(bytes.fromhex("80 06 00 03 00 00 ff 00"))
    assert st == 0 and d == dev.strings[0]
    st, d = dev.control(bytes.fromhex("80 06 02 03 09 04 ff 00"))
    assert st == 0 and d == usb_string("DDJ-RZX USBLAN")
    st, d = dev.control(bytes.fromhex("80 06 00 06 00 00 0a 00"))
    assert st == 0 and d == DEVICE_QUALIFIER
    st, d = dev.control(bytes.fromhex("80 06 00 07 00 00 50 00"))
    assert st == 0 and d == bytes(OTHER_SPEED)
    # set config + alt 1
    assert dev.control(bytes.fromhex("00 09 01 00 00 00 00 00"))[0] == 0
    assert dev.control(bytes.fromhex("01 0b 01 00 01 00 00 00"))[0] == 0
    assert dev.data_active and dev.alt[1] == 1
    assert dev.control(bytes.fromhex("81 0a 00 00 01 00 01 00")) == (0, b"\x01")
    assert dev.control(bytes.fromhex("21 43 00 00 00 00 00 00"))[0] == 0
    assert dev.control(bytes.fromhex("21 43 0c 00 00 00 00 00"))[0] == 0
    # notifications queued: CONNECT + SPEED (>= 2)
    assert len(dev.notifications) >= 2
    # DHCP discover from Windows
    def mk_dhcp(msg_type, mac, xid=b"\x11\x22\x33\x44", flags=0x8000):
        b = bytearray(240)
        b[0] = 1; b[1] = 1; b[2] = 6
        b[4:8] = xid
        b[10:12] = struct.pack(">H", flags)
        b[28:34] = mac
        b[236:240] = b"\x63\x82\x53\x63"
        opts = bytes([53, 1, msg_type, 55, 3, 1, 3, 6, 255])
        udp = udp_packet(b"\0" * 4, 68, b"\xff" * 4, 67, bytes(b) + opts)
        ip = ipv4_packet(17, udp, b"\0" * 4, b"\xff" * 4)
        frame = ethernet_frame(b"\xff" * 6, mac, 0x0800, ip)
        return frame
    # fake sessions to observe IN delivery
    class FakeSession:
        def __init__(self):
            self.sent = []
            self.count = 0
        def send(self, data):
            self.sent.append(data)
        def __hash__(self): return id(self)
        def __eq__(self, o): return self is o
    sess = FakeSession()
    sent_to_qemu = []
    dev.qemu_send = lambda f: sent_to_qemu.append(f)
    dev.on_session_open(sess)
    dev.control(bytes.fromhex("00 09 01 00 00 00 00 00"))
    dev.control(bytes.fromhex("01 0b 01 00 01 00 00 00"))
    # int IN pending -> gets connect notification immediately
    dev.int_in_submit(sess, 100, 16)
    assert len(sess.sent) == 1
    # bulk IN pending, then DHCP discover OUT -> reply delivered via pending IN
    dev.bulk_in_submit(sess, 200, 2048)
    assert len(sess.sent) == 1
    win_mac = bytes.fromhex("0e17ac100d01")
    frame = mk_dhcp(1, win_mac)
    assert dev.bulk_out_submit(sess, 201, frame) == 0
    assert len(sess.sent) == 2
    reply = sess.sent[-1]
    # parse DHCP offer from RET_SUBMIT: 48 bytes header (baseline 24+24?) then frame
    # ret_submit header: 5*4 + 4+4+4+4+4+8 = 48 bytes
    assert reply[:4] == struct.pack(">I", RET_SUBMIT)
    eth = reply[48:]
    assert eth[:6] == b"\xff" * 6 and eth[12:14] == b"\x08\x00"
    bootp = eth[42:42 + 240]
    assert bootp[0] == 2 and bootp[16:20] == CLIENT_IP
    st, d = dev.control(bytes.fromhex("01 0b 00 00 01 00 00 00"))
    assert st == 0 and not dev.data_active
    # guest -> Windows frame forwarding
    dev.control(bytes.fromhex("01 0b 01 00 01 00 00 00"))
    dev.bulk_in_submit(sess, 202, 2048)
    dev.receive_from_guest(b"\xff" * 6 + b"\x52\x54\x00\x12\x34\x56\x08\x06" + b"\x00" * 28)
    assert len(sess.sent) == 3
    # outbound frame to QEMU
    dev.bulk_out_submit(sess, 203, b"\x52\x54\x00\x12\x34\x56" + b"\xff" * 6 + b"\x08\x00" + b"\x00" * 30)
    assert len(sent_to_qemu) == 1
    print("selftest OK; DHCP offer %d bytes, descriptors 0x%x/0x%x" % (
        len(eth), len(DEVICE_DESC), len(CONFIG_HS)))


# ---------------------------------------------------------------------------
# main
# ---------------------------------------------------------------------------

def main(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--listen", default="127.0.0.1:3242")
    ap.add_argument("--qemu-host", default="127.0.0.1")
    ap.add_argument("--qemu-port", type=int, default=45240)
    ap.add_argument("--log", default=None)
    ap.add_argument("--mac", default="0E17AC100D01",
                    help="host MAC exposed via CDC iMACAddress string")
    ap.add_argument("--no-dhcp", action="store_true")
    ap.add_argument("--log-frames", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args(argv[1:])
    if args.selftest:
        selftest()
        return 0
    log_file = open(args.log, "a", encoding="utf-8") if args.log else None
    log_lock = threading.Lock()

    def log(msg):
        line = "%s %s" % (time.strftime("%H:%M:%S"), msg)
        with log_lock:
            if log_file:
                log_file.write(line + "\n")
                log_file.flush()
            print(line, flush=True)

    host, _, port = args.listen.rpartition(":")
    device = CdcEcmDevice(log=log, mac_string=args.mac, dhcp=not args.no_dhcp,
                          log_frames=args.log_frames)
    bridge = QemuBridge(device, args.qemu_host, args.qemu_port, log)
    bridge.start()
    server = NetServer(device)
    stop = threading.Event()

    def stats_loop():
        while not stop.wait(10):
            log("stats: " + device.stats_line())

    threading.Thread(target=stats_loop, daemon=True).start()
    try:
        server.listen((host or "127.0.0.1", int(port)), stop=stop.is_set)
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
        bridge.stop_event.set()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
