# Factory/service diagnostic mode (RTOS side)

Separate from the Linux-side console described in
[`shell-access.md`](shell-access.md), the AM335x "RTOS" side (see
[`hardware-overview.md`](hardware-overview.md)) contains its own,
completely independent **factory/service diagnostic menu** - a normal
part of the shipped firmware, not something added or injected. This
is also documented in Pioneer's own official service manual for this
unit, which independently confirms everything below.

## How to get in

Pioneer's own service manual documents powering the unit off, holding
the **left deck's SHIFT button together with its DECK 1 button**, then
powering it on, to bring up a diagnostic menu on the centre screen
instead of the normal UI. Firmware analysis independently identified a
boot-time check that reads two specific bits from the panel's button
scan and, read literally, would enter this mode on *either* button held
alone as well as both together.

**A live test on real hardware did not reproduce this** - holding left
SHIFT alone, left DECK 1 alone, or both together at power-on all
produced a completely normal boot, not the diagnostic menu, on the unit
tested. So treat the procedure above as what Pioneer's documentation
says, not as something independently confirmed working here: either
this particular unit's firmware revision behaves differently than
assumed, the boot-time check reads something more specific than a
simple "either bit held" snapshot of live button state, or the
identification of which two bits correspond to these two buttons needs
revisiting. All of the power-cycles involved are safe and reversible
either way, so there's nothing to be cautious about in trying it
yourself - just don't expect it to necessarily work as described.

**Leaving it is simple and safe**: a `BACK` press, or just
power-cycling the unit again with nothing held, returns to normal
operation. Just looking around costs nothing - the menu's landing
screen is read-only.

There is a **second, separate** power-on combination - holding the
left deck's **SYNC and SHIFT** buttons together while powering on -
that puts the unit into network firmware-update mode instead (the
mode that [`firmware-decryption.md`](firmware-decryption.md)'s update
transfer uses), not the diagnostic menu. The two gestures share the
SHIFT button but are otherwise different combinations with different
destinations.

## What's in the menu

Roughly a dozen individual screens, reached either by stepping through
from the landing screen or by their own dedicated two-button
combination once you're already in service mode. Broadly:

- Read-only screens: stored calibration/adjustment values, full
  firmware/version information for every sub-component (main board,
  panel, DSP, sample-rate converter, LCD controller), and per-control
  status.
- A confirmation pass that walks through exercising every physical
  control (jogs, faders, pads, levers, switches) and checks each one
  responds.
- **Calibration screens** for the crossfader, the performance pads,
  the touch panel, and the LCD brightness - these *write* new
  calibration data when used.
- A **factory reset**.

**Only the calibration screens and the factory reset write anything.**
Everything else - including the landing screen you land on by default
- is read-only. If you're just exploring, stay out of the calibration
and factory-reset screens and a power-cycle afterward leaves the unit
exactly as it was.

## The technical mechanism, briefly

At boot, once the panel microcontroller's first status report comes
in, the firmware checks two specific single-bit fields in that report,
plausibly - but, per the live-test result above, not yet confirmed to
be - two particular physical buttons on the left deck's panel. This is
the classic "hold a button combo while powering on" service-mode
pattern used across a lot of consumer electronics, not a flaw; exactly
what triggers it on this unit is still being pinned down (see the
caveat above).

Once that mode flag is set, the centre screen's content comes from the
same small, structured data record the normal on-screen settings menu
uses internally to describe each row of text (a short list of row
labels and values, sent down the same internal link the rest of the
unit's status/control data travels over). Emulating this mode without
that record present correctly produces a plain black screen - not a
bug, just an empty menu with nothing in it to draw - and feeding the
same record format back in reproduces the real two-column layout
(title bar, left-hand labels, right-hand values) exactly.

The menu also isn't purely a one-time boot decision - the running
firmware can be told, over its normal internal command mechanism, to
move between a "test" state and a further "confirmed" sub-state
(plausibly tied to the all-controls confirmation screen above), so it
carries some internal state beyond a simple on/off flag.

## Why this is worth knowing

If you're trying to verify your own unit's hardware health, confirm a
repair, or just curious what the device can show you outside of normal
DJ software use, this menu is a real, legitimate diagnostic capability
built into the firmware.
