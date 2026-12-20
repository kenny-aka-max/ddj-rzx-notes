#!/usr/bin/env python3
"""Bridge the QEMU guest DDJ-RZX screen network plane to host VirtualDJ.

The guest (i.MX6 lcdapp) runs on 192.168.110.1/24 on a QEMU virtio-net
`socket` netdev.  QEMU's stream socket carries Ethernet frames with a 4-byte
big-endian length prefix.  On the host, VirtualDJ listens on UDP 45123 and
answers a `PDJ-Netsearch:DDJ-RZX` beacon with `PDJ-Netsearch:rekordbox`, then
connects to TCP 45124/45123/45125 on the beacon's source address.

This relay:
  * connects to QEMU's netdev listener and answers ARP for 192.168.110.2;
  * sends `PDJ-Netsearch:DDJ-RZX` beacons to 127.0.0.1:45123 and injects
    VirtualDJ's `PDJ-Netsearch:rekordbox` reply into the guest as
    192.168.110.2:45123 -> 192.168.110.1:45123 (which enables lcdapp's
    screen TCP listeners);
  * listens on TCP 127.0.0.1:45123-45128 for VirtualDJ or rekordbox and
    mirrors each connection as a raw TCP connection 192.168.110.2:<ephemeral>
    -> 192.168.110.1:<port>, forwarding the host app's bytes to the guest.
    (rekordbox 6 opens all six ports 45123-45128; VirtualDJ uses 45123-45125.)

VirtualDJ never sends bytes back over the screen sockets, so only ACK/FIN/RST
handling is needed on the guest-to-host TCP side.
"""
import argparse
import binascii
import os
import random
import select
import socket
import struct
import sys
import threading
import time

GUEST_IP = socket.inet_aton("192.168.110.1")
PEER_IP = socket.inet_aton("192.168.110.2")
GUEST_MAC = bytes.fromhex("525400123456")
PEER_MAC = bytes.fromhex("020000000002")
SCREEN_PORTS = (45123, 45124, 45125, 45126, 45127, 45128)
VDJ_HOST = "127.0.0.1"
BEACON_S = b"PDJ-Netsearch:DDJ-RZX"
REPLY_S = b"PDJ-Netsearch:rekordbox"
BEACON = BEACON_S + b"\0" * (256 - len(BEACON_S))


def csum(data):
    if len(data) & 1:
        data += b"\0"
    s = sum((data[i] << 8) | data[i + 1] for i in range(0, len(data), 2))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def eth(dst, src, typ, payload):
    return dst + src + struct.pack(">H", typ) + payload


def ipv4(proto, payload, src, dst):
    hdr = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(payload),
                      random.randrange(1, 0xffff), 0, 64, proto, 0, src, dst)
    hdr = hdr[:10] + struct.pack(">H", csum(hdr)) + hdr[12:]
    return hdr + payload


def udp_packet(src_ip, dst_ip, sport, dport, payload, dst_mac=GUEST_MAC):
    ulen = 8 + len(payload)
    uh = struct.pack(">HHHH", sport, dport, ulen, 0)
    return eth(dst_mac, PEER_MAC, 0x0800,
               ipv4(17, uh + payload, src_ip, dst_ip))


def arp_reply(dst_mac, dst_ip):
    arp = struct.pack(">HHBBH", 1, 0x0800, 6, 4, 2)
    arp += PEER_MAC + PEER_IP + dst_mac + dst_ip
    return eth(dst_mac, PEER_MAC, 0x0806, arp)


def parse_tcp(l4):
    sp, dp, seq, ack, off_flags = struct.unpack(">HHIIH", l4[:14])
    off = (off_flags >> 12) * 4
    flags = l4[13]
    win = struct.unpack(">H", l4[14:16])[0]
    return {"sport": sp, "dport": dp, "seq": seq, "ack": ack,
            "flags": flags, "win": win, "payload": l4[off:]}


