#!/usr/bin/env python3
"""
DDJ-RZX Standalone RGB Screen + MIDI Address Display
----------------------------------------------------
Sends solid Red (Left), Green (Middle), and Blue (Right) 800x480 JPEG frames
to the three DDJ-RZX screens over TCP (ports 45124, 45123, 45125) and displays
the most recently pressed MIDI button/control address on the middle screen.

By default, performs the MIDI SysEx handshake, keepalive, and screen-arming
sequence so it can run standalone without Rekordbox or VirtualDJ. Pass
--no-handshake to ride alongside an already-active session.

Note: The SysEx handshake, keepalive, and arming constants below were derived
from wire-protocol analysis of USB/MIDI traffic (Rekordbox & VirtualDJ) for
interoperability—not extracted from firmware binaries.
"""

import argparse
import io
import socket
import struct
import sys
import threading
import time
from collections import deque

import mido
from PIL import Image, ImageDraw, ImageFont

PORT_MIDDLE = 45123
PORT_LEFT = 45124
PORT_RIGHT = 45125
BEACON_PORT = 45123

WIDTH = 800
HEIGHT = 480

BEACON_PAYLOAD = b"PDJ-Netsearch:rekordbox".ljust(256, b"\x00")

SYSEX_HDR = bytes.fromhex("f00040050000001400")
TAIL_CONST = bytes.fromhex("0f000a0304060b0d0e080d080e01080400010b0c")
SIMPLE_TYPES = {0x50, 0x03, 0x31, 0x32, 0x33, 0x34}


def sysex_field(tag: int, val: bytes) -> bytes:
    return bytes([tag, len(val) + 2]) + val


def sysex_msg(typ: int, payload: bytes = b"") -> bytes:
    if typ in SIMPLE_TYPES:
        body = bytes([typ]) + payload
    else:
        body = bytes([typ, len(payload) + 2]) + payload
    return SYSEX_HDR + body + b"\xf7"


def bytes2nib(b: bytes) -> bytes:
    out = bytearray()
    for x in b:
        out.append(x >> 4)
        out.append(x & 0xF)
    return bytes(out)


def pack_nibbles(nibbles: bytes) -> bytes:
    return bytes((nibbles[i] << 4) | nibbles[i + 1] for i in range(0, len(nibbles), 2))


def fnv1a_32(data: bytes) -> int:
    """Standard 32-bit FNV-1a hash."""
    h = 0x811C9DC5
    for b in data:
        h ^= b
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def compute_handshake_response(device_challenge_nibbles: bytes) -> bytes:
    """Compute FNV-1a challenge response (derived from wire-capture interoperability analysis)."""
    p = pack_nibbles(device_challenge_nibbles)
    key = bytes([0x68, 0x01, 0x31, 0xFB])
    xr = bytes(p[i] ^ key[i] for i in range(4))
    h = fnv1a_32(p + xr)
    return bytes2nib(h.to_bytes(4, "big"))


def crc16_ccitt_false(data: bytes) -> int:
    """Compute CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF)."""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def make_header(text: str) -> bytes:
    """Build a 1024-byte NUL-padded ASCII header."""
    raw = text.encode("ascii")
    if len(raw) >= 1024:
        raise ValueError(f"Header too long: {len(raw)} bytes")
    return raw + b"\x00" * (1024 - len(raw))


def render_solid_jpeg(rgb: tuple[int, int, int]) -> bytes:
    """Render a solid-color 800x480 JPEG."""
    img = Image.new("RGB", (WIDTH, HEIGHT), rgb)
    buf = io.BytesIO()
    img.save(buf, format="JPEG", quality=85)
    return buf.getvalue()


def render_middle_jpeg(latest: str, history: list[str]) -> bytes:
    """Render the green middle screen with the pressed MIDI address."""
    img = Image.new("RGB", (WIDTH, HEIGHT), (20, 150, 40))
    draw = ImageDraw.Draw(img)

    try:
        font_title = ImageFont.truetype("arial.ttf", 28)
        font_main = ImageFont.truetype("arialbd.ttf", 48)
        font_hist = ImageFont.truetype("consola.ttf", 22)
    except OSError:
        font_title = ImageFont.load_default()
        font_main = ImageFont.load_default()
        font_hist = ImageFont.load_default()

    draw.text((30, 24), "DDJ-RZX MIDI Monitor (Middle Screen)", fill=(230, 255, 230), font=font_title)
    draw.line((30, 68, WIDTH - 30, 68), fill=(180, 240, 180), width=2)
    draw.text((30, 110), latest, fill=(255, 255, 255), font=font_main)

    y = 210
    draw.text((30, y), "Recent:", fill=(200, 255, 200), font=font_hist)
    y += 32
    for item in history:
        draw.text((30, y), item, fill=(220, 255, 220), font=font_hist)
        y += 28

    buf = io.BytesIO()
    img.save(buf, format="JPEG", quality=85)
    return buf.getvalue()


