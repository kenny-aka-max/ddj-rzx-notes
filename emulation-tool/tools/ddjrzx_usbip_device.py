#!/usr/bin/env python3
"""USB/IP virtual DDJ-RZX media device (2b73:0014) prototype.

Serves the reconstructed AM3352 4-interface configuration (finding 133),
device/string descriptors (finding 126), HID report descriptor and
GET_DESCRIPTOR handler (finding 128), and UAC endpoint sample-rate control
(finding 129).  It is a host-side USB/IP device, not a QEMU USB gadget or a
full AM3352 emulator.  Attach it with a USB/IP client such as usbip-win2:

    python tools/ddjrzx_usbip_device.py --listen 127.0.0.1:3240
    usbip.exe attach -r 127.0.0.1 -b 1-1

Use --selftest / tools/ddjrzx_usbip_test.py to validate the protocol without
a Windows USB/IP driver.
"""
import argparse
import atexit
import ctypes
import heapq
import json
import math
import os
import socket
import struct
import sys
import threading
import time
from collections import deque

USBIP_VERSION = 0x0111
OP_REQ_IMPORT, OP_REP_IMPORT = 0x8003, 0x0003
OP_REQ_DEVLIST, OP_REP_DEVLIST = 0x8005, 0x0005
CMD_SUBMIT, CMD_UNLINK, RET_SUBMIT, RET_UNLINK = 1, 2, 3, 4
ECONNRESET, EPIPE = 104, 32
QUEUE_DEPTH = 64
BUSID = b"1-1"
BUSNUM, DEVNUM = 1, 2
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

DEVICE_DESC = bytes.fromhex(
    "12 01 00 02 00 00 00 40 73 2b 14 00 11 01 01 02 00 01")

# Exact 4-interface, configuration-value-1 tree assembled in finding 133.
CONFIG4 = bytes.fromhex(
    "09 02 a1 00 04 01 00 c0 00 "
    "09 04 00 00 00 ff 00 00 00 "
    "09 04 00 01 02 ff 00 00 00 "
    "07 05 01 05 00 04 01 "
    "07 05 82 05 00 04 01 "
    "09 04 01 00 00 01 01 00 00 "
    "09 24 01 00 01 09 00 01 02 "
    "09 04 02 00 02 01 03 00 00 "
    "07 24 01 00 01 3d 00 "
    "06 24 02 01 03 00 "
    "06 24 02 02 01 00 "
    "09 24 03 02 04 01 03 01 00 "
    "09 24 03 01 02 01 01 01 00 "
    "07 05 83 02 00 02 00 "
    "05 25 01 01 02 "
    "07 05 04 02 00 02 00 "
    "05 25 01 01 03 "
    "09 04 03 00 02 03 00 00 00 "
    "09 21 11 01 00 01 22 34 00 "
    "07 05 05 03 10 00 04 "
    "07 05 86 03 10 00 04")
assert len(CONFIG4) == 161

# 3-interface, configuration-value-2 tree (finding 133), kept for tests.
CONFIG3 = bytes.fromhex(
    "09 02 81 00 03 02 00 c0 00 "
    "09 04 00 00 00 01 01 00 00 "
    "09 24 01 00 01 09 00 01 01 "
    "09 04 01 00 02 01 03 00 00 "
    "07 24 01 00 01 3d 00 "
    "06 24 02 01 03 00 "
    "06 24 02 02 01 00 "
    "09 24 03 02 04 01 03 01 00 "
    "09 24 03 01 02 01 01 01 00 "
    "07 05 83 02 40 00 00 "
    "05 25 01 01 02 "
    "07 05 04 02 40 00 00 "
    "05 25 01 01 03 "
    "09 04 02 00 02 03 00 00 00 "
    "09 21 11 01 00 01 22 34 00 "
    "07 05 05 03 10 00 04 "
    "07 05 86 03 10 00 04")
assert len(CONFIG3) == 129

DEVICE_QUALIFIER = bytes.fromhex("0a 06 00 02 00 00 00 40 01 00")


def usb_string(text):
    data = text.encode("utf-16le")
    return bytes([len(data) + 2, DT_STRING]) + data


STR_DESCS = {
    0: bytes.fromhex("04 03 09 04"),
    1: usb_string("Pioneer DJ Corporation"),
    2: usb_string("DDJ-RZX"),
}
HID_DESC = bytes.fromhex("09 21 11 01 00 01 22 34 00")
HID_REPORT = bytes.fromhex(
    "06 a0 ff 09 01 a1 01 09 02 a1 00 06 a1 ff 09 03 09 04 "
    "15 80 25 7f 35 00 45 ff 75 08 95 10 81 02 09 05 09 06 "
    "15 80 25 7f 35 00 45 ff 75 08 95 10 91 02 c0 c0")
assert len(HID_REPORT) == 52

VALID_RATES = (44100, 48000, 96000)

# ---------------------------------------------------------------------------
# Vendor isochronous audio format (finding 158)
#   IF0 alt 1, vendor class 0xFF: EP 0x01 OUT / EP 0x82 IN, async isoch,
#   high speed bInterval=1 (125 us microframe), wMaxPacketSize=1024.
#   Payload (firmware FUN_8002de4c / FUN_8002e638 + DDJ-RZXAudio64.sys):
#   10 channels x 24-bit signed PCM, packed little-endian, interleaved,
#   30 bytes per sample-frame, no header/sync bytes.  Per-microframe frames:
#     44100 Hz: 5/6 pattern, 441 frames per 80 microframes (6 on index % 80 == 0,
#               otherwise 5 on even index / 6 on odd index)
#     48000 Hz: 6 frames (180 bytes)
#     96000 Hz: 12 frames (360 bytes)
# ---------------------------------------------------------------------------
AUDIO_CHANNELS = 10
AUDIO_BYTES_PER_SAMPLE = 3
AUDIO_BYTES_PER_FRAME = AUDIO_CHANNELS * AUDIO_BYTES_PER_SAMPLE  # 30
HIGH_SPEED_MICROFRAME_S = 125e-6
AUDIO_FULL_SCALE = 0x7FFFFF  # 8388607, signed 24-bit max
AUDIO_TONE_FREQS = (440.0, 554.365, 659.255, 880.0, 1108.73,
                    1318.51, 1760.0, 2217.46, 2637.02, 3520.0)