class GuestTcpConn:
    """One raw TCP connection from 192.168.110.2:<sport> to the guest."""

    def __init__(self, relay, sport, dport):
        self.relay = relay
        self.sport = sport
        self.dport = dport
        self.isn = random.randrange(0x10000000, 0x7fffffff)
        self.seq = self.isn          # our next sequence number (peer->guest)
        self.peer_seq = 0            # guest's next sequence number (we ACK it)
        self.send_ack = 0            # highest ACK from guest for our data
        self.state = "NEW"
        self.peer_window = 65535
        self.synack_seq = None
        self.cond = threading.Condition()
        self.last_activity = time.monotonic()
        self.closed = False

    def _pkt(self, flags, seq=None, ack=None, payload=b""):
        if seq is None:
            seq = self.seq
        if ack is None:
            ack = self.peer_seq
        th = struct.pack(">HHIIBBHHH", self.sport, self.dport, seq & 0xffffffff,
                         ack & 0xffffffff, 0x50, flags, 0xfff0, 0, 0)
        pseudo = PEER_IP + GUEST_IP + struct.pack(">BBH", 0, 6, len(th) + len(payload))
        full = th + payload
        c = csum(pseudo + full)
        th = th[:16] + struct.pack(">H", c) + th[18:]
        return eth(self.relay.guest_mac, PEER_MAC, 0x0800,
                   ipv4(6, th + payload, PEER_IP, GUEST_IP))

    def send_segment(self, flags, seq=None, ack=None, payload=b""):
        self.relay.link.send(self._pkt(flags, seq=seq, ack=ack, payload=payload))

    def connect(self, timeout=12.0):
        self.relay.register_conn(self)
        deadline = time.monotonic() + timeout
        next_syn = 0.0
        try:
            while time.monotonic() < deadline:
                send_ack_needed = False
                with self.cond:
                    if self.state == "ESTAB":
                        return True
                    if self.state in ("RESET", "CLOSED"):
                        return False
                    if self.state == "SYN_ACKED":
                        self.peer_seq = (self.synack_seq + 1) & 0xffffffff
                        self.seq = (self.isn + 1) & 0xffffffff
                        self.send_ack = (self.isn + 1) & 0xffffffff
                        self.state = "ESTAB"
                        send_ack_needed = True
                    elif self.state == "NEW" and time.monotonic() >= next_syn:
                        self.isn = random.randrange(0x10000000, 0x7fffffff)
                        self.seq = self.isn
                        self.send_segment(0x02)          # SYN
                        next_syn = time.monotonic() + 0.30
                if send_ack_needed:
                    with self.cond:
                        self.send_segment(0x10)          # ACK
                    self.relay.log("guest tcp connected sport=%d dport=%d" %
                                   (self.sport, self.dport))
                    return True
                with self.cond:
                    self.cond.wait(0.05)
            return False
        finally:
            pass

    def on_segment(self, seq, ack, flags, payload, win):
        with self.cond:
            self.last_activity = time.monotonic()
            self.peer_window = win
            if flags & 0x04:                             # RST
                if self.state == "ESTAB":
                    self.state = "RESET"
                    self.cond.notify_all()
                elif self.state in ("NEW", "SYN_ACKED"):
                    # Listener might not be up yet (guest returns RST for a
                    # closed port).  Reset and let connect() retry SYN.
                    self.state = "NEW"
                    self.peer_seq = 0
                    self.send_ack = 0
                    self.synack_seq = None
                    self.cond.notify_all()
                return
            if (flags & 0x12) == 0x12 and self.state in ("NEW", "SYN_ACKED"):
                # Keep the SYN-ACK even if we are still in NEW; connect() will
                # move to ESTAB.  seq = guest ISN, ack = our ISN + 1.
                if (flags & 0x10) and ((ack - ((self.isn + 1) & 0xffffffff)) & 0xffffffff) == 0:
                    self.synack_seq = seq
                    if self.state == "NEW":
                        self.state = "SYN_ACKED"
                    self.cond.notify_all()
                return
            if self.state in ("ESTAB", "SYN_ACKED"):
                if flags & 0x10:                         # ACK
                    if ((ack - self.send_ack) & 0xffffffff) < 0x80000000:
                        self.send_ack = ack
                if payload:
                    # The real screen protocol is one-way, but keep the guest
                    # side correct if it ever sends a byte.
                    self.peer_seq = (seq + len(payload)) & 0xffffffff
                    self.relay.log("guest tcp unexpected payload %d bytes on port %d" %
                                   (len(payload), self.dport))
                    self.send_segment(0x10)
                if flags & 0x01:                         # FIN
                    self.peer_seq = (seq + len(payload) + 1) & 0xffffffff
                    self.send_segment(0x10)
                    self.state = "PEER_FIN"
                self.cond.notify_all()

    def _ack_reached(self, want):
        return ((self.send_ack - want) & 0xffffffff) < 0x80000000 or self.send_ack == want

    def send_all(self, data, mss=1200, segs_per_block=6, timeout=1.5,
                 retries=8):
        off = 0
        block_size = mss * segs_per_block
        while off < len(data):
            with self.cond:
                if self.state != "ESTAB":
                    return False
                base = self.seq
            block = data[off:off + block_size]
            end = (base + len(block)) & 0xffffffff
            ok = False
            for attempt in range(retries):
                with self.cond:
                    if self.state != "ESTAB":
                        return False
                    # Resume from a cumulative ACK inside this block.
                    skip = (self.send_ack - base) & 0xffffffff
                    if skip > len(block):
                        skip = 0
                    for i in range(0, len(block) - skip, mss):
                        start = skip + i
                        seg = block[start:start + mss]
                        self.send_segment(0x18, seq=(base + start) & 0xffffffff,
                                          payload=seg)
                    deadline = time.monotonic() + timeout
                    while time.monotonic() < deadline:
                        if self.state != "ESTAB":
                            if self.state == "PEER_FIN":
                                self.state = "CLOSED"
                            return False
                        if self._ack_reached(end):
                            ok = True
                            break
                        self.cond.wait(min(0.05, max(0.001, deadline - time.monotonic())))
                    if ok:
                        break
            if not ok:
                self.relay.log("guest tcp ACK timeout port=%d sent=%d/%d ack=%08x want=%08x" %
                               (self.dport, off + len(block), len(data),
                                self.send_ack, end))
                return False
            with self.cond:
                self.seq = end
            off += len(block)
        return True

    def close(self):
        with self.cond:
            if self.state == "ESTAB":
                self.send_segment(0x11)                  # FIN+ACK
                self.seq = (self.seq + 1) & 0xffffffff
            self.state = "CLOSED"
            self.closed = True
            self.cond.notify_all()
        self.relay.unregister_conn(self)


