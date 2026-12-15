# Factory/service diagnostic mode (RTOS side)

Separate from the Linux-side console described in
[`shell-access.md`](shell-access.md), the AM335x "RTOS" side (see
[`hardware-overview.md`](hardware-overview.md)) contains its own,
completely independent **factory/service diagnostic menu** - a normal
part of the shipped firmware, not something added or injected.

## What it is

The diagnostic menu has around sixteen individual screens, covering
things like:

- Reading back stored calibration/adjustment values
- A confirmation step for exercising the unit's controls (jogs,
  faders, pads, levers) during a factory test pass
- Firmware/version information
- Per-control status (crossfader, levers, pads) and load/boot status

Navigation between screens uses two-control combinations - each
screen has its own specific pair of panel inputs that jumps straight
to it, rather than a simple next/previous list.

## How the unit decides whether to enter it

This part is normal embedded-systems design, not a vulnerability: at
boot, after the panel micro-controller's first status report comes
in, the firmware checks two specific single-bit fields from that
status message. If both read as expected, the unit boots normally. If
either doesn't, the firmware starts the diagnostic-menu task instead
of normal operation.

In other words, this works like the classic "hold a specific button
combination while powering on" service-mode pattern seen on a lot of
consumer electronics - we've confirmed the two specific status bits
and the boot-time logic that branches on them, but have not yet
pinned down **which physical control(s)** those two bits correspond
to, or which way around (holding something vs. not holding it) gets
you into the menu on real hardware. If you work this out on your own
unit, a PR updating this section would be great.

This mode also isn't purely a one-time boot decision - the running
firmware can be told, over its normal internal command mechanism, to
move between a "test" state and a further "confirmed" sub-state
(plausibly tied to the control-confirmation screen above), so it has
some internal state beyond "on/off" too.

## Why this is worth knowing

If you're trying to verify your own unit's hardware health, or just
curious what the device can show you outside of normal DJ software
use, this menu is a real, legitimate diagnostic capability built into
the firmware - it's just not something the normal user-facing power-on
sequence appears to reach under ordinary conditions.
