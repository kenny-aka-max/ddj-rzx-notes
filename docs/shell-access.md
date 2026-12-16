# Linux-side serial console

The i.MX6 side of the unit (see
[`hardware-overview.md`](hardware-overview.md)) runs a fairly
ordinary embedded Linux userland. Like a lot of embedded Linux
devices, it spawns a standard login prompt (`getty`) on its serial
debug console every boot - this isn't a bug or a backdoor, it's just
how the init scripts are configured, and it's guaranteed to run every
boot given the kernel's own boot arguments.

Root login is permitted on that console (the system's
login-allowlist includes it, and the root account has a normal,
usable shell rather than a disabled one) - again, a fairly common
leftover from using a generic embedded-Linux board-support package as
a starting point, not something Pioneer specifically added for this
product.

## What this means in practice

To actually get a shell this way, on hardware you own, you would need:

1. **Physical access to the serial console's UART pins** on the
   board, plus a basic 3.3V-logic USB-serial adapter (115200 baud,
   8N1) - this means opening the case; it is not accessible over the
   USB or network connections used for normal operation.
2. **The root account's password** - which is not published here, in
   any form (not the plaintext, not the password hash, not a
   suggested value). The account is secured by a password like any
   normal Linux system; recovering it is left entirely as an exercise
   for whoever wants to pursue it on their own hardware, through
   whatever lawful means they choose (the password itself is not
   something this project obtained or is distributing).

Neither of these is a flaw being disclosed for the first time - a
standard serial-console login prompt with password authentication is
exactly what you'd expect to find on this class of embedded Linux
device, and is intentionally documented here only as a factual
description of existing, ordinary device behavior - not as a
how-to for defeating anything.

## A USB HID shell was looked for, and not found

Some other Pioneer DJ products (reportedly CDJ-2000NXS/NXS2 and
XDJ-1000MK2, likely a different, Renesas SH-based CPU family) are known
to expose a USB HID interface that speaks a simple ASCII command shell
(`$CDJ\r\0` → `Welcome`, then memory read/write commands), with no
case-opening required. By analogy, this unit's USB HID surface was
probed the same way on real hardware.

The DDJ-RZX exposes exactly one non-MIDI HID interface
(`VID=0x2B73 PID=0x0014`, interface 3, vendor usage page `0xFFA0`). It
gave no reply at all to `$CDJ`, `$DDJ`, `$RZX`, `$XDJ` (each with both
`\r\0` and `\r\n`), a bare `?`, `AT`, `help`, or raw NUL bytes - not a
wrong reply, no reply whatsoever. That's consistent with this interface
being a structured binary report channel (LED/button feedback or similar)
rather than a line-based text console, and firmware string analysis
found no matching shell-prompt strings (`"CDJ"`, `"Welcome"`, etc.)
anywhere in the AM3352-side binary either. **No equivalent shell was
found on this product.**

## Why this is worth knowing

If you're trying to understand what level of access is even
theoretically possible on a unit you own - for repair, for
preservation, or just out of curiosity about how it's built - it's
useful to know that a standard login console exists at all, separate
from (and on a completely different processor than) the RTOS-side
diagnostic menu in [`test-mode.md`](test-mode.md). Nothing beyond that
awareness is provided here.
