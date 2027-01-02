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

### XDJ-XZ: a different mixer processor

The related XDJ-XZ shares the real-time OS family, but its "mixer" processor is
not an AM335x. It is a Renesas SH-2A part (SH7268/SH7269 group, big-endian), as
are its two jog-display controllers; its panel controllers are M16C. Pioneer's
published GPL kernel source for that product names them in its board file. Do
not expect AM3352 findings about this processor to carry over.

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

## Storage: NAND flash banks A and B

The i.MX6 side keeps its Linux root filesystem, kernel, and U-Boot
environment on two redundant NAND banks, internally labelled
`bootargs_nand_A` and `bootargs_nand_B`:

- **Bank A** / **Bank B**: each is a full copy of the **kernel image
  only** (`images/uImage`, written to `/dev/mtd3` and `/dev/mtd4`
  respectively - confirmed directly from the updater binary's own
  `"Linux Kernel Bank A"` / `"Linux Kernel Bank B"` strings and its
  `NandDownloader` call sites). The root filesystem (`/dev/mtd5`) and
  every other partition are written once, with no second copy -
  only the kernel gets this redundant-bank treatment.

The bootloader's `bootargs_nand_A` / `bootargs_nand_B` variables tell
it which bank to boot from. The update tool (`NandDownloader` /
`UbootNandDownloader` / `UbifsNandDownloader`) targets a specific
bank when pushing new firmware; a successful write does **not**
automatically flip the active bank unless explicitly commanded to do
so. This is the classic A/B redundancy pattern: an interrupted or bad
flash of bank A can be recovered by telling U-Boot to boot from bank
B instead, and vice versa.

For more on how firmware is pushed to these banks - including the
absence of any internal SHA/signature check that would stop modified
firmware from being re-encrypted and flashed - see
[`firmware-decryption.md`](firmware-decryption.md).

### Selecting which bank boots (`kernel_bank`)

The active bank is controlled by a single U-Boot environment variable,
`kernel_bank`, read at boot time:

| Variable | Value | Meaning |
|----------|-------|---------|
| `kernel_bank` | `A` or `B` | Which NAND bank's kernel to boot |
| `bootargs_nand_A` | `nand read ${loadaddr} 0x500000 0x700000` | Read kernel_a from NAND offset `0x500000` |
| `bootargs_nand_B` | `nand read ${loadaddr} 0xF00000 0x700000` | Read kernel_b from NAND offset `0xF00000` |
| `bootcmd_nand` | `run bootargs_base bootargs_nand bootargs_nand_${kernel_bank}; bootm` | Appends `_A` or `_B` based on `kernel_bank` |

The `partition` layout from `fw_env.txt` confirms the offsets:
`3M(boot),1M(bb1),1M(env),10M(kernel_a),10M(kernel_b),...`

### Full MTD partition table and chip inventory

The complete `mtdparts` line from `fw_env.txt`, with MTD numbers assigned
in the order Linux reads them:

| MTD | Name | Size | Offset |
|---|---|---|---|
| `mtd0` | `boot` | 3 MiB | `0x0000000` |
| `mtd1` | `bb1` | 1 MiB | `0x0300000` |
| `mtd2` | `env` | 1 MiB | `0x0400000` |
| `mtd3` | `kernel_a` (Bank A) | 10 MiB | `0x0500000` |
| `mtd4` | `kernel_b` (Bank B) | 10 MiB | `0x0F00000` |
| `mtd5` | `rootfs` | 30 MiB | `0x1900000` |
| `mtd6` | `data` | 10 MiB | `0x3700000` |
| `mtd7` | `pdj` | 8 MiB | `0x4100000` |
| `mtd8` | `bb2` | 5 MiB | `0x4900000` |
| `mtd9` | `core` | 10 MiB | `0x4E00000` |
| `mtd10` | `gui` | 40 MiB | `0x5800000` |
| `mtd11` | `quickboot` | 122 MiB | `0x8000000` |
| `mtd12` | `bb2` (second, name repeats verbatim in `fw_env.txt`) | 5 MiB | `0xFA00000` |
| `mtd13` | `bbt` | 1 MiB | `0xFF00000` |

That totals exactly 256 MiB, matching the real NAND chip size below.
**Resolved**: `mtd9` ("core" per `fw_env.txt`) is the raw staging target
for `images/gui.tar.gz` (the updater's `GuiRaw` job writes it there as a
plain byte dump, no filesystem), and `mtd10` ("gui") is where that
archive actually ends up mounted - the updater's own `UbifsNandDownloader`
object formats `/dev/mtd10` as UBI and extracts the GUI archive into a
UBIFS volume named `gui` there, and the runtime init script
(`pdj/apl_start`) confirms the same `mtd9 -> mtd10` raw-to-UBIFS pipeline
for the GUI partition (and the analogous `mtd8 -> mtd6` pipeline for
settings). Traced against the Linux 3.0.101 MTD command-line parser
(`cmdlinepart.c`/`mtdpart.c`/`mtdcore.c`), which assigns `/dev/mtdN`
sequentially in `fw_env.txt`'s listed order with no reordering or
skipped entries - matching every other observed `/dev/mtdN` reference in
the firmware (U-Boot mtd0, kernel banks mtd3/mtd4, rootfs mtd5, pdj
mtd7). No live-hardware `/proc/mtd` check was needed; the static
evidence chain is conclusive.

Chip-level sizes, cross-checked against the official service manual's own
part numbers:

| Component | Part | Capacity |
|---|---|---|
| i.MX6 NAND (per screen board) | MX30LF2G18AC-TI / S34ML02G200TFI00 | 2 Gbit = 256 MiB |
| i.MX6 DDR3 (per screen board) | Winbond W631GG6KB-12-K, DDR3-1600 | 1 Gbit = 128 MiB |
| AM3352 DDR3 | IC1802, on EMIF | 1 Gbit = 128 MiB |
| AM3352 boot/program flash | MX29LV640ETTI-70G (NOR, not NAND), on GPMC | 64 Mbit = 8 MiB |
| AM3352 internal OCMC SRAM | on-chip | 64 KiB at `0x40300000` |
| Each DSP's external SDRAM | IC2801 | 256 Mbit = 32 MiB |
| Each M16C panel MCU's ROM image | `sub.bin` (left) / `eup.bin` (right) | 128 KiB each |

Note that the three screens each carry their own i.MX6 + NAND + DDR3 (one
"LCD board" per screen) - these sizes are per-board, not a single shared
pool.

**To check** (on a live unit with serial/U-Boot access):
```
printenv kernel_bank
```

**To switch banks** (on a live unit with serial/U-Boot access):
```
setenv kernel_bank B
saveenv
reset
```

**Status**: Documented from static analysis of `fw_env.txt` inside the
`DDJRZX.UPD` update payload. **Not verified against a live unit** - no
power-on or serial testing was performed. Treat all `kernel_bank` claims
as unverified hypotheses.

### Device-side updater bank logic (`update` binary in `DDJRZX.UPD`)

The device-side updater binary inside `DDJRZX.UPD` contains references
to both banks:

- `kernel_bank` → `Linux Kernel Bank A` → `/dev/mtd3` → `images/uImage`
- `kernel_bank` → `Linux Kernel Bank B` → `/dev/mtd4` → `images/uImage`
- `bootargs_nand_A` / `bootargs_nand_B` are referenced during update
- `fw_setenv` and `fw_printenv` are present — the updater can set and
  read U-Boot environment variables
- `fw_initenv /tmp/fw_env.txt NAND` — the env partition is written
  during updates
- `nandwrite`, `flash_erase`, and `md5sum` verification are used
  for flash writes

**No bank-selection UI was found** in `DDJUpdate.exe` (PC-side) or
`pcupdate.dll` (HID communication layer). Both contain zero references
to `kernel_bank`, `bootargs_nand`, `kernel_a`, `kernel_b`, `env`, or
`bank`. The PC-side updater appears to send the firmware image over
TCP port `10000`, leaving the bank decision to the device-side updater
binary.

**`saveenv` persistence**: U-Boot's `saveenv` command is present with
help text "save environment variables to persistent storage." The `env`
partition (`1M(env)`) exists in the partition map, and the updater
writes `fw_env.txt` to it via `fw_initenv`. However, `saveenv`
surviving a power cycle on a production unit has **not** been
live-tested.

**Status**: All device-side updater findings are from static analysis
of the decrypted update payload. No live hardware verification was
performed.

### Who changes `kernel_bank`?

**Correction (2026-12-18): an earlier pass of this analysis concluded
there was no code path that ever writes `kernel_bank=B`. A direct
re-decompilation of the updater's `main()` function found that
conclusion was wrong** - there is a real toggle, just not a fully
pinned-down one. What's actually there:

- **`kernel_bank=A` is present in `fw_env.txt`** inside `DDJRZX.UPD`.
  The updater copies `fw_env.txt` to `/tmp/fw_env.txt` and runs
  `fw_initenv /tmp/fw_env.txt NAND` early in `main()`, which writes
  every variable in that file - including this one - to the NAND env
  partition. Whether this step alone resets the live bank selector
  back to `A` on every update (independent of anything later in
  `main()`) was not checked directly against the actual shipped
  `fw_env.txt` contents in this pass.
- **Later in the same `main()` function**, in the code path taken for
  a normal (non-dual-target) update, the updater does run:
  ```c
  current = Shell::getEnv("kernel_bank");
  // ... later ...
  if (current.compare(<something>) == 0) { new_value = LITERAL_1; }
  else                                     { new_value = LITERAL_2; }
  Shell::setEnv("kernel_bank", new_value);
  ```
  This is a genuine, data-driven **toggle** - it reads the bank that
  was active, and writes back one of two different values depending
  on a comparison - not a hardcoded reset to a fixed bank. The exact
  text of `LITERAL_1`/`LITERAL_2` (presumably `"A"`/`"B"`, but not
  confirmed) and the comparison target were not resolved from the
  string table alone; they sit in a data/pointer-table region that
  needs a direct memory read in Ghidra to pin down.
- The **dual-target update path** (the one that flashes *both* kernel
  banks in a single run) takes a different branch after the update
  finishes, which runs several shell commands but does **not** call
  `Shell::setEnv("kernel_bank", ...)` at all in that branch. Whether
  `kernel_bank` ends up changed in that case depends entirely on
  whether `fw_initenv`'s earlier write (first bullet above) already
  set it from `fw_env.txt`'s shipped content.

**Conclusion**: `kernel_bank` is not simply hardcoded to `A` by the
updater - there is a real toggle in the normal update path. But the
exact values it toggles between, and the net effect of the dual-target
path, remain open. **This is still unconfirmed on live hardware** - no
power-on or serial testing was performed; treat this as a corrected
but still-incomplete static-analysis finding, not a settled fact.