def send_frame(sock: socket.socket, jpeg_bytes: bytes) -> None:
    """Send a DrawVideo header + JPEG payload."""
    crc = crc16_ccitt_false(jpeg_bytes)
    hdr = make_header(
        f"PioneerDJ=DrawVideo,width={WIDTH},height={HEIGHT},size={len(jpeg_bytes)},crc={crc}"
    )
    sock.sendall(hdr + jpeg_bytes)


class UdpBeacon(threading.Thread):
    """Announce this host to the device once a second over UDP.

    The screen TCP ports (45123-45125) stay closed until the device sees a
    host actively announcing itself this way - the SysEx handshake alone
    does not open them. Confirmed against the real device: without this
    beacon running, the TCP ports never accept a connection no matter how
    long you retry; with it running, they open within about a second.
    """

    def __init__(self, host: str, local_ip: str | None = None, interval: float = 1.0):
        super().__init__(daemon=True)
        self.host = host
        self.interval = interval
        self.stop_event = threading.Event()
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        if local_ip:
            try:
                self.sock.bind((local_ip, BEACON_PORT))
            except OSError as exc:
                print(f"[!] Could not bind beacon to {local_ip}:{BEACON_PORT} ({exc}); "
                      "sending from an ephemeral port instead.")

    def run(self) -> None:
        while not self.stop_event.is_set():
            try:
                self.sock.sendto(BEACON_PAYLOAD, (self.host, BEACON_PORT))
            except OSError as exc:
                print(f"[!] Beacon send failed: {exc}")
            self.stop_event.wait(self.interval)

    def stop(self) -> None:
        self.stop_event.set()
        self.sock.close()


def connect_screen(
    host: str, port: int, name: str, retries: int = 10, retry_delay: float = 1.0
) -> socket.socket | None:
    """Connect to a screen TCP port and send ClearVideo.

    Requires a UdpBeacon already running against this host - see its
    docstring. Retries for a few seconds since the device takes a moment
    to open the port after the beacon starts.
    """
    last_exc: OSError | None = None
    for attempt in range(1, retries + 1):
        try:
            sock = socket.create_connection((host, port), timeout=3.0)
            sock.sendall(make_header("PioneerDJ=ClearVideo"))
            print(f"[+] Connected to {name} ({host}:{port}) on attempt {attempt}")
            return sock
        except OSError as exc:
            last_exc = exc
            if attempt < retries:
                time.sleep(retry_delay)
    print(f"[!] Could not connect to {name} ({host}:{port}) after {retries} attempts: {last_exc}")
    return None


def find_midi_port(ports: list[str], preferred: str | None) -> str | None:
    """Find the DDJ-RZX MIDI port."""
    if not ports:
        return None
    if preferred:
        for p in ports:
            if preferred.lower() in p.lower():
                return p
    for p in ports:
        if "ddj-rzx" in p.lower() or "pioneer" in p.lower():
            return p
    return ports[0]


def format_midi_msg(msg: mido.Message) -> str:
    """Format a MIDI message into a clear address string."""
    ch = getattr(msg, "channel", None)
    if msg.type in ("note_on", "note_off"):
        return f"CH {ch} | NOTE 0x{msg.note:02X} ({msg.note}) | VEL {msg.velocity}"
    if msg.type == "control_change":
        return f"CH {ch} | CC 0x{msg.control:02X} ({msg.control}) | VAL {msg.value}"
    return f"{msg.type.upper()} | {msg}"


