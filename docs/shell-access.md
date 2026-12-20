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
   USB or network connections used for normal operation. The exact
   init-script chain that always brings this console up is ordinary
   and worth naming precisely, since it shows there's no special
   trigger or hidden mode involved: `/etc/inittab` has a `respawn`
   entry for `/etc/rc.d/rc_mxc.S`, which runs `getty -L ttymxc0 115200
   vt100` whenever the kernel's own boot argument
   (`console=ttymxc0,115200`, present in every firmware version
   examined) names that port - it's the kernel's primary console, not
   an optional add-on.
2. **The root account's password** - which is not published here, in
   any form (not the plaintext, not the password hash, not a
   suggested value), **even though this project has since located the
   exact `/etc/shadow` entry for it** while examining the decrypted
   filesystem. The reason for withholding it specifically: that entry
   is baked into the shipped firmware image itself, so it is very
   likely identical across *every* DDJ-RZX unit in circulation, not
   unique to one person's hardware - publishing a crackable credential
   here would be publishing a skeleton key for other people's units,
   not just documenting your own. If you own a unit and want serial
   shell access to it, the entry is sitting in plain text in your own
   decrypted firmware's `/etc/shadow` (reachable by the same decryption
   process documented in [`firmware-decryption.md`](firmware-decryption.md));
   read it from there yourself and crack or replace it locally with
   ordinary tools (`hashcat`/`john`), rather than relying on a copy
   published for the world.

Neither of these is a flaw being disclosed for the first time - a
standard serial-console login prompt with password authentication is
exactly what you'd expect to find on this class of embedded Linux
device, and is intentionally documented here only as a factual
description of existing, ordinary device behavior - not as a
how-to for defeating anything.

## No other way in over the network

A full audit of the decrypted filesystem's `rc.conf` service list and
the actual binaries present confirms there is no network-reachable
shell path at all: `dropbear`, `sshd`, `boa` (the listed HTTP
server), and `telnetd` are all named in `rc.conf` but their binaries
are simply **absent** from this build - they were never installed,
not disabled. `inetd.conf` lists a handful of legacy service entries
but `inetd` itself is never started. The only genuinely active network
service, beyond the update-mode ports already documented elsewhere, is
the per-screen `imageRecv` image stream (see
[`screen-protocol.md`](screen-protocol.md)). The separate
`recv_image`/`serve_image` UDP-multicast manufacturing-line
flash-recovery tool exists in the filesystem but is dormant - nothing
starts it during normal operation.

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

Following up statically: the HID report descriptor itself decodes to two
16-byte vendor-page reports (usages 3/4 for Input, 5/6 for Output, both
plain signed-byte arrays) - no report IDs, no text-framing fields, just
raw bytes. The USB transfer-handling code behind that endpoint was fully
traced end to end and found to be entirely generic, direction/transfer-
type bookkeeping shared by every endpoint on the device - nothing
endpoint-specific, no command parser, no ASCII comparison anywhere in
it. That closes the one remaining gap in this analysis (a block of
transfer-queue functions that earlier passes couldn't fully account
for) with the same answer as the rest of it: a structured binary report
channel, not a shell.

## Why this is worth knowing

If you're trying to understand what level of access is even
theoretically possible on a unit you own - for repair, for
preservation, or just out of curiosity about how it's built - it's
useful to know that a standard login console exists at all, separate
from (and on a completely different processor than) the RTOS-side
diagnostic menu in [`test-mode.md`](test-mode.md). Nothing beyond that
awareness is provided here.
