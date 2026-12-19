# Running the DDJ-RZX's Linux side under QEMU

This documents a working software emulation of the i.MX6 ("Linux/GUI")
side of the DDJ-RZX, built independently by a companion research
effort using the [`cdj-nxs2-qemu`](https://github.com/Stijn-Jacobs/cdj-nxs2-qemu)
project's approach for Pioneer's i.MX6-based players. The **real**
Pioneer player binary (`lcdapp`) runs, unmodified, inside a QEMU guest -
it is not reimplemented or simulated, just given fake devices to talk
to. This is useful for preservation (running the unit's software
without the hardware) and for safely exploring its behavior without
risking a real device.

Only the i.MX6 Linux side is emulated this way. The AM3352 RTOS side
(panel scanning, audio DSP, MIDI/SysEx, the physical M16C panel MCUs)
is **not** executed - see "What this does not do" below.

## How it works: a real kernel, fake devices

The vendor's own kernel image can't boot on a generic QEMU machine -
it contains Pioneer's i.MX6 board-bring-up code (DDR training, clock
tree, UART/USB/SPI register setup) wired to the *real* chip's memory
addresses, which don't exist on QEMU's generic `virt` board. Booting
it there crashes immediately in an exception loop before anything
useful happens, the same failure mode you'd expect from running the
wrong board's firmware on different hardware.

The working approach instead:

1. Builds a **stock, generic Linux kernel** (kernel.org source, not
   the vendor's) for QEMU's `virt` machine - a kernel with no
   Pioneer-specific hardware assumptions.
2. Repacks the DDJ-RZX's own **initramfs/rootfs** (extracted from the
   already-decrypted firmware update, see
   [`firmware-decryption.md`](firmware-decryption.md)) to run under
   that generic kernel.
3. Pre-loads a small `LD_PRELOAD` shared library (a "stand-in" library,
   the same mechanism `cdj-nxs2-qemu` uses for other Pioneer i.MX6
   players such as the XDJ-RX) that intercepts the handful of
   `open`/`ioctl`/`mmap` calls the real player binary makes to talk to
   hardware, and answers them itself instead of needing real silicon.

The player binary itself (`/root/pdj/lcdapp`) is never patched or
recompiled - every byte of it is the vendor's own code, exactly as
shipped. Only its view of "the hardware" is faked.

### Devices the stand-in library fakes

The real player opens a fixed, small set of devices on boot; each one
needed its own stand-in, worked out by decompiling the player's own
device-access functions:

| Device | What it's for | Stand-in behavior |
|---|---|---|
| `/dev/gpiodrv` | 21 GPIO lines (panel buttons/LEDs) | Reports idle-high |
| `/dev/ak4187_0/1/2-0048` | the three touch controllers | Forwards real mouse/touch events from QEMU's virtual tablet device |
| `/dev/mxc_ipu` | i.MX6 Image Processing Unit (the display pipeline) | Answers the format/config `ioctl`s and backs the frame-buffer `mmap`s with real memory |
| `/dev/fb0`/`fb1`/`fb2`/`fb4` | the unit's framebuffers | `fb0` is blitted to QEMU's own virtio-gpu output so the GUI is visible in a window; the others alias it |
| `/dev/spidev2.0` | the SPI bridge to the AM3352 RTOS (panel/button state) | Answers the player's polls - see "The SPI bridge protocol" below |

With every one of those served, the player boots with **zero hardware
errors** and its GUI genuinely renders on screen in a QEMU window -
confirmed visually, not just inferred from logs. Touch input from the
host's mouse is delivered through to the player's own touch-reading
code and can be observed being read.

## The SPI bridge protocol (i.MX6 ↔ AM3352)

This is the same link described from the firmware's own side in
[`panel-link-protocol.md`](panel-link-protocol.md) (the AM3352 polls
the M16C panel MCUs over SPI); from the i.MX6 Linux side, the player
talks to the AM3352 the same way, over `/dev/spidev2.0` (ECSPI2).
Getting a believable fake response out of the stand-in library turned
out to need three separate fixes, found only by actually running it
and decompiling the real failure paths:

1. **Frame length.** The transfer is **232 bytes** each way, not the
   64 bytes an early guess assumed - the extra ~170 bytes carry panel
   state the UI needs, and a response truncated to 64 bytes left that
   state permanently stale.
2. **A CRC-16/X-25 check on the response.** The player computes a
   CRC-16/X-25 (polynomial 0x8408, same algorithm used on the M16C
   panel frames) over the first 230 bytes of the response and requires
   it to match the 2 trailing CRC bytes, before it will act on the
   response at all. An all-zero or otherwise CRC-invalid response is
   silently discarded (the player just retries), which looked like a
   closed "gate" at first but was actually a plain checksum reject.