def run_handshake(
    midi_out: mido.ports.BaseOutput,
    sysex_queue: deque[bytes],
    stop_event: threading.Event,
    host_name: str = "rekordbox",
) -> threading.Thread | None:
    """Perform SysEx handshake, start keepalive poller, and arm screens."""
    send_lock = threading.Lock()

    def tx(raw: bytes) -> None:
        with send_lock:
            midi_out.send(mido.Message("sysex", data=list(raw[1:-1])))

    def poller() -> None:
        while not stop_event.is_set():
            tx(sysex_msg(0x50, bytes([0x01])))
            stop_event.wait(0.1)

    def wait_for(typ: int, timeout: float) -> bytes | None:
        end = time.time() + timeout
        while time.time() < end:
            while sysex_queue:
                m = sysex_queue.popleft()
                if len(m) >= 11 and m[9] == typ:
                    return m
            time.sleep(0.001)
        return None

    t_poll = threading.Thread(target=poller, daemon=True)
    t_poll.start()
    time.sleep(0.25)
    tx(sysex_msg(0x03, bytes([0x01])))

    if not wait_for(0x11, 3.0):
        print("[!] Handshake: no 0x11 ready response")
        return None

    host_chal = bytes.fromhex("2900000023480000")
    tx(
        sysex_msg(
            0x12,
            sysex_field(1, b"PioneerDJ")
            + sysex_field(2, host_name.encode())
            + sysex_field(3, bytes2nib(host_chal)),
        )
    )

    dev_msg = wait_for(0x13, 2.0)
    if not dev_msg:
        print("[!] Handshake: no 0x13 device hello")
        return None

    payload = dev_msg[9:-1][2:]
    fields: dict[int, bytes] = {}
    i = 0
    while i < len(payload):
        tag, length = payload[i], payload[i + 1]
        fields[tag] = payload[i + 2 : i + 2 + (length - 2)]
        i += length

    resp_nibbles = compute_handshake_response(fields[3])
    tx(
        sysex_msg(
            0x14,
            sysex_field(1, b"PioneerDJ")
            + sysex_field(2, host_name.encode())
            + sysex_field(4, resp_nibbles)
            + sysex_field(5, TAIL_CONST),
        )
    )

    if wait_for(0x15, 2.0):
        print("[+] Handshake accepted (0x15); arming screens...")
        for t in (0x31, 0x32, 0x33, 0x34):
            tx(sysex_msg(t, bytes([0x00])))
        tx(sysex_msg(0x03, bytes([0x01])))
        return t_poll

    print("[!] Handshake: no 0x15 accept")
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description="DDJ-RZX Standalone RGB Screen + MIDI Address Display")
    parser.add_argument("--host", default="169.254.0.1", help="DDJ-RZX IP address (default: 169.254.0.1)")
    parser.add_argument("--midi-port", default=None, help="Substring of MIDI port name")
    parser.add_argument("--fps", type=float, default=5.0, help="Screen refresh rate in Hz (default: 5.0)")
    parser.add_argument("--no-handshake", action="store_true", help="Skip SysEx handshake (ride alongside Rekordbox/VDJ)")
    parser.add_argument("--local-ip", default="192.168.110.254",
                         help="This PC's IP on the DDJ-RZX's USB-network link (default: 192.168.110.254, "
                              "the address it hands out over DHCP); the screen-announce beacon binds to "
                              "this address on UDP port 45123")
    parser.add_argument("--no-beacon", action="store_true",
                         help="Skip the UDP announce beacon (screens will stay closed unless something "
                              "else is already announcing)")
    args = parser.parse_args()

    left_jpg = render_solid_jpeg((220, 30, 30))
    right_jpg = render_solid_jpeg((30, 60, 220))

    state_lock = threading.Lock()
    latest_text = "Waiting for MIDI..."
    history: deque[str] = deque(maxlen=8)
    sysex_queue: deque[bytes] = deque()
    dirty = threading.Event()
    dirty.set()

    in_name = find_midi_port(mido.get_input_names(), args.midi_port)
    out_name = find_midi_port(mido.get_output_names(), args.midi_port)
    midi_in = mido.open_input(in_name) if in_name else None
    midi_out = mido.open_output(out_name) if (out_name and not args.no_handshake) else None

    if midi_in:
        print(f"[+] MIDI input: {in_name}")
    else:
        print("[!] No MIDI input ports found.")

    stop_event = threading.Event()

    def midi_loop() -> None:
        nonlocal latest_text
        if not midi_in:
            return
        while not stop_event.is_set():
            for msg in midi_in.iter_pending():
                if msg.type == "sysex":
                    sysex_queue.append(bytes([0xF0] + list(msg.data) + [0xF7]))
                    continue
                formatted = format_midi_msg(msg)
                print(f"[MIDI] {formatted}")
                with state_lock:
                    latest_text = formatted
                    history.appendleft(formatted)
                dirty.set()
            time.sleep(0.005)

    t_midi = threading.Thread(target=midi_loop, daemon=True)
    t_midi.start()

    if not args.no_handshake and midi_out:
        print(f"[+] Running standalone SysEx handshake on {out_name}...")
        run_handshake(midi_out, sysex_queue, stop_event)
        time.sleep(0.1)

    beacon = None
    if not args.no_beacon:
        print(f"[+] Starting UDP announce beacon to {args.host}:{BEACON_PORT} "
              f"(from {args.local_ip}:{BEACON_PORT}, 1/s)...")
        beacon = UdpBeacon(args.host, local_ip=args.local_ip)
        beacon.start()
        time.sleep(1.2)  # let the device see at least one announce before we try to connect

    sock_left = connect_screen(args.host, PORT_LEFT, "LEFT")
    sock_mid = connect_screen(args.host, PORT_MIDDLE, "MIDDLE")
    sock_right = connect_screen(args.host, PORT_RIGHT, "RIGHT")

    interval = 1.0 / max(args.fps, 0.5)
    print("[*] Running. Press Ctrl+C to stop.")
    try:
        while True:
            if sock_left:
                send_frame(sock_left, left_jpg)
            if sock_right:
                send_frame(sock_right, right_jpg)
            if sock_mid:
                with state_lock:
                    cur = latest_text
                    hist = list(history)
                send_frame(sock_mid, render_middle_jpeg(cur, hist))
            dirty.wait(timeout=interval)
            dirty.clear()
    except KeyboardInterrupt:
        print("\n[*] Stopping...")
    finally:
        stop_event.set()
        if beacon:
            beacon.stop()
        for s in (sock_left, sock_mid, sock_right):
            if s:
                s.close()
        if midi_in:
            midi_in.close()
        if midi_out:
            midi_out.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
