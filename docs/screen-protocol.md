# Screen protocol (fully solved)

This describes the wire protocol used to drive the unit's three
physical screens, confirmed against real hardware and (separately)
reimplemented twice from scratch by independent code - this isn't a
theory, it's a working, repeatable recipe.

## Which port is which screen

| TCP port | Screen |
|---|---|
| 45123 | MIDDLE (mixer/overview) |
| 45124 | LEFT |
| 45125 | RIGHT |

(Ports 45126-45128, which also briefly appear open in a port scan,
are not used by either official application in practice.)

## Message framing

Each of the three sockets carries a continuous stream of
self-contained messages. Every message starts with a fixed
**1024-byte ASCII header**, NUL-padded, in one of three forms:

```
PioneerDJ=DrawImageAt,width=W,height=H,size=N,dstX=X,dstY=Y,dstW=W,dstH=H,crc=C
PioneerDJ=DrawVideo,width=800,height=480,size=N,crc=C
PioneerDJ=ClearVideo
```

- `DrawImageAt` is followed by exactly `size` bytes of raw,
  32-bit-per-pixel image data (`size = width*height*4`).
- `DrawVideo` is followed by exactly `size` bytes of a plain JPEG
  image (standard JFIF headers).
- `ClearVideo` has no payload at all.
- `crc` is **CRC-16/CCITT-FALSE** computed over the payload bytes.
- In practice, the official applications only ever use `ClearVideo`
  followed by repeated `DrawVideo` frames on these three ports -
  `DrawImageAt` exists in the protocol but hasn't been observed in
  normal use.

## Session sequence (confirmed working end-to-end, independently
reimplemented twice)

1. Start the `PDJ-Netsearch` UDP discovery beacon (see
   [`network-protocol.md`](network-protocol.md)).
2. Begin sending a MIDI SysEx keepalive/poll message repeatedly
   (observed roughly every 100-200ms) on its own, continuous basis -
   stopping this makes the device drop the session.
3. Perform the MIDI SysEx challenge-response handshake described in
   [`security-handshake.md`](security-handshake.md).
4. The moment the device accepts the handshake, send four short
   SysEx "arm" commands plus one more start command, **within a few
   milliseconds** of the acceptance (this timing genuinely matters -
   long pauses here can make the device keep re-announcing its own
   "ready" state instead of proceeding). Keep the keepalive from step
   2 running throughout.
5. Shortly after, open the three TCP ports above and begin sending
   `ClearVideo` followed by repeated `DrawVideo` frames, resending
   periodically for as long as you want content shown.

There is also a **lighter variant** that skips the full handshake
(steps 2-4 become just the four arm commands, no challenge-response)
- this only works when another session (official software) has
*already* completed a real handshake and is actively holding it; it
rides alongside that session rather than establishing its own. It
produces nothing on its own.

Two independent custom implementations - one built from raw packet
analysis plus live protocol replay, a second, completely separate
piece of code built from only this document's level of detail with
no shared code between them - have each driven all three real screens
successfully using the above, which is why this is documented with
high confidence rather than as a guess.

## Caveats / what's not covered here

- Only one host can hold the screen session at a time; starting a
  second independent handshake takes the session away from whoever
  held it.
- No USB vendor-specific control transfer is required for any of
  this, despite one appearing incidentally during normal official-
  software startup - that transfer's purpose is unrelated and not
  needed to reproduce this protocol.
- Touch input on these same screens is a separate MIDI event stream,
  not part of this socket protocol at all - see
  [`midi-mapping.md`](midi-mapping.md).
