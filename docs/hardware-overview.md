# Hardware overview

*(Derived from firmware analysis and cross-checked against the official Pioneer DDJ-RZX service/repair manual, RRV4653.)*

The DDJ-RZX is built around **two separate, independent
system-on-chip processors**, joined by a handful of internal links -
not one unified computer. Understanding this split explains a lot of
the unit's behavior.

## The two main processors

- **A TI Sitara AM335x (ARM Cortex-A8)**, running a small real-time
  OS - identified from its own boot strings as **eSOL NORTi**, a
  commercial Japanese RTOS in the ITRON family also used in other
  Pioneer DJ gear. This chip owns the parts people
  usually think of as "the mixer": the MIDI control surface, the
  crossfader/channel fader/EQ signal routing, the USB-MIDI and
  USB-audio class devices, and coordination with the DSP (below). It
  does **not** run Linux and has no general-purpose filesystem,
  display stack, or network stack of its own beyond what it needs for
  its own USB/MIDI duties.
- **An NXP/Freescale i.MX6 (ARM Cortex-A9)**, running embedded Linux
  (an old distribution - kernel 3.x era). This chip owns the **GUI**:
  rendering to the unit's physical screens (DirectFB-based), decoding
  the JPEG frames that DJ software streams to it over the network
  link described in [`network-protocol.md`](network-protocol.md), and
  presenting a normal Linux userland (init scripts, a shell, standard
  BSP tooling) on its own separate storage.

A PC connects to the unit over a single USB cable, but that cable
actually carries **two separate composite USB devices** - one
Ethernet/network-class device (owned by the i.MX6, carrying the
screen-image protocol) and one audio+MIDI device (owned by the
AM335x side, carrying control surface MIDI and the unit's audio
class). They were clearly built by the same engineering team as a
related, smaller Pioneer DJ product and share a lot of the same
internal plumbing, but they're genuinely two different chips running
two different operating systems.

## Supporting silicon

- **A dedicated DSP (TI C674x family)**, used for audio processing -
  separate again from both ARM chips, fed audio parameter/coefficient
  data from the AM335x side.
- **A panel-scanning microcontroller** (Renesas M16C family) that
  polls the physical buttons, faders, encoders and jog wheels, and
  reports their state up to the AM335x side over an internal serial
  link as a fixed-format status message, several times a second. This
  is the ultimate source of every button/fader/encoder reading the
  rest of the system sees.
- Cross-chip communication between the AM335x and the i.MX6 happens
  over an internal SPI link, used mainly for driving some of the
  physical panel's display elements; there is no evidence of a
  general-purpose high-bandwidth link between the two chips (notably:
  no path exists for streaming decoded PCM audio from one chip's
  world into the other's).

## Confirmed straight from Pioneer's own service manual

Everything above started as an inference from the firmware and the
board images. Pioneer's own official service manual for this unit
turns out to confirm every piece of it explicitly, in its own
component/function table and block diagram:

- The **AM335x-family part used here is specifically an AM3352**, and
  its documented job description is, in full: main microcomputer,
  USB device control, USB hub control, control of the button/encoder
  microcontrollers, **audio processing**, and button/LED control.
- The **i.MX6's** documented job description is just: control for the
  three LCDs, and USB device control. No audio role at all.
- The **audio clock generator** is documented as feeding the AM3352,
  the DSP chips, and the audio ADCs/DACs - the i.MX6 isn't on that
  clock tree either.
- The complete list of signals crossing between the AM335x and the
  i.MX6, read directly off the manual's own block diagram, is: one
  shared SPI bus, one data-ready/interrupt line, one update-mode
  line, one reset line, two USB-VBUS sense lines, and one USB-hub
  select line - nothing resembling an audio path. This independently
  confirms, from the manufacturer's own documentation rather than
  only from firmware analysis, that **no software update could ever
  add a PCM audio path between the two chips** - the wiring to carry
  one simply isn't there.
- The **panel-scanning microcontrollers** are confirmed as **Renesas
  M16C/64A** parts - there are two of them, one per deck half,
  reporting up to the AM335x over a full-duplex, clocked-serial link
  (roughly 1.5 Mbit/s) with CRC-16-protected frames running in both
  directions. Between them they cover 147 physical switches and 4
  relative-motion (jog/rotary-style) channels.

## Kinship with the XDJ-RX

The DDJ-RZX is architecturally very close to the **XDJ-RX**, an
earlier, related Pioneer DJ product - not just a similar product
line, but genuinely shared engineering: the same i.MX6-based Linux
boot chain and general board layout, the same SPI-driven panel/
display pattern described above, and internal build metadata on both
units pointing to a shared lineage between the two firmware trees.
This is also why the XDJ-RX's own published AES decryption key
works on the DDJ-RZX's firmware update files unmodified - see
[`firmware-decryption.md`](firmware-decryption.md). Anyone already
familiar with the XDJ-RX's own (separately documented, e.g. by the
[xdj-rx-tools](https://github.com/thomas-alrek/xdj-rx-tools) project)
internals will recognize a lot of this unit.

## Why this matters for interoperability

Any third-party control-surface mapping only ever talks to the
**AM335x side** over USB-MIDI - that's the only side exposing a MIDI
class device. The screens, by contrast, are driven entirely by
**software running on the connecting PC** (today, officially-licensed
DJ software) pushing rendered image frames to the i.MX6 side's
network listener - the unit itself has no "ask it to draw track info"
API; the *PC* is expected to be the one rendering frames to send. See
[`network-protocol.md`](network-protocol.md) for what's known about
that link.
