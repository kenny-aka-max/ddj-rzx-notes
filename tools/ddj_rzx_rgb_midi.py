#!/usr/bin/env python3
"""
DDJ-RZX RGB Screen + MIDI Address Display
-----------------------------------------
Sends solid Red (Left), Green (Middle), and Blue (Right) 800x480 JPEG frames
to the three DDJ-RZX screens over TCP (ports 45124, 45123, 45125) and displays
the most recently pressed MIDI button/control address on the middle screen.

Note: Assumes an active screen session (either via official software or a
separate handshake/keepalive client).
"""

import argparse
import io
import os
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

WIDTH = 800
HEIGHT = 480

SYSEX_HDR = [0x00, 0x40, 0x05, 0x00, 0x00, 0x00, 0x14, 0x00]


def fnv1a_32(data: bytes) -> int:
    """Standard 32-bit FNV-1a hash."""
    h = 0x811C9DC5
    for b in data:
        h ^= b
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def derive_session_key(host_name: str = "PioneerDJ") -> int:
    """Derive 32-bit FNV-1a session key from host name (padded with 'Corporation', XOR 0xFF)."""
    pad = "Corporation"
    raw = host_name.encode("ascii")[:8]
    while len(raw) < 8:
        raw += pad[len(raw) % len(pad)].encode("ascii")
    xored = bytes(b ^ 0xFF for b in raw)
    return fnv1a_32(xored)


def compute_challenge_response(challenge: int, key: int) -> int:
    """Compute FNV1A(challenge || (challenge XOR key)) big-endian."""
    return fnv1a_32(struct.pack(">II", challenge, challenge ^ key))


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


def connect_screen(host: str, port: int, name: str) -> socket.socket | None:
    """Connect to a screen TCP port and send ClearVideo."""
    try:
        sock = socket.create_connection((host, port), timeout=3.0)
        sock.sendall(make_header("PioneerDJ=ClearVideo"))
        print(f"[+] Connected to {name} ({host}:{port})")
        return sock
    except OSError as exc:
        print(f"[!] Could not connect to {name} ({host}:{port}): {exc}")
        return None


def find_midi_port(preferred: str | None) -> str | None:
    """Find the DDJ-RZX MIDI input port."""
    ports = mido.get_input_names()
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


def main() -> int:
    parser = argparse.ArgumentParser(description="DDJ-RZX RGB Screen + MIDI Address Display")
    parser.add_argument("--host", default="169.254.0.1", help="DDJ-RZX IP address (default: 169.254.0.1)")
    parser.add_argument("--midi-port", default=None, help="Substring of MIDI input port name")
    parser.add_argument("--fps", type=float, default=5.0, help="Screen refresh rate in Hz (default: 5.0)")
    args = parser.parse_args()

    left_jpg = render_solid_jpeg((220, 30, 30))
    right_jpg = render_solid_jpeg((30, 60, 220))

    state_lock = threading.Lock()
    latest_text = "Waiting for MIDI..."
    history: deque[str] = deque(maxlen=8)
    dirty = threading.Event()
    dirty.set()

    midi_port_name = find_midi_port(args.midi_port)
    midi_in = None
    if midi_port_name:
        print(f"[+] Opening MIDI input: {midi_port_name}")
        midi_in = mido.open_input(midi_port_name)
    else:
        print("[!] No MIDI input ports found; running screen test without MIDI.")

    sock_left = connect_screen(args.host, PORT_LEFT, "LEFT")
    sock_mid = connect_screen(args.host, PORT_MIDDLE, "MIDDLE")
    sock_right = connect_screen(args.host, PORT_RIGHT, "RIGHT")

    stop_event = threading.Event()

    def midi_loop() -> None:
        nonlocal latest_text
        if not midi_in:
            return
        while not stop_event.is_set():
            for msg in midi_in.iter_pending():
                if msg.type == "sysex":
                    continue
                formatted = format_midi_msg(msg)
                print(f"[MIDI] {formatted}")
                with state_lock:
                    latest_text = formatted
                    history.appendleft(formatted)
                dirty.set()
            time.sleep(0.01)

    t_midi = threading.Thread(target=midi_loop, daemon=True)
    t_midi.start()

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
                mid_jpg = render_middle_jpeg(cur, hist)
                send_frame(sock_mid, mid_jpg)
            dirty.wait(timeout=interval)
            dirty.clear()
    except KeyboardInterrupt:
        print("\n[*] Stopping...")
    finally:
        stop_event.set()
        for s in (sock_left, sock_mid, sock_right):
            if s:
                s.close()
        if midi_in:
            midi_in.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
