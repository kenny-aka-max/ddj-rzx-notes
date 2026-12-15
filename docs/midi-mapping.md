# MIDI control surface mapping

The DDJ-RZX exposes a standard USB-MIDI class device (on the
AM335x-owned USB interface - see
[`hardware-overview.md`](hardware-overview.md)). This document
summarizes what's been independently confirmed about its MIDI
mapping, separating **confirmed-by-live-capture** facts from
**plausible-but-unconfirmed** ones inherited from community mapping
work for this device (e.g. existing Mixxx-style mappings), since the
two shouldn't be presented with the same confidence.

This is a living document - several control values are still
unidentified. Corrections and additions from anyone else testing
against real hardware are very welcome.

## Channel plan (confirmed)

| MIDI channel(s) | Area |
|---|---|
| 0-3 | Per-deck controls (one channel per deck, 4 decks) |
| 4-5 | FX Unit 1 / FX Unit 2 |
| 6 | General controls / mode switches |
| 7-10 | Performance pads |
| 11 | Illumination / wheel-related LED output |

## Confirmed, by live isolated capture

These were confirmed by operating exactly one control at a time and
watching the resulting MIDI traffic, so there's no ambiguity about
which control produced which message:

| Control | Message |
|---|---|
| Jog wheel rotation | Channel 0 (deck 1), **CC 33**, relative/centered encoding (values cluster around 64; see note below) |
| Jog wheel touch (the touch-sensitive top surface) | Channel 0, **Note 54** on press/release, plus a continuous **CC 34** while held |
| FX TAB button | Channel 4, **Note 64**, clean on/off |
| Channel 1 fader | Channel 0, 14-bit pair: **CC 19** (MSB) / **CC 51** (LSB) |
| Channel 1 EQ High knob | Channel 0, 14-bit pair: **CC 7** (MSB) / **CC 39** (LSB) |

Notes:

- **14-bit CC pairs** follow the standard MIDI convention of pairing
  CC *n* with CC *n+32* for the LSB - nothing custom there, just
  worth calling out explicitly since not every control on this
  device uses it (some are plain 7-bit).
- **Relative/jog-style controls** encode direction and speed as an
  offset from a center value of 64 (`0x40`) rather than an absolute
  position - e.g. a small clockwise nudge might read as 65 or 66,
  counter-clockwise as 63 or 62, rather than a 0-127 absolute
  position.
- CC 7 is reused here for an EQ knob, **not** general MIDI's
  "channel volume" meaning - this device's CC numbering is its own
  scheme, it is not General-MIDI-semantic. Don't assume a CC number's
  usual meaning carries over.
- An isolated FX TAB press reads as **note 64**, not note 74 as an
  earlier community mapping guess had it - if you're porting an
  existing mapping file, double check this one.

## Touch screens (confirmed by live driving/calibration)

All three physical screens are touch-capable and report touch input
as ordinary MIDI, entirely separate from the screen image protocol
itself (see [`screen-protocol.md`](screen-protocol.md); nothing ever
comes back on those TCP sockets in response to a touch):

| Signal | Message |
|---|---|
| Touch press/release, left screen | Channel 7 (status `0x96`), **Note 0x79** |
| Touch press/release, middle screen | Channel 7, **Note 0x7A** |
| Touch press/release, right screen | Channel 7, **Note 0x7B** |
| X position, left/middle/right | Channel 7 (status `0xB6`), 14-bit pair **CC 0x41/0x42/0x43** (MSB) with LSB at `+0x20` |
| Y position, left/middle/right | Channel 7, 14-bit pair **CC 0x4A/0x4B/0x4C** (MSB) with LSB at `+0x20` |

Raw X/Y values map to the 800x480 panel almost exactly 1:1 (only a
small linear correction needed in practice).

## Dual-deck view and view-switching buttons (confirmed)

| Control | Message |
|---|---|
| Dual-deck view, decks 1+3 | Channel 7, **Note 0x7C**, press=on/release=off |
| Dual-deck view, decks 2+4 | Channel 7, **Note 0x7D**, press=on/release=off |
| Deck select | **Note 0x72** (channel = deck-1) |
| Pad-info view | **Note 0x74** |
| Track-info view | **Note 0x75** |
| Time mode (elapsed/remaining) | **Note 0x76** |
| Combo FX view | **Note 0x77** |
| Sampler view | **Note 0x78** |
| Memory-cue info | **Note 0x53** |
| Mixer (middle) deck view | Channel 7, **Note 0x75** |
| Waveform view | Channel 7, **Note 0x74** |
| Vertical/horizontal layout toggle | Channel 7, **Note 0x44** |

## Status LEDs, device-to-host (confirmed)

| Indicator | Message |
|---|---|
| SYNC lit | **Note 0x58**, channel = deck-1, 127=on/0=off |
| MASTER lit | **Note 0x5C**, channel = deck-1, 127=on/0=off |

## Audio channel routing

See [`audio-routing.md`](audio-routing.md) for how the unit's
External Mixer Mode routes USB audio channels, and how it exposes
itself to Windows.

## Reported by community mapping, not yet independently re-confirmed here

The following come from existing third-party control mappings for
this device and look broadly consistent with firmware-side analysis,
but haven't been individually isolated and captured the way the
table above was - treat them as a good starting point, not gospel:

- Performance pads on channels 7-10 use a group/shift encoding
  (which bank/shift state is active changes which notes a given pad
  sends).
- An outer jog-ring / scratch-style control reports relative values
  on the active deck's channel.
- A secondary wheel-related controller number in the `0x18`-`0x1B`
  range has some live support but isn't conclusively tied to one
  specific physical control yet.

## What's still unknown

- A full one-to-one mapping from every physical button/pad/encoder to
  its exact note/CC number is not complete - there are roughly 70+
  distinct values involved in the full control surface and only a
  handful have been isolated and confirmed one at a time so far.
- Whether/how a connecting host is expected to identify itself before
  the full control set is "unlocked" - see
  [`security-handshake.md`](security-handshake.md). (Testing suggests
  this handshake is not a hard gate for the control surface itself -
  software that skips it still gets ordinary button/fader/pad
  traffic - but driving the screens does require it; see
  [`screen-protocol.md`](screen-protocol.md).)
