# Host authentication handshake (MIDI SysEx)

Officially-licensed DJ software performs a short challenge/response
exchange with the unit over MIDI SysEx messages shortly after
connecting. This document describes the algorithm, for the sole
purpose of letting **third-party software interoperate** with the
hardware - the same reason Mixxx-style open controller mappings exist
for other Pioneer DJ gear. Nothing here is a secret extracted from the
device; the whole mechanism is derivable by anyone capturing their own
MIDI SysEx traffic between the hardware and the official software,
and this write-up builds on a prior, independent PC-side analysis of
this same handshake ("dev-rzx", a separate community project), which
the firmware-side analysis here matches 6-for-6 against real
captures. The two analyses arrived at the identical algorithm from
opposite directions - one from the device's own firmware, the other
from live debugging of the official PC applications' own code - and
agree byte-for-byte across more than a dozen independent real
sessions total, so this should be treated as solved, not a
hypothesis.

## Message sequence

The exchange uses a fixed 9-byte SysEx header (`F0 00 40 05 00 00 00
14 00`) followed by a one-byte message type, a length byte, a
payload, and a terminating `F7`:

| Type | Direction | Meaning |
|---|---|---|
| `0x11` | device → host | Ready / responds to host's poll |
| `0x12` | host → device | Host hello: name fields + host's own random challenge |
| `0x13` | device → host | Device hello: name fields + device's own random challenge |
| `0x14` | host → device | Host's computed response to the device's challenge, sent immediately after receiving `0x13` |
| `0x15` | device → host | Accepted |

A short, fixed one-byte poll/keepalive message is sent continuously
by the host throughout the session (roughly every 100-200ms); letting
it lapse appears to make the device drop the session.

**Practical note first**: this handshake is not a hard gate - in
current testing, third-party software that *doesn't* perform it (e.g.
existing community MIDI mappings) still works for ordinary control
surface use. It appears to select between two slightly different
internal code paths (one for "authenticated" hosts, one for everyone
else) rather than refusing to talk to unauthenticated software
outright. So implementing this is about reaching full parity with the
official software, not a requirement to get basic control working.

## The algorithm

1. The connecting host sends a SysEx message that includes a
   self-identifying **host name field** (the official software sends
   the literal ASCII string `PioneerDJ`).
2. The device takes that name, pads or truncates it to 8 bytes
   (padding, if needed, with repeating characters from the string
   `Corporation`), then XORs every byte with `0xFF`.
3. It runs the standard **32-bit FNV-1a** hash (offset basis
   `0x811c9dc5`, prime `0x01000193`) over those 8 bytes. The result is
   used as a session key for the rest of the handshake. Note that
   this "key" is **not a hardcoded secret** - it's just a hash of a
   plaintext string the host itself sends on the wire, so there's
   nothing to extract: any implementation can derive it the same way,
   for the same host-name string.
4. The device then generates a random challenge value and sends it to
   the host.
5. Both sides compute `FNV1A(challenge || (challenge XOR key))` (big-
   endian packed) and compare - this is the actual challenge/response
   step. The device also computes and sends its own MAC over the
   host's earlier challenge value using the same construction, so the
   host can verify the device too.
6. A further SysEx field carries an **encrypted 13-bit host
   capability/profile mask**, using a block-cipher scheme (XXTEA) with
   its own fixed key and a simple additive-checksum-plus-complement
   integrity check. **The specific key and constants for this step are
   intentionally not published here** - if you need them for your own
   interoperability work, you'll need to extract them from your own
   lawfully-obtained firmware, the same way this project did.

## Why this matters for interoperability

If you want third-party software to present itself exactly like the
official DJ applications (in case any feature genuinely depends on
the "authenticated" code path), steps 1-5 above are enough to
reproduce the open part of the handshake, using only information the
host itself is expected to send and a standard, public hash function
- no secret material is required for that part. Step 6's capability
mask is a further layer this document deliberately stops short of
providing a working implementation for.