3. **A startup gate that opens on its own.** The response is also only
   parsed once a background initialization thread inside the player
   finishes its own startup sequence and sets a ready flag. That gate
   turned out to already open correctly, on its own, once every device
   the player depends on at startup was genuinely served (in particular
   once the touch controllers stopped failing to open) - no patching of
   the player was needed, or should be attempted; an earlier assumption
   that the gate itself needed to be force-opened was based on a
   transient initramfs corruption, not a real blocker.

With all three addressed, the loop closes end-to-end: a synthetic SPI
response reaches the player's parser, passes its CRC check, and
produces a real, visible change in what's drawn on screen - using the
unmodified player binary throughout.

### Response fields identified so far

Decompiling the player's response-parsing function mapped out (at
least) a play/transport-state field, per-deck/mixer state, eight fader
values, several knob/mixer values, jog/encoder position, and multiple
pad/button bit groups, each wired to the Linux-side UI through
edge-triggered handlers (the UI only reacts when a field's value
*changes* between polls, not on a constant value). A systematic sweep
of this field space mapped five distinct top-level screen states; one
renders an empty table/grid layout whose intended row content is not
yet identified, and two produce an all-black frame whose meaning (deck
view vs. an intentionally blank state) is also still open.

## What this does not do

This emulates **only the i.MX6 Linux/GUI side**. It is not a full
emulation of the controller:

- **The AM3352 RTOS** (the side that actually scans the panel MCUs,
  drives the DSP audio path, and owns the USB-MIDI/audio composite
  device real DJ software connects to) is not executed anywhere in
  this setup - stock QEMU has no machine model for that SoC family,
  and building one is a much larger undertaking. Everything the SPI
  bridge "returns" here is synthesized by the stand-in library, not
  produced by real RTOS/panel-MCU code.
- **It does not currently appear to Windows as a USB device at all.**
  QEMU's `virt` machine has no emulated USB gadget controller for the
  guest's own `g_ether` USB-network function to bind to, so the guest
  boots without it being reachable from the host over USB. The
  controller's USB-facing identity is actually two separate devices -
  a network/screen interface and a separate audio+MIDI composite
  interface - and getting either reachable from Windows (so that
  VirtualDJ or rekordbox could in principle talk to the emulated unit)
  would need a USB/IP-style virtual device export, built and tested
  separately; that has not been attempted yet, and the full endpoint
  descriptor set for the audio+MIDI identity is not fully recovered.
- Audio output and MIDI input/output are not connected to anything
  (no sound card is configured in the guest).

None of this is a dead end - it's accurately staged, unfinished work,
not a wall. The next concrete steps that were identified are: pinning
down the two still-ambiguous screen states, and (separately,
optionally) prototyping a USB/IP export of the controller's real
USB identity so that host-side DJ software could eventually be tested
against the emulated unit over the network/screen path first.

## Reproducing this

You will need your own lawful copy of the DDJ-RZX firmware, already
decrypted per [`firmware-decryption.md`](firmware-decryption.md) -
this guide does not provide firmware, keys, or any extracted binary.

1. Build toolchain: a Linux-capable build environment (MSYS2/MinGW64
   on Windows works) with a C compiler, `make`/`ninja`/`meson`, and
   `clang`+`lld` (used to cross-build the guest kernel); the
   [Zig](https://ziglang.org/) compiler (used to build the stand-in
   library against an older glibc ABI matching the firmware's
   userland).
2. Clone [`cdj-nxs2-qemu`](https://github.com/Stijn-Jacobs/cdj-nxs2-qemu)
   and run its own build pipeline (`build.sh source patches vm linux`)
   to get a patched `qemu-system-arm`, a stock Linux guest kernel, and
   the base stand-in library.
3. Write a model profile for the DDJ-RZX (`MODEL_LAUNCH=vm`,
   `MODEL_LINUX_FAMILY=imx6-pdj`, player path `/root/pdj/lcdapp`),
   following the pattern of that project's existing i.MX6 player
   profiles (e.g. the XDJ-RX one).
4. Add two new stand-in device kinds to serve `/dev/spidev2.0` and
   `/dev/mxc_ipu` as described above - these are specific to this
   controller and aren't in the upstream project.
5. Rebuild the initramfs from your own decrypted firmware's
   `rootfs.cramfs` + `pdj.tar.gz` + `gui.tar.gz`, unmodified.
6. Boot. A roughly 800x480 display mode hint
   (`video=Virtual-1:800x480` on the kernel command line) avoids a
   cropped 640x480 default window.

This is a from-scratch build process, not a one-command script -
expect to iterate on the stand-in library the same way this was
originally worked out, by watching the serial console for the next
device the player tries to open and failing on, and decompiling what
it expected.
