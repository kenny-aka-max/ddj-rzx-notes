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

## Full button and knob map (from firmware analysis)

[`data/control-map.csv`](../data/control-map.csv) lists the message for
each button, knob and fader, plain and with SHIFT. It comes from static
analysis of the tables the unit uses to build its MIDI output, so it is
**not confirmed by capture** except where it matches the tables above.

- Channels in that file are numbered **1-16**. `ch1|ch3` means the left
  deck, whichever of decks 1 and 3 is selected; `ch2|ch4` the right deck.
- 14-bit controls are listed by their MSB CC (the LSB is CC + 32).
- The `name_basis` column says how each name is known. Entries without a
  name have a known message but no known physical control yet.
- Not in the file: jog rotation, the dual-deck view notes, the layout
  toggle, performance pads and lights.

To check it on a real unit, see
[`tools/rzx_map_capture.py`](../tools/rzx_map_capture.py).

## Audio channel routing

See [`audio-routing.md`](audio-routing.md) for how the unit's
External Mixer Mode routes USB audio channels, and how it exposes
itself to Windows.

## The unit's "MIDI MODE" setting, and why third-party mappings need "General Mode"

The DDJ-RZX has a firmware-side **MIDI MODE** setting with two values,
**AUTO** and **GENERAL** (factory default: AUTO), found in the unit's own
Utility menu. On real hardware: power the unit on, then press and hold the
**[WAKE UP (UTILITY)]** button for more than one second - the Utility
screen appears on the **center** display (not a deck touchscreen), per the
official service manual (RRV4653 §8.3).

This setting changes which internal handler decodes host→controller
**channel-12, Note-On/CC (status `0x9B`/`0xBB`)** messages - the messages
that drive illumination and the jog-ring/wheel LED ring:

- **GENERAL**: always uses the unit's generic MIDI illumination handler -
  the one that understands the plain CC `0x18`-`0x1B` jog-ring range used
  by this project's and the community's mappings.
- **AUTO**: uses a different, broader Pioneer/rekordbox-specific handler
  **only once a host has completed the SysEx authentication handshake**
  described in [`security-handshake.md`](security-handshake.md) (i.e. only
  for rekordbox or VirtualDJ, which both perform that handshake). Without
  a completed handshake, AUTO silently falls back to the exact same
  generic handler GENERAL always uses.

**Practical effect**: third-party/community MIDI software (Mixxx, this
project's own test tooling, anything that doesn't implement the Pioneer
SysEx handshake) gets the generic illumination handler either way - but
only *reliably* and *explicitly* under **GENERAL**. This is the concrete,
firmware-level reason the existing community Mixxx mapping's own
documentation says "MIDI General Mode required": under AUTO, a future
firmware update or edge case in the handshake session-state check could in
principle shift behavior for unauthenticated hosts, where GENERAL removes
that variable entirely by never consulting the handshake state at all.

### Utility menu items (from the official service manual and firmware strings)

The AM3352 firmware's own utility menu string table lists: **MIDI MODE**,
**CROSS FADER CUT LAG**, **MASTER ATT.**, **BOOTH ATT.**, **PEAK LIMITER**,
**MASTER OUT**, **BOOTH OUT**, **MIC LOW CUT**, **TALK OVER**, **JOG
BRIGHTNESS**, **LCD BRIGHTNESS**, **DEMO / SCREEN SAVER**, **AUTO
STANDBY**, **TOUCH DISPLAY CALIBRATION**, and **VERSION No.** - matching
the official service manual's own user-settings list one-for-one. The
on-screen menu itself is rendered by the i.MX6 side, but populated by a
structured record the AM3352 pushes over the internal SPI bridge described
in [`panel-link-protocol.md`](panel-link-protocol.md); the two underlying
chips' roles for this one settings screen split the same way they do for
everything else in this project - AM3352 owns the data, i.MX6 owns the
pixels.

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

- Most of the control map above has not been checked on a real unit, and
  part of it still has messages without a physical control name.
- Which message lights which lamp, beyond SYNC and MASTER.
- Whether/how a connecting host is expected to identify itself before
  the full control set is "unlocked" - see
  [`security-handshake.md`](security-handshake.md). (Testing suggests
  this handshake is not a hard gate for the control surface itself -
  software that skips it still gets ordinary button/fader/pad
  traffic - but driving the screens does require it; see
  [`screen-protocol.md`](screen-protocol.md).)