class NetRelay:
    def __init__(self, qemu_host, qemu_port, log_path=None, beacon_interval=0.5):
        self.qemu_host = qemu_host
        self.qemu_port = qemu_port
        self.beacon_interval = beacon_interval
        self.log_path = log_path
        self.log_lock = threading.Lock()
        self.log_file = open(log_path, "a", encoding="utf-8") if log_path else None
        self.guest_mac = GUEST_MAC
        self.conns = {}
        self.conn_lock = threading.Lock()
        self.peer_port_next = 51000
        self.guest_udp_port = 45123
        self.guest_udp_seen = False
        self.last_inject = 0.0
        self.last_inject_log = 0.0
        self._pending_reply = None
        self.last_beacon_log = 0.0
        self.last_reply_log = 0.0
        self.udp_sock = None
        self.listeners = {}
        self.stop_event = threading.Event()
        self.link = None
        self.link_lock = threading.Lock()
        self.host_threads = []
        self.active_host_conns = 0
        self.active_lock = threading.Lock()

    def log(self, msg):
        line = "%s %s" % (time.strftime("%H:%M:%S"), msg)
        with self.log_lock:
            if self.log_file:
                self.log_file.write(line + "\n")
                self.log_file.flush()
            else:
                print(line, flush=True)

    def register_conn(self, conn):
        with self.conn_lock:
            self.conns[(conn.dport, conn.sport)] = conn

    def unregister_conn(self, conn):
        with self.conn_lock:
            cur = self.conns.get((conn.dport, conn.sport))
            if cur is conn:
                del self.conns[(conn.dport, conn.sport)]

    def next_peer_port(self):
        with self.conn_lock:
            p = self.peer_port_next
            while any(k[1] == p for k in self.conns):
                p += 1
            self.peer_port_next = p + 1
            if self.peer_port_next > 60000:
                self.peer_port_next = 51000
            return p

    # ---- QEMU stream-netdev framing -------------------------------------
    def connect_qemu(self, timeout=30.0):
        deadline = time.monotonic() + timeout
        last = None
        while time.monotonic() < deadline:
            try:
                s = socket.create_connection((self.qemu_host, self.qemu_port), timeout=2)
                s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                with self.link_lock:
                    self.link = Link(self, s)
                self.log("connected to QEMU netdev %s:%d" %
                         (self.qemu_host, self.qemu_port))
                return True
            except OSError as e:
                last = e
                time.sleep(0.2)
        self.log("could not connect to QEMU netdev: %r" % (last,))
        return False

    def start(self):
        if not self.connect_qemu():
            return False
        self.udp_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.udp_sock.bind((VDJ_HOST, 0))
        self.udp_sock.setblocking(False)
        for port in SCREEN_PORTS:
            ls = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            ls.bind((VDJ_HOST, port))
            ls.listen(16)
            ls.settimeout(0.5)
            self.listeners[port] = ls
        self.link.start()
        threading.Thread(target=self._beacon_loop, daemon=True,
                         name="vdj-beacon").start()
        for port, ls in self.listeners.items():
            threading.Thread(target=self._host_accept_loop, args=(port, ls),
                             daemon=True, name="listen-%d" % port).start()
        self.log("relay running: udp=%s tcp=127.0.0.1:45123-45128 guest_mac=%s" %
                 (self.udp_sock.getsockname(), self.guest_mac.hex()))
        return True

    def on_link_closed(self, old_link):
        """QEMU's socket netdev has been seen to drop the relay's one
        connection early (well before the guest's own network init), then
        accept a fresh one - but nothing reconnected, so every frame sent
        afterwards (discovery replies, raw SYN packets into the guest)
        silently went nowhere. Reconnect in the background so the rest of
        the relay (host-side listeners, the beacon loop) keeps working."""
        with self.link_lock:
            if self.link is not old_link or self.stop_event.is_set():
                return
        threading.Thread(target=self._reconnect_link, daemon=True,
                         name="qemu-net-reconnect").start()

    def _reconnect_link(self):
        if not self.connect_qemu():
            return
        self.link.start()
        self.log("reconnected to QEMU netdev")

    def stop(self):
        self.stop_event.set()
        try:
            if self.udp_sock:
                self.udp_sock.close()
        except OSError:
            pass
        for ls in self.listeners.values():
            try:
                ls.close()
            except OSError:
                pass
        if self.link:
            self.link.close()
        with self.conn_lock:
            for c in list(self.conns.values()):
                c.close()

    # ---- host UDP discovery ---------------------------------------------
    def _beacon_loop(self):
        while not self.stop_event.is_set():
            try:
                self.udp_sock.sendto(BEACON, (VDJ_HOST, 45123))
            except OSError:
                # VDJ not listening yet (or ICMP port-unreachable from a
                # previous packet); keep trying.
                pass
            end = time.monotonic() + self.beacon_interval
            while time.monotonic() < end and not self.stop_event.is_set():
                try:
                    data, addr = self.udp_sock.recvfrom(2048)
                except BlockingIOError:
                    time.sleep(0.01)
                    continue
                except OSError:
                    # On Windows a closed UDP peer produces WSAECONNRESET
                    # (10054) on the next recvfrom.  Do not let that kill the
                    # beacon thread; keep sending to the restarted VDJ.
                    time.sleep(0.05)
                    break
                if data.startswith(REPLY_S):
                    now = time.monotonic()
                    if now - self.last_reply_log >= 2.0:
                        self.log("VDJ discovery reply from %s:%d len=%d" %
                                 (addr[0], addr[1], len(data)))
                        self.last_reply_log = now
                    self.inject_discovery_reply(data)
                else:
                    now = time.monotonic()
                    if now - self.last_reply_log >= 2.0:
                        self.log("host UDP %s:%d len=%d %r" %
                                 (addr[0], addr[1], len(data), data[:40]))
                        self.last_reply_log = now

    def inject_discovery_reply(self, payload):
        now = time.monotonic()
        if now - self.last_inject < 0.2:
            return
        self.last_inject = now
        if not self.guest_udp_seen:
            # The guest may not have broadcast its beacon yet; remember the
            # payload and send it once the guest's first beacon arrives.
            self._pending_reply = payload
            return
        self.link.send(udp_packet(PEER_IP, GUEST_IP, 45123,
                                  self.guest_udp_port, payload))
        if now - self.last_inject_log >= 5.0:
            self.last_inject_log = now
            self.log("injected discovery reply into guest (dst port %d)" %
                     self.guest_udp_port)

    # ---- idle-reset on full disconnect -----------------------------------
    def _send_idle_frame(self, port):
        """Push a solid dark full-screen DrawImageAt frame to one screen port,
        so the guest stops showing stale DJ-app content once every host
        connection has dropped. Raw RGBA, matching the already-proven
        full-screen DrawImageAt path (800x480 size=1536000)."""
        peer_port = self.next_peer_port()
        conn = GuestTcpConn(self, peer_port, port)
        try:
            if not conn.connect(timeout=5.0):
                self.log("idle-reset: guest TCP connect FAILED on %d" % port)
                return
            pixel = bytes((0x08, 0x08, 0x08, 0xff))
            payload = pixel * (800 * 480)
            crc = binascii.crc32(payload) & 0xffffffff
            hdr = ("PioneerDJ=DrawImageAt,width=800,height=480,size=%d,"
                   "dstX=0,dstY=0,dstW=800,dstH=480,crc=%d" % (len(payload), crc)).encode("ascii")
            hdr = hdr + b"\0" * (1024 - len(hdr))
            if conn.send_all(hdr + payload):
                self.log("idle-reset: sent blank frame to port %d" % port)
            else:
                self.log("idle-reset: send failed on port %d" % port)
        finally:
            try:
                conn.close()
            except Exception:
                pass

    def _maybe_send_idle_reset(self):
        with self.active_lock:
            if self.active_host_conns != 0:
                return
        self.log("all screen ports idle; resetting guest screens")
        for port in SCREEN_PORTS:
            if self.active_host_conns != 0:
                return
            self._send_idle_frame(port)

    # ---- host TCP listeners ---------------------------------------------
    def _host_accept_loop(self, port, ls):
        while not self.stop_event.is_set():
            try:
                hs, addr = ls.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            try:
                hs.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            except OSError:
                pass
            threading.Thread(target=self._host_conn, args=(port, hs, addr),
                             daemon=True, name="vdj-%d" % port).start()

    def _host_conn(self, port, hs, addr):
        peer_port = self.next_peer_port()
        conn = GuestTcpConn(self, peer_port, port)
        self.log("VDJ TCP connect on %d from %s:%d -> guest sport=%d" %
                 (port, addr[0], addr[1], peer_port))
        with self.active_lock:
            self.active_host_conns += 1
        try:
            if not conn.connect(timeout=15.0):
                self.log("guest TCP connect FAILED on %d sport=%d state=%s" %
                         (port, peer_port, conn.state))
                return
            total = 0
            # Lightweight stream framing tracker: 1024-byte NUL-padded ASCII
            # header, optionally followed by `size` payload bytes.
            hdrbuf = bytearray()
            payload_left = 0
            hdr_count = 0
            last_cmd = None
            while not self.stop_event.is_set():
                try:
                    data = hs.recv(65536)
                except OSError:
                    break
                if not data:
                    break
                mv = memoryview(data)
                pos = 0
                while pos < len(data):
                    if payload_left > 0:
                        take = min(payload_left, len(data) - pos)
                        payload_left -= take
                        pos += take
                        continue
                    # Collect one header: ends at the first NUL (or 1024).
                    rem = len(data) - pos
                    need = 1024 - len(hdrbuf)
                    chunk = data[pos:pos + min(rem, need)]
                    hdrbuf += chunk
                    pos += len(chunk)
                    nul = hdrbuf.find(b"\0")
                    if nul >= 0 or len(hdrbuf) >= 1024:
                        raw = bytes(hdrbuf[:nul if nul >= 0 else 1024])
                        hdr = raw.decode("ascii", "replace")
                        hdrbuf.clear()
                        hdr_count += 1
                        cmd = hdr.split(",", 1)[0]
                        if hdr_count <= 6 or cmd != last_cmd:
                            self.log("port %d frame#%d header: %s" %
                                     (port, hdr_count, hdr[:200]))
                        last_cmd = cmd
                        for part in hdr.split(",")[1:]:
                            if part.startswith("size="):
                                try:
                                    payload_left = int(part[5:])
                                except ValueError:
                                    pass
                if not conn.send_all(data):
                    self.log("guest send failed on port %d after %d bytes" % (port, total))
                    break
                prev = total
                total += len(data)
                if (total // (256 * 1024)) != (prev // (256 * 1024)):
                    self.log("port %d forwarded %d bytes (headers=%d)" %
                             (port, total, hdr_count))
            self.log("VDJ TCP closed on %d after %d bytes (headers=%d)" %
                     (port, total, hdr_count))
        finally:
            try:
                conn.close()
            except Exception:
                pass
            try:
                hs.close()
            except OSError:
                pass
            with self.active_lock:
                self.active_host_conns -= 1
            threading.Thread(target=self._maybe_send_idle_reset, daemon=True,
                             name="idle-reset").start()

    # ---- guest frames ----------------------------------------------------
    def on_guest_frame(self, frame):
        if len(frame) < 14:
            return
        if frame[12:14] == b"\x08\x06":
            if len(frame) >= 42:
                op = struct.unpack(">H", frame[20:22])[0]
                src_mac = frame[22:28]
                src_ip = frame[28:32]
                tgt_ip = frame[38:42]
                if src_ip == GUEST_IP and src_mac != self.guest_mac:
                    self.guest_mac = src_mac
                    self.log("learned guest mac %s" % src_mac.hex())
                if op == 1 and tgt_ip == PEER_IP:
                    self.link.send(arp_reply(frame[22:28], src_ip))
            return
        if frame[12:14] != b"\x08\x00" or len(frame) < 14 + 20:
            return
        ihl = (frame[14] & 0x0f) * 4
        proto = frame[23]
        src_ip = frame[26:30]
        dst_ip = frame[30:34]
        if src_ip != GUEST_IP:
            return
        l4 = frame[14 + ihl:]
        if proto == 17 and len(l4) >= 8:
            # The guest's discovery beacon is broadcast (dst 192.168.110.255
            # or 255.255.255.255), not addressed to PEER_IP.
            sp, dp, ulen = struct.unpack(">HHH", l4[:6])
            payload = l4[8:8 + max(0, ulen - 8)]
            if payload.startswith(BEACON_S):
                now = time.monotonic()
                self.guest_udp_seen = True
                self.guest_udp_port = sp
                if now - self.last_beacon_log >= 5.0:
                    self.log("guest discovery beacon seen from port %d" % sp)
                    self.last_beacon_log = now
                pending = getattr(self, "_pending_reply", None)
                if pending:
                    self.last_inject = 0.0
                    self.inject_discovery_reply(pending)
            return
        if proto == 6 and dst_ip == PEER_IP and len(l4) >= 20:
            info = parse_tcp(l4)
            with self.conn_lock:
                conn = self.conns.get((info["sport"], info["dport"]))
            if conn is not None:
                conn.on_segment(info["seq"], info["ack"], info["flags"],
                                info["payload"], info["win"])

    def on_host_frame(self, frame):
        """Unused: the guest sends no application payload to the host."""
        return


class Link:
    def __init__(self, relay, sock):
        self.relay = relay
        self.s = sock
        self.send_lock = threading.Lock()
        self.stop = False

    def start(self):
        threading.Thread(target=self._reader, daemon=True, name="qemu-net-rx").start()

    def send(self, frame):
        with self.send_lock:
            try:
                self.s.sendall(struct.pack(">I", len(frame)) + frame)
            except OSError:
                pass

    def _read_exact(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.s.recv(n - len(buf))
            if not chunk:
                return None
            buf += chunk
        return buf

    def _reader(self):
        while not self.stop:
            try:
                hdr = self._read_exact(4)
            except OSError:
                break
            if hdr is None:
                break
            n = struct.unpack(">I", hdr)[0]
            try:
                frame = self._read_exact(n)
            except OSError:
                break
            if frame is None:
                break
            self.relay.on_guest_frame(frame)
        self.relay.log("QEMU netdev link closed")
        if not self.stop:
            self.relay.on_link_closed(self)

    def close(self):
        self.stop = True
        try:
            self.s.close()
        except OSError:
            pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--qemu-host", default="127.0.0.1")
    ap.add_argument("--qemu-port", type=int, default=45240)
    ap.add_argument("--log", default=None)
    ap.add_argument("--interval", type=float, default=0.5)
    args = ap.parse_args()
    relay = NetRelay(args.qemu_host, args.qemu_port, log_path=args.log,
                     beacon_interval=args.interval)
    if not relay.start():
        return 1
    try:
        while True:
            time.sleep(1.0)
    except KeyboardInterrupt:
        pass
    finally:
        relay.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