AUDIO_TONE_GAINS = (0.20, 0.20, 0.08, 0.08, 0.08,
                    0.08, 0.08, 0.08, 0.08, 0.08)


def audio_packet_frames(rate, uframe_index):
    """Nominal 10ch sample-frames carried by one high-speed uframe."""
    if rate == 44100:
        if uframe_index % 80 == 0:
            return 6
        return 5 if (uframe_index & 1) == 0 else 6
    if rate == 48000:
        return 6
    if rate == 96000:
        return 12
    raise ValueError("unsupported audio rate %r" % (rate,))


def pack_pcm10_24(frames):
    """Pack 10-channel signed 24-bit frames into interleaved LE wire bytes."""
    out = bytearray()
    for frame in frames:
        if len(frame) != AUDIO_CHANNELS:
            raise ValueError("expected %d channels, got %d" %
                             (AUDIO_CHANNELS, len(frame)))
        for value in frame:
            iv = int(value)
            if iv < -0x800000 or iv > AUDIO_FULL_SCALE:
                raise ValueError("sample %d out of signed 24-bit range" % iv)
            iv &= 0xFFFFFF
            out.append(iv & 0xFF)
            out.append((iv >> 8) & 0xFF)
            out.append((iv >> 16) & 0xFF)
    return bytes(out)


def unpack_pcm10_24(payload):
    """Unpack interleaved 10ch/24-bit LE PCM bytes into tuples of ints."""
    if len(payload) % AUDIO_BYTES_PER_FRAME:
        raise ValueError("payload length %d is not a multiple of %d" %
                         (len(payload), AUDIO_BYTES_PER_FRAME))
    frames = []
    for off in range(0, len(payload), AUDIO_BYTES_PER_FRAME):
        frame = []
        for ch in range(AUDIO_CHANNELS):
            p = off + ch * AUDIO_BYTES_PER_SAMPLE
            v = payload[p] | (payload[p + 1] << 8) | (payload[p + 2] << 16)
            if v & 0x800000:
                v -= 0x1000000
            frame.append(v)
        frames.append(tuple(frame))
    return frames


class ToneGenerator:
    """Fast LUT-based 10-channel test-tone generator for ISO IN 0x82."""

    def __init__(self, rate, base_hz=440.0):
        self.rate = rate
        self.incs = []
        self.phases = [0.0] * AUDIO_CHANNELS
        self.luts = []
        scale = float(base_hz) / 440.0
        for freq, gain in zip(AUDIO_TONE_FREQS, AUDIO_TONE_GAINS):
            self.incs.append(freq * scale * 1024.0 / rate)
            amp = gain * AUDIO_FULL_SCALE
            self.luts.append([
                int(round(amp * math.sin(2.0 * math.pi * j / 1024.0)))
                for j in range(1024)])

    def frames_bytes(self, nframes):
        out = bytearray()
        phases = self.phases
        incs = self.incs
        luts = self.luts
        for _ in range(nframes):
            for ch in range(AUDIO_CHANNELS):
                p = phases[ch]
                v = luts[ch][int(p) & 1023]
                p += incs[ch]
                if p >= 1024.0:
                    p -= 1024.0
                phases[ch] = p
                out.append(v & 0xFF)
                out.append((v >> 8) & 0xFF)
                out.append((v >> 16) & 0xFF)
        return bytes(out)


class StereoWavWriter:
    """Streaming stereo 24-bit PCM WAV writer (L=ch0, R=ch1 downmix)."""

    def __init__(self, path, rate):
        self.path = path
        self.rate = int(rate)
        self.data_bytes = 0
        self.frames = 0
        self.header_bytes = 0
        parent = os.path.dirname(os.path.abspath(path))
        if parent:
            os.makedirs(parent, exist_ok=True)
        self.f = open(path, "wb")
        self._patch_header()

    def _header(self):
        byte_rate = self.rate * 2 * AUDIO_BYTES_PER_SAMPLE
        block_align = 2 * AUDIO_BYTES_PER_SAMPLE
        return (b"RIFF" + struct.pack("<I", 36 + self.data_bytes) +
                b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, self.rate,
                                           byte_rate, block_align, 24) +
                b"data" + struct.pack("<I", self.data_bytes))

    def _patch_header(self, flush=True):
        self.f.seek(0)
        self.f.write(self._header())
        if flush:
            self.f.flush()
        self.f.seek(44 + self.data_bytes)
        self.header_bytes = self.data_bytes

    def flush(self):
        if self.data_bytes != self.header_bytes:
            self._patch_header()

    def write_frames(self, frames):
        buf = bytearray()
        for frame in frames:
            for ch in (0, 1):
                v = int(frame[ch]) & 0xFFFFFF
                buf.append(v & 0xFF)
                buf.append((v >> 8) & 0xFF)
                buf.append((v >> 16) & 0xFF)
        if buf:
            self.f.write(buf)
            self.data_bytes += len(buf)
            self.frames += len(frames)
            # Avoid two seek/flush syscalls per ISO packet: only refresh the
            # RIFF/data header every ~4096 frames (~85 ms at 48 kHz) or when
            # stats/close explicitly flushes it.
            if self.data_bytes - self.header_bytes >= 4096 * 6:
                self._patch_header()

    def close(self):
        try:
            self.flush()
            self.f.close()
        except OSError:
            pass


class AudioStream:
    """State for the 10ch/24-bit vendor isochronous audio endpoints."""

    def __init__(self, device, tone_hz=440.0, out_path=None):
        self.device = device
        self.tone_hz = float(tone_hz)
        self.out_path = out_path
        self.tone = ToneGenerator(device.rates[2], self.tone_hz)
        self.out_pending = bytearray()
        self.out_frames = deque(maxlen=8192)
        self.out_packet_count = 0
        self.out_byte_count = 0
        self.out_frame_count = 0
        self.out_nonzero_frames = 0
        self.in_packet_count = 0
        self.in_byte_count = 0
        self.in_frame_count = 0
        self.in_uframe_index = 0
        self.wav = None
        self.wav_bytes = 0

    @property
    def rate(self):
        return self.device.rates[2]

    def set_rate(self, rate):
        self.tone = ToneGenerator(rate, self.tone_hz)
        self.in_uframe_index = 0
        if self.wav is not None and self.wav.frames == 0:
            self.wav.close()
            self.wav = None

    def reset_stream(self):
        self.out_pending.clear()
        self.in_uframe_index = 0
        self.tone = ToneGenerator(self.rate, self.tone_hz)

    def feed_out_payload(self, payload):
        self.out_packet_count += 1
        self.out_byte_count += len(payload)
        self.out_pending.extend(payload)
        nframes = len(self.out_pending) // AUDIO_BYTES_PER_FRAME
        if nframes <= 0:
            return
        nbytes = nframes * AUDIO_BYTES_PER_FRAME
        raw = bytes(self.out_pending[:nbytes])
        del self.out_pending[:nbytes]
        frames = unpack_pcm10_24(raw)
        self.out_frame_count += len(frames)
        self.out_nonzero_frames += sum(1 for fr in frames if any(fr))
        self.out_frames.extend(frames)
        if self.out_path:
            if self.wav is None:
                self.wav = StereoWavWriter(self.out_path, self.rate)
            self.wav.write_frames(frames)
            self.wav_bytes = self.wav.data_bytes

    def next_in_payload(self, requested_length):
        nominal = audio_packet_frames(self.rate, self.in_uframe_index)
        cap = max(0, requested_length // AUDIO_BYTES_PER_FRAME)
        nframes = min(nominal, cap)
        self.in_uframe_index += 1
        if nframes <= 0:
            return b""
        if self.tone is None:
            self.tone = ToneGenerator(self.rate, self.tone_hz)
        data = self.tone.frames_bytes(nframes)
        self.in_packet_count += 1
        self.in_byte_count += len(data)
        self.in_frame_count += nframes
        return data

    def stats(self):
        if self.wav is not None:
            self.wav.flush()
            self.wav_bytes = self.wav.data_bytes
        return {
            "rate": self.rate,
            "out_packets": self.out_packet_count,
            "out_bytes": self.out_byte_count,
            "out_frames": self.out_frame_count,
            "out_nonzero_frames": self.out_nonzero_frames,
            "in_packets": self.in_packet_count,
            "in_bytes": self.in_byte_count,
            "in_frames": self.in_frame_count,
            "in_uframe_index": self.in_uframe_index,
            "wav": self.out_path,
            "wav_bytes": self.wav_bytes,
        }

    def close(self):
        if self.wav is not None:
            self.wav.close()
            self.wav = None

SYSEX_HDR = bytes.fromhex("f0 00 40 05 00 00 00 14 00")
TAIL_CONST = bytes.fromhex("0f 00 0a 03 04 06 0b 0d 0e 08 0d 08 0e 01 08 04 00 01 0b 0c")
SIMPLE_TYPES = {0x50, 0x03, 0x31, 0x32, 0x33, 0x34}


def fnv1a(data, h=0x811c9dc5):
    for x in data:
        h = (h ^ x) & 0xffffffff
        h = (h * 0x01000193) & 0xffffffff
    return h


def bytes_to_nibbles(data):
    out = bytearray()
    for x in data:
        out.append(x >> 4)
        out.append(x & 0x0f)
    return bytes(out)


def nibbles_to_bytes(nibbles):
    return bytes(((nibbles[i] << 4) | nibbles[i + 1]) & 0xff
                 for i in range(0, len(nibbles) - 1, 2))


def tlv_field(tag, value):
    return bytes([tag, len(value) + 2]) + value


def sysex_msg(typ, payload=b""):
    if typ in SIMPLE_TYPES:
        body = bytes([typ]) + payload
    else:
        body = bytes([typ, len(payload) + 2]) + payload
    return SYSEX_HDR + body + b"\xf7"


def parse_tlv(payload):
    fields = {}
    i = 0
    while i + 1 < len(payload):
        tag, ln = payload[i], payload[i + 1]
        if ln < 2:
            break
        fields[tag] = payload[i + 2:i + ln]
        i += ln
    return fields


def host_name_key(host_name):
    # FUN_80042bc0: first 8 bytes of the host name, padded with "Corporation"
    # if shorter, XOR 0xFF, FNV-1a 32-bit.
    raw = host_name.encode("ascii", "replace")[:8]
    if len(raw) < 8:
        pad = b"Corporation"
        raw = (raw + pad)[:8]
    return fnv1a(bytes(b ^ 0xff for b in raw))


def usb_midi_packetize(midi_bytes):
    """USB-MIDI 4-byte event packets: CIN 4/5/6/7, cable 0."""
    out = bytearray()
    i, n = 0, len(midi_bytes)
    while i < n:
        rem = n - i
        if rem > 3:
            out += bytes([0x04, midi_bytes[i], midi_bytes[i + 1], midi_bytes[i + 2]])
            i += 3
        elif rem == 3:
            out += bytes([0x07, midi_bytes[i], midi_bytes[i + 1], midi_bytes[i + 2]])
            i += 3
        elif rem == 2:
            out += bytes([0x06, midi_bytes[i], midi_bytes[i + 1], 0x00])
            i += 2
        else:
            out += bytes([0x05, midi_bytes[i], 0x00, 0x00])
            i += 1
    return bytes(out)


class MidiHandshake:
    """USB-MIDI SysEx authentication responder matching findings 56-59."""

    def __init__(self, device):
        self.device = device
        self.assembled = bytearray()
        self.state = 0          # 0 idle, 1 waiting for type-0x14 response
        self.host_challenge = None
        self.r5 = None
        self.key = None
        self.authenticated = False
        self.pc_mode = False
        self.last_hello = None
        self.last_ready = 0.0
        self.last_poll = 0.0

    def _queue_msg(self, data):
        self.device.midi_in_queue.append(usb_midi_packetize(data))

    def _reset_session(self):
        self.state = 0
        self.host_challenge = None
        self.r5 = None
        self.key = None
        self.authenticated = False
        self.pc_mode = False
        self.last_hello = None
        self.last_ready = 0.0
        self.last_poll = 0.0

    def feed_usb_midi(self, payload):
        for i in range(0, len(payload) - 3, 4):
            cin = payload[i] & 0x0f
            if cin == 0x04:
                self.assembled += payload[i + 1:i + 4]
            elif cin == 0x05:
                self.assembled.append(payload[i + 1])
            elif cin == 0x06:
                self.assembled += payload[i + 1:i + 3]
            elif cin == 0x07:
                self.assembled += payload[i + 1:i + 4]
            elif cin == 0x0f:
                self.assembled.append(payload[i + 1])
            else:
                self.device.log("MIDI non-sysex cin=%x pkt=%s" %
                                (cin, payload[i:i + 4].hex()))
                continue
            if self.assembled and self.assembled[-1] == 0xf7:
                msg = bytes(self.assembled)
                self.assembled.clear()
                self.handle_midi(msg)

    def handle_midi(self, msg):
        self.device.log("MIDI IN %s" % msg.hex())
        if len(msg) < 11 or msg[:9] != SYSEX_HDR or msg[-1] != 0xf7:
            return
        typ = msg[9]
        if typ in SIMPLE_TYPES:
            if typ == 0x50:
                if len(msg) > 10 and msg[10] == 0x01:
                    # App-present poll.  The real device only re-announces
                    # ready (0x11 02) about once a second while waiting for a
                    # host hello; once authenticated the poll is just a
                    # keepalive and must not trigger another handshake.
                    # However, a different host app may start after the
                    # previous app was killed without sending 50 00; polls are
                    # ~100 ms apart, so a >1 s gap means a new host session.
                    now = time.monotonic()
                    if (self.authenticated and self.last_poll and
                            now - self.last_poll > 1.0):
                        self._reset_session()
                    self.last_poll = now
                    if not self.authenticated and now - self.last_ready >= 0.95:
                        self.last_ready = now
                        self._queue_msg(sysex_msg(0x11, b""))
                elif len(msg) > 10 and msg[10] == 0x00:
                    self._reset_session()
            elif typ == 0x03:
                if len(msg) > 10 and msg[10] == 0x01:
                    self.pc_mode = True
                    self.device.log("MIDI PC mode on")
                elif len(msg) > 10 and msg[10] == 0x00:
                    self.pc_mode = False
            elif typ in (0x31, 0x32, 0x33, 0x34):
                self.device.log("MIDI arm cmd %02x %02x" % (typ, msg[10] if len(msg) > 10 else 0))
            return

        if len(msg) < 11:
            return
        ln = msg[10]
        payload = msg[11:11 + max(0, ln - 2)]
        fields = parse_tlv(payload)
        if typ == 0x12:
            self.authenticated = False
            self.pc_mode = False
            host_name = fields.get(1, b"PioneerDJ").decode("ascii", "replace")
            self.host_challenge = nibbles_to_bytes(fields.get(3, b""))
            self.key = host_name_key(host_name)
            r5 = int.from_bytes(os.urandom(4), "big")
            self.r5 = r5.to_bytes(4, "big")
            key_bytes = self.key.to_bytes(4, "big")
            mac_in = self.host_challenge + bytes(a ^ b for a, b in zip(self.r5, key_bytes))
            mac = fnv1a(mac_in).to_bytes(4, "big")
            body = (tlv_field(1, b"PioneerDJ") + tlv_field(2, b"DDJRZX") +
                    tlv_field(4, bytes_to_nibbles(mac)) +
                    tlv_field(3, bytes_to_nibbles(self.r5)))
            self.state = 1
            # Host hello starts the handshake; a poll poll arriving in the
            # middle must not inject an extra 0x11 and restart the host.
            self.last_ready = time.monotonic()
            self.last_hello = sysex_msg(0x13, body)
            self._queue_msg(self.last_hello)
        elif typ == 0x14:
            if self.r5 is None:
                return
            key_bytes = self.key.to_bytes(4, "big")
            expected = fnv1a(self.r5 + bytes(a ^ b for a, b in zip(self.r5, key_bytes))).to_bytes(4, "big")
            expected_nib = bytes_to_nibbles(expected)
            got_nib = fields.get(4, b"")
            if got_nib == expected_nib:
                self.authenticated = True
                self.state = 3
                self._queue_msg(sysex_msg(0x15, b""))
                self.device.log("MIDI auth accepted")
            else:
                # The real device re-sends its same 0x13 challenge on a bad
                # host response (it does NOT send 0x11).  Treating this as a
                # fresh "ready" made VirtualDJ start a new host hello, which
                # fed a stale-r5 mismatch loop.
                self.device.log("MIDI auth mismatch got=%s expected=%s" %
                                (got_nib.hex(), expected_nib.hex()))
                self.state = 1
                self.authenticated = False
                if self.last_hello:
                    self._queue_msg(self.last_hello)
        else:
            self.device.log("MIDI unhandled type %02x" % typ)


class DdjRzxDevice:
    """Protocol state of the emulated 2b73:0014 media device."""

    def __init__(self, log=None, audio_out_path=None, tone_hz=440.0,
                 realtime=False):
        self.log = log or (lambda s: None)
        self.configuration = 1
        self.alt = {}
        self.rates = {1: 44100, 2: 44100}
        self.audio = AudioStream(self, tone_hz=tone_hz, out_path=audio_out_path)
        self.realtime = realtime
        self._iso_next = {}
        self._iso_last = {0: 0.0, 1: 0.0}
        # Throttle empty MIDI bulk-IN (0x83) / HID interrupt-IN (0x86) polls
        # to realistic sub-ms/1 ms intervals in realtime mode instead of
        # answering them instantly (which makes the host resubmit at ~100k/s).
        self._poll_next = {}
        self.poll_interval = {0x03: 0.0005, 0x06: 0.0005}
        # 7-byte per-device configuration record (finding 116). Initial
        # values are not proven; zero is a neutral placeholder.
        self.config_record = bytearray(7)
        self.midi_in_queue = []
        self.hid_in_queue = []
        self.midi = MidiHandshake(self)
        self.in_counts = {}
        self.profile = {}
        self.sent_profile = {}
        self.lock = threading.Lock()

    def _ok(self, data=b""):
        return 0, data

    def _stall(self):
        return -EPIPE, b""

    def descriptor(self, desc_type, desc_index, length):
        if desc_type == DT_DEVICE and desc_index == 0:
            return self._ok(DEVICE_DESC[:length])
        if desc_type == DT_CONFIG and desc_index == 0:
            cfg = bytearray(CONFIG4)
            return self._ok(bytes(cfg)[:length])
        if desc_type == DT_CONFIG and desc_index == 1:
            return self._ok(CONFIG3[:length])
        if desc_type == DT_STRING:
            data = STR_DESCS.get(desc_index)
            return self._ok(data[:length]) if data else self._stall()
        if desc_type == DT_DEVICE_QUALIFIER and desc_index == 0:
            return self._ok(DEVICE_QUALIFIER[:length])
        if desc_type == DT_OTHER_SPEED and desc_index == 0:
            other = bytearray(CONFIG4)
            other[1] = DT_OTHER_SPEED
            return self._ok(bytes(other)[:length])
        if desc_type == 0x21 and desc_index == 0:      # HID descriptor
            return self._ok(HID_DESC[:length])
        if desc_type == 0x22 and desc_index == 0:      # HID report descriptor
            return self._ok(HID_REPORT[:length])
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
        self.log("control bm=%02x req=%02x val=%04x idx=%04x len=%d data=%s" % (
            bm, req, value, index, length, data.hex()))

        # Standard device requests.
        if kind == 0 and recipient == 0:
            if req == REQ_GET_DESCRIPTOR and direction_in:
                # Descriptor type is in wValue high byte; for HID/report
                # selectors the low byte is the index.
                desc_type, desc_index = value >> 8, value & 0xff
                return self.descriptor(desc_type, desc_index, length)
            if req == REQ_SET_CONFIGURATION and not direction_in:
                self.configuration = value & 0xff
                return self._ok()
            if req == REQ_GET_CONFIGURATION and direction_in:
                return self._ok(bytes([self.configuration]))
            if req == REQ_GET_STATUS and direction_in:
                return self._ok(b"\x01\x00" if value == 0 else b"\x00\x00")
            if req in (REQ_CLEAR_FEATURE, REQ_SET_FEATURE):
                return self._ok()
            return self._stall()

        # Standard interface requests (including HID class GET_DESCRIPTOR
        # with bmRequestType=0x81, recipient interface).
        if kind == 0 and recipient == 1:
            if req == REQ_GET_DESCRIPTOR and direction_in:
                desc_type, desc_index = value >> 8, value & 0xff
                return self.descriptor(desc_type, desc_index, length)
            if req == REQ_SET_INTERFACE and not direction_in:
                self.alt[index] = value
                if index == 0:
                    with self.lock:
                        self.audio.reset_stream()
                return self._ok()
            if req == REQ_GET_INTERFACE and direction_in:
                return self._ok(bytes([self.alt.get(index, 0)]))
            if req == REQ_GET_STATUS and direction_in:
                return self._ok(b"\x00\x00")
            if req in (REQ_CLEAR_FEATURE, REQ_SET_FEATURE):
                return self._ok()
            return self._stall()

        # Endpoint sampling-frequency control (FUN_8002de4c, finding 129).
        # The real DDJ-RZXAudio64.sys sends this as a CLASS endpoint request
        # (bmRequestType 0x22 for SET_CUR / 0xA2 for GET_CUR), while the
        # existing protocol tests also use the standard-endpoint form
        # (0x02/0x82).  Route both through the same rate logic.  wIndex may
        # be either the bare endpoint number (1/2) or the full endpoint
        # address (0x0081/0x0082); selector (wValue >> 8) must be 1.
        if kind in (0, 0x20) and recipient == 2:
            epnum = index & 0x0f
            selector = (value >> 8) & 0xff
            if selector == 1 and epnum in (1, 2):
                rate_index = epnum
                if req == 0x01 and not direction_in:       # SET_CUR
                    if rate_index != 2 or not (1 <= len(data) <= 5):
                        return self._stall()
                    rate = int.from_bytes(data[:4], "little")
                    if rate not in VALID_RATES:
                        return self._stall()
                    self.rates[1] = rate
                    self.rates[2] = rate
                    self.audio.set_rate(rate)
                    self.log("audio: sample rate set to %d Hz" % rate)
                    return self._ok()
                if req == 0x81 and direction_in:           # GET_CUR
                    if length < 3:
                        return self._stall()
                    r = self.rates[rate_index]
                    return self._ok(bytes([r & 0xff, (r >> 8) & 0xff, (r >> 16) & 0xff]))
            if kind == 0 and req == REQ_GET_STATUS and direction_in:
                return self._ok(b"\x00\x00")
            return self._stall()

        # HID class requests to interface 3.
        if kind == 0x20 and recipient == 1:
            if req == 0x0a and not direction_in:          # SET_IDLE
                return self._ok()
            if req == 0x0b and not direction_in:          # SET_PROTOCOL
                return self._ok()
            if req == 0x01 and direction_in:              # GET_REPORT
                with self.lock:
                    if self.hid_in_queue:
                        rep = self.hid_in_queue.pop(0)
                    else:
                        rep = bytes(16)
                return self._ok(rep[:length])
            return self._stall()

        # Vendor-specific DDJ-RZX_Config.exe control protocol (findings 111,
        # 116): SET uses bmRequestType 0x40, bRequest 3, wLength 0; GET uses
        # 0xC0, bRequest 0, wIndex 0x8002, wLength 6.
        if kind == 0x40 and recipient == 0:
            if req == 0x03 and not direction_in and length == 0:
                self.vendor_set(value, index)
                return self._ok()
            if req == 0x00 and direction_in:
                if index == 0x8002 and length >= 6:
                    # Observed status poll response in finding 111.
                    return self._ok(bytes([4, 4, 4, 4, 4, 4])[:length])
                return self._stall()
            return self._stall()

        return self._stall()

    # T[0..21] from finding 116: record[hi-1] = T[lo+1].
    VENDOR_T = (0x00, 0x02, 0x02, 0x00, 0x01, 0x00, 0x00, 0x04, 0x05, 0x06,
                0x07, 0x08, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x0a, 0x0b,
                0x0c, 0x0d)

    def vendor_set(self, value, index):
        hi = (value >> 8) & 0xff
        lo = value & 0xff
        # Accepted request shapes from finding 116 (7-byte config record).
        if index == 0x8002 and lo + 1 < len(self.VENDOR_T):
            ok = ((hi in (1, 2) and lo in (0, 6, 7, 8, 9)) or
                  (hi in (3, 4) and lo in (1, 3, 6, 7, 8, 9)) or
                  (hi == 5 and lo in (7, 8, 9, 10, 14, 17, 18, 19, 20)))
            if ok:
                self.config_record[hi - 1] = self.VENDOR_T[lo + 1]
        elif index == 0x8003 and lo == 0 and 0 <= hi <= 3:
            self.config_record[5] = hi
        elif index == 0x800c and lo == 0 and 0 <= hi <= 1:
            self.config_record[6] = hi
        self.log("vendor set idx=%04x val=%04x record=%s" % (
            index, value, self.config_record.hex()))

    def _next_deadline(self, table, key, now, duration, max_backlog=0.05):
        nxt = table.get(key)
        if nxt is None or nxt < now - max_backlog:
            due = now
        else:
            due = nxt
        table[key] = due + duration
        return due

    def iso_due(self, direction, packets, now=None):
        """Return the wall-clock due time for an ISO completion (no sleep).

        Drift-free absolute deadline schedule: each direction gets 125 us per
        packet (16 packets = 2 ms per URB -> 8000 packets/s), and late wakeups
        do not reset the deadline to 'now' (the sender catches up with a short
        burst instead of permanently losing throughput).  After >50 ms idle the
        schedule resyncs to now to avoid a large catch-up burst.
        """
        if not packets:
            return time.monotonic() if now is None else now
        if now is None:
            now = time.monotonic()
        return self._next_deadline(self._iso_next, direction, now,
                                   packets * HIGH_SPEED_MICROFRAME_S)

    def has_pending_in(self, epnum):
        with self.lock:
            if epnum == 0x03:
                return bool(self.midi_in_queue)
            if epnum == 0x06:
                return bool(self.hid_in_queue)
        return True

    def poll_due(self, epnum, now=None):
        """Due time for MIDI/HID IN, throttling only empty polls."""
        if now is None:
            now = time.monotonic()
        if not self.realtime or epnum not in self.poll_interval:
            return now
        if self.has_pending_in(epnum):
            return now
        interval = self.poll_interval.get(epnum, 0.001)
        return self._next_deadline(self._poll_next, epnum, now, interval,
                                   max_backlog=0.02)

    def endpoint_out(self, ep, payload):
        epnum = ep & 0x7f
        if epnum == 0x01:
            # Isochronous vendor audio OUT: 10ch x 24-bit packed LE PCM.
            with self.lock:
                self.audio.feed_out_payload(payload)
                n = self.audio.out_packet_count
                frames = self.audio.out_frame_count
                nz = self.audio.out_nonzero_frames
                rate = self.audio.rate
            if n <= 3 or n % 40000 == 0:
                self.log("OUT ep01 audio packet #%d len=%d frames=%d nonzero=%d rate=%d" %
                         (n, len(payload), frames, nz, rate))
            return 0
        self.log("OUT ep%02x len=%d data=%s" % (epnum, len(payload), payload[:64].hex()))
        if epnum == 0x04:
            # USB-MIDI bulk OUT: 4-byte cable-0 event packets.
            with self.lock:
                self.midi.feed_usb_midi(payload)
            return 0
        if epnum == 0x05:
            # HID interrupt OUT report.
            with self.lock:
                self.hid_in_queue.append(payload[:16].ljust(16, b"\0"))
            return 0
        return 0

    def endpoint_in(self, ep, length):
        epnum = ep & 0x7f
        if epnum == 0x03:        # bulk IN 0x83 (MIDI)
            out = b""
            with self.lock:
                if self.midi_in_queue:
                    data = self.midi_in_queue[0]
                    if len(data) > length:
                        self.midi_in_queue[0] = data[length:]
                        out = data[:length]
                    else:
                        out = self.midi_in_queue.pop(0)
                n = self.in_counts.get(0x03, 0) + 1
                self.in_counts[0x03] = n
            if out:
                self.log("IN ep83 len=%d data=%s" % (len(out), out[:32].hex()))
            elif n <= 3 or n % 5000 == 0:
                self.log("IN ep83 poll #%d len=%d (empty)" % (n, length))
            return out
        if epnum == 0x06:        # interrupt IN 0x86 (HID)
            out = b""
            with self.lock:
                if self.hid_in_queue:
                    out = self.hid_in_queue.pop(0)[:length]
                n = self.in_counts.get(0x06, 0) + 1
                self.in_counts[0x06] = n
            if out:
                self.log("IN ep86 len=%d data=%s" % (len(out), out[:16].hex()))
            elif n <= 3 or n % 5000 == 0:
                self.log("IN ep86 HID poll #%d len=%d" % (n, length))
            return out if out else bytes(min(length, 16))
        if epnum == 0x02:        # isochronous IN 0x82 (audio)
            with self.lock:
                data = self.audio.next_in_payload(length)
                n = self.audio.in_packet_count
                frames = self.audio.in_frame_count
                rate = self.audio.rate
            if n <= 3 or n % 40000 == 0:
                self.log("IN ep82 audio packet #%d req=%d actual=%d frames=%d rate=%d" %
                         (n, length, len(data), frames, rate))
            return data
        return b""

    def profile_record(self, kind, parse_ns, handle_ns, send_ns, packets=0,
                       sleep_ns=0):
        rec = self.profile.get(kind)
        if rec is None:
            rec = {"count": 0, "parse_ns": 0, "handle_ns": 0,
                   "send_ns": 0, "sleep_ns": 0, "packets": 0}
            self.profile[kind] = rec
        rec["count"] += 1
        rec["parse_ns"] += parse_ns
        rec["handle_ns"] += handle_ns
        rec["send_ns"] += send_ns
        rec["sleep_ns"] += sleep_ns
        rec["packets"] += packets

    def profile_sent(self, kind, due, sent_at):
        rec = self.sent_profile.get(kind)
        if rec is None:
            rec = {"count": 0, "late_ns": 0, "max_late_ns": 0}
            self.sent_profile[kind] = rec
        late = int(max(0.0, sent_at - due) * 1e9)
        rec["count"] += 1
        rec["late_ns"] += late
        if late > rec["max_late_ns"]:
            rec["max_late_ns"] = late

    def stats(self):
        with self.lock:
            st = self.audio.stats()
            st["profile"] = {k: dict(v) for k, v in self.profile.items()}
            st["sent"] = {k: dict(v) for k, v in self.sent_profile.items()}
        return st

    def close(self):
        with self.lock:
            self.audio.close()


# -- USB/IP protocol helpers ---------------------------------------------------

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
    if len(device) < 18 or device[1] != DT_DEVICE:
        raise ProtocolError("not a device descriptor")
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
    out = DEVICE_FIELDS.pack(b"/emulated/ddj-rzx-0014", BUSID, BUSNUM, DEVNUM,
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
    command, seqnum, devid, direction, ep = URB_HEADER.unpack(read_exact(sock, URB_HEADER.size))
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


class PreciseWaiter:
    """High-resolution waitable timer for sub-15 ms USB frame pacing.

    Plain time.sleep()/Condition.wait() on Windows can coalesce short waits
    into ~15.6 ms scheduler ticks (observed as 16ms,0ms,0ms patterns in worker
    threads), which made the audio scheduler send completions in 15 ms bursts.
    CreateWaitableTimerExW(CREATE_WAITABLE_TIMER_HIGH_RESOLUTION) wakes with
    ~0.05-0.1 ms precision for 1-5 ms waits without busy-spinning CPU.
    """

    def __init__(self):
        self.handle = None
        self.k32 = None
        if os.name != "nt":
            return
        try:
            from ctypes import wintypes
            k32 = ctypes.WinDLL("kernel32", use_last_error=True)
            k32.CreateWaitableTimerExW.restype = wintypes.HANDLE
            k32.CreateWaitableTimerExW.argtypes = [
                ctypes.c_void_p, ctypes.c_wchar_p,
                wintypes.DWORD, wintypes.DWORD]
            k32.SetWaitableTimer.argtypes = [
                wintypes.HANDLE, ctypes.POINTER(ctypes.c_int64),
                wintypes.BOOL, ctypes.c_void_p, ctypes.c_void_p,
                wintypes.BOOL]
            k32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
            k32.WaitForSingleObject.restype = wintypes.DWORD
            h = k32.CreateWaitableTimerExW(
                None, None, 0x00000002, 0x001F0003)
            if h:
                self.k32 = k32
                self.handle = h
        except Exception:
            self.handle = None

    def wait(self, seconds):
        if seconds <= 0:
            return
        if self.handle is not None:
            due = ctypes.c_int64(-max(1, int(seconds * 1e7)))
            self.k32.SetWaitableTimer(self.handle, ctypes.byref(due),
                                      False, None, None, False)
            self.k32.WaitForSingleObject(self.handle, 0xFFFFFFFF)
        else:
            time.sleep(seconds)

    def close(self):
        if self.handle is not None and self.k32 is not None:
            try:
                self.k32.CloseHandle(self.handle)
            except Exception:
                pass
        self.handle = None


class ResponseScheduler:
    """Single-writer response queue ordered by wall-clock due time.

    The Session reader must never sleep on pacing/throttling (that serialized
    audio ISO behind MIDI/HID polls and vice versa).  It parses requests and
    builds responses, then hands them here with a due timestamp; this one
    daemon thread performs all socket writes in due-time order.
    """

    def __init__(self, sock, device=None):
        self.sock = sock
        self.device = device
        self.cond = threading.Condition()
        self.heap = []
        self.counter = 0
        self.stop = False
        self.waiter = PreciseWaiter()
        self.thread = threading.Thread(target=self._run, daemon=True,
                                       name="usbip-tx")
        self.thread.start()

    def schedule(self, due, data, kind="resp"):
        with self.cond:
            if self.stop:
                return
            self.counter += 1
            heapq.heappush(self.heap, (due, self.counter, kind, data))
            self.cond.notify()

    def _run(self):
        while True:
            with self.cond:
                if self.stop:
                    return
                if not self.heap:
                    self.cond.wait(0.5)
                    continue
                due, _seq, _kind, _data = self.heap[0]
                now = time.monotonic()
                rem = due - now
                if rem > 0:
                    data = None
                else:
                    due2, _seq2, kind2, data = heapq.heappop(self.heap)
            if data is None:
                # High-resolution timer: cap slice at 5 ms so newly
                # scheduled immediate responses are not delayed long.
                self.waiter.wait(min(max(0.0, rem - 0.0001), 0.005))
                continue
            try:
                self.sock.sendall(data)
                if self.device is not None:
                    self.device.profile_sent(kind2, due2, time.monotonic())
            except OSError:
                with self.cond:
                    self.stop = True
                return

    def close(self):
        with self.cond:
            self.stop = True
            self.heap.clear()
            self.cond.notify_all()
        self.thread.join(timeout=1.0)
        self.waiter.close()


class Session:
    def __init__(self, conn, device):
        self.conn = conn
        self.device = device

    def send(self, data):
        self.conn.sendall(data)

    def serve(self):
        scheduler = ResponseScheduler(self.conn, self.device)
        try:
            while True:
                t0 = time.perf_counter_ns()
                req = parse_urb(self.conn)
                t1 = time.perf_counter_ns()
                now = time.monotonic()
                due = now
                packets = 0
                if isinstance(req, tuple):
                    kind = "unlink"
                    response = ret_unlink(req[1], 0)
                elif req.is_control:
                    kind = "control"
                    status, data = self.device.control(req.setup, req.data)
                    if req.is_in:
                        response = ret_submit(req.seqnum, status, data[:req.length],
                                              actual=min(len(data), req.length))
                    else:
                        response = ret_submit(req.seqnum, status, actual=len(req.data))
                elif req.is_iso:
                    packets = len(req.iso)
                    if self.device.realtime:
                        due = self.device.iso_due(req.direction, len(req.iso), now)
                    iso, data = [], b""
                    for offset, length, _actual, _status in req.iso:
                        if req.is_in:
                            chunk = self.device.endpoint_in(req.ep | 0x80, length)
                            data += chunk
                            iso.append((offset, length, len(chunk), 0))
                        else:
                            chunk = req.data[offset:offset + length]
                            status = self.device.endpoint_out(req.ep, chunk)
                            if status < 0:
                                iso.append((offset, length, 0, status))
                            else:
                                iso.append((offset, length, len(chunk), 0))
                    kind = "iso_in" if req.is_in else "iso_out"
                    response = ret_submit(req.seqnum, 0, data,
                                          actual=len(data) if req.is_in else req.length,
                                          iso=iso, start_frame=req.start_frame)
                elif req.is_in:
                    epnum = req.ep & 0x7f
                    kind = {0x03: "midi_in", 0x06: "hid_in"}.get(epnum, "in_%02x" % epnum)
                    packets = 1
                    if epnum in (0x03, 0x06):
                        due = self.device.poll_due(epnum, now)
                    data = self.device.endpoint_in(req.ep | 0x80, req.length)
                    response = ret_submit(req.seqnum, 0, data[:req.length])
                else:
                    epnum = req.ep & 0x7f
                    kind = {0x04: "midi_out", 0x05: "hid_out"}.get(epnum, "out_%02x" % epnum)
                    packets = 1
                    status = self.device.endpoint_out(req.ep, req.data)
                    response = ret_submit(req.seqnum, status, actual=len(req.data))
                t2 = time.perf_counter_ns()
                scheduler.schedule(due, response, kind)
                t3 = time.perf_counter_ns()
                sleep_ns = int(max(0.0, due - now) * 1e9)
                self.device.profile_record(kind, t1 - t0, t2 - t1, t3 - t2,
                                           packets, sleep_ns)
        except (ConnectionError, OSError, ProtocolError):
            pass
        finally:
            scheduler.close()
            try:
                self.conn.close()
            except OSError:
                pass


class Server:
    def __init__(self, device=None, verbose=True):
        self.device = device or DdjRzxDevice()
        self.info = parse_descriptors(DEVICE_DESC, CONFIG4)
        self.verbose = verbose

    def handle(self, conn):
        try:
            code, busid = parse_op_request(conn)
            if code == OP_REQ_DEVLIST:
                conn.sendall(rep_devlist(self.info))
                return
            reply = rep_import(self.info, busid)
            conn.sendall(reply)
            if len(reply) > OP_HEADER.size:
                if self.verbose:
                    print("client attached to %s" % BUSID.decode(), flush=True)
                Session(conn, self.device).serve()
                if self.verbose:
                    print("client detached", flush=True)
        except (ConnectionError, OSError, ProtocolError) as e:
            if self.verbose:
                print("usbip client error:", e, flush=True)
        finally:
            try:
                conn.close()
            except OSError:
                pass

    def listen(self, address, stop=lambda: False):
        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(address)
        srv.listen(2)
        srv.settimeout(0.5)
        if self.verbose:
            print("usbip: listening on %s:%d, bus id %s" % (*address, BUSID.decode()), flush=True)
        try:
            while not stop():
                try:
                    conn, _ = srv.accept()
                except socket.timeout:
                    continue
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                threading.Thread(target=self.handle, args=(conn,), daemon=True).start()
        finally:
            srv.close()


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--listen", default="127.0.0.1:3240")
    ap.add_argument("--log", action="store_true")
    ap.add_argument("--ctrl-port", type=int, default=3241,
                    help="localhost line-control port for injecting raw USB-MIDI packets")
    ap.add_argument("--audio-out", default=None,
                    help="write a stereo 24-bit WAV of ISO OUT audio (L=ch0, R=ch1)")
    ap.add_argument("--tone-hz", type=float, default=440.0,
                    help="base frequency of the ISO IN 10-channel test tone (default 440 Hz)")
    ap.add_argument("--no-iso-pacing", action="store_true",
                    help="disable real-time 125 us/microframe pacing of ISO URBs")
    args = ap.parse_args(argv[1:])
    host, _, port = args.listen.rpartition(":")
    log = (lambda s: print("%s %s" % (time.strftime("%H:%M:%S"), s), flush=True)) if args.log else None
    device = DdjRzxDevice(log, audio_out_path=args.audio_out,
                          tone_hz=args.tone_hz,
                          realtime=not args.no_iso_pacing)
    atexit.register(device.close)
    if args.ctrl_port:
        threading.Thread(target=control_loop, args=(device, args.ctrl_port),
                         daemon=True).start()
    Server(device).listen((host or "127.0.0.1", int(port)))


def control_loop(device, port):
    """Accept simple text commands on 127.0.0.1:<ctrl-port>:
       raw <hex>   -> queue these bytes as one device->host bulk-IN MIDI packet
       note <status_hex> <note_hex> <vel_hex> -> 4-byte USB-MIDI packet
       Each request gets OK or ERR.
    """
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(8)
    device.log("ctrl: listening on 127.0.0.1:%d" % port)
    while True:
        try:
            conn, _ = srv.accept()
        except OSError:
            break
        try:
            f = conn.makefile("rwb")
            for rawline in f:
                line = rawline.decode("ascii", "replace").strip()
                if not line:
                    continue
                parts = line.split()
                try:
                    if parts[0] == "raw" and len(parts) >= 2:
                        pkt = bytes.fromhex("".join(parts[1:]))
                    elif parts[0] == "note" and len(parts) == 4:
                        status, note, vel = (int(x, 16) for x in parts[1:4])
                        pkt = bytes([0x09, status, note, vel])
                    elif parts[0] == "hid" and len(parts) >= 2:
                        rep = bytes.fromhex("".join(parts[1:]))[:16].ljust(16, b"\0")
                        with device.lock:
                            device.hid_in_queue.append(rep)
                        device.log("CTRL hid IN %s" % rep.hex())
                        f.write(b"OK\n")
                        f.flush()
                        continue
                    elif parts[0] == "stats":
                        st = device.stats()
                        f.write(("OK %s\n" % json.dumps(st, sort_keys=True)).encode())
                        f.flush()
                        continue
                    else:
                        raise ValueError("bad command")
                    with device.lock:
                        device.midi_in_queue.append(pkt)
                    device.log("CTRL midi IN %s" % pkt.hex())
                    f.write(b"OK\n")
                except Exception as e:
                    f.write(("ERR %s\n" % e).encode())
                f.flush()
        except (OSError, ValueError):
            pass
        finally:
            try:
                conn.close()
            except OSError:
                pass


if __name__ == "__main__":
    main(sys.argv)
