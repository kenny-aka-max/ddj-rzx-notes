# Panel-link protocol (AM3352 ↔ M16C/64A panel MCUs)

The DDJ-RZX's front-panel controls (buttons, faders, knobs, jog/rotary encoders, and LEDs) are scanned by **two Renesas M16C/64A** microcontrollers (left panel and right panel) rather than wired directly to the main AM3352 SoC.

Both panels run the same core firmware design (the right panel corresponds to the left panel's first 35 scan rows).

## Physical link

- **Bus**: Full-duplex clocked serial (SPI / McSPI1), **~1.5 Mbit/s** (`1,500,000` Hz), 8-bit transfers.
- **Integrity**: Both directions are **CRC-16/CCITT** protected, with one-iteration pipelined framing.

## Status direction (Panel MCU → AM3352)

Each status frame reports the complete panel state:
- **147 physical switches** (scanned across grid × sense-line matrices with debounce — see [`../data/keymatrix_left.tsv`](../data/keymatrix_left.tsv) and [`../data/keymatrix_right.tsv`](../data/keymatrix_right.tsv)).
- **42 ten-bit analog channels** (faders, EQ/FX/trim knobs).
- **4 relative-motion channels** (jog/rotary encoders with signed-delta accumulation).

## Command direction (AM3352 → Panel MCU)

Each command frame drives the panel indicators:
- **LED brightness** (2-bit, 4 steps) and **on/off bitmaps**, CRC-16/CCITT protected.
- The panel MCU acts on two 1-byte command codes; the remaining payload is pass-through LED/level data.

### The LED payload, traced end to end on the AM3352 side

The command frame's LED section breaks down into three distinct pieces,
confirmed by tracing the AM3352 code that builds it (not just observed
on the wire):

- **Two 48-entry, 2-bit brightness banks** (12 bytes each, 4 steps per
  LED) - one straightforward lookup per LED into the panel's RAM state.
- **20 bytes that are *not* ten 16-bit values** (an earlier working
  theory, now corrected) - they're two independent per-state lookup
  tables (12 bytes + 8 bytes) snapshotted fresh into every frame,
  plausibly per-key colour or preset tables; what they actually encode
  semantically isn't established.
- **A 90-bit on/off section** - not a packed arithmetic bitmap, but one
  bit read directly from each of 90 separate single-byte RAM variables,
  plus a couple of fixed constant bits. ~96 LED slots exist, but the
  on/off state behind them is 90 independent flags, not a computed
  value.

**The LED grid shares its layout with the panel's own analog-channel
numbering** (see the status-direction numbering above): the on/off
section is organized as **20 LED triads (60 LEDs) in a 4-row x 5-column
grid, plus one standalone LED**, using the exact same
`row + 4*column (+1 if column > 0)` indexing as the 42-channel analog
block. That's an independent confirmation, from the LED side, that the
panel's physical layout really is organized this way - it isn't just an
artifact of how the analog channels happen to be read.

A further 30 LED triads beyond that first 20 exist in the same on/off
block, driven by other code not traced here, for 30 triads (90 LEDs)
total overall.

### An onboard LED animation, driven by the right panel's jog/encoder pair

One specific 20-triad LED section is driven by a small state machine,
not static values from the host - a self-contained "spinner"/VU-style
animation:

- It's advanced by turning **either of the two right-panel encoders**
  (their signed deltas are summed), walking an index through a
  **55-step, fixed order-table** of LED positions read straight out of
  firmware ROM (not computed) - a deliberately designed show sequence,
  not a simple numeric sweep.
- Holding either of two specific keys switches it into a second mode
  that lights up **pairs of LEDs as a small bar-graph meter**, tracking
  how far the current value has moved from where it was when the key
  was first held, clamped to a fixed range.

### The command-code state machine (panel MCU side)

Tracing the M16C firmware's own receive handler resolves exactly what
the two AM3352-sent command-code values do once they reach the panel:

- The panel firmware runs a **five-state cooperative task machine**
  (power-on/re-init, a 15-way jump-table routine, a run/idle loop, a
  timed GPIO-strobing transition, and a steady-state polling loop).
- **Command code 2** is the only command whose effect is directly
  visible in the decompiled code: it's read and cleared by the run/idle
  state, and is exactly what moves the panel out of that state into the
  timed-transition state - i.e. it's the real-time "do something now"
  trigger from the AM3352 to the panel.
- **Command code 1** is set and cleared by the state machine, but
  nothing in the visible decompiled code ever tests it before clearing
  it - either its real effect lives inside a couple of stub-like
  functions the decompiler couldn't resolve further, or it's presently
  a no-op on this firmware revision. Left as an open question rather
  than guessed at.
- The state machine strobes a small, consistent set of GPIO pins
  (`P6.0`, `P6.4`, `P6.7`, `P7.2-4`, `P8.3` (read), `P8.4`, `P8.7`)
  across its states - plausibly panel-side control-signal handshaking
  separate from the serial link itself, not yet tied to a specific
  physical function.

### Full byte-level frame correlation, both panels, both directions (now independently confirmed from the M16C side)

The M16C/64A firmware images (`sub.bin`/left panel, `eup.bin`/right
panel) have since been fully disassembled (118 and 149 functions
respectively, all switch-jump tables resolved) rather than only
inferred from the AM3352 side. That closes the gap: every frame size
and CRC range below is now confirmed from *both* ends of the link, not
just the ARM side building/parsing it.

| | Left panel | Right panel |
|---|---|---|
| Status frame (panel → AM3352) | **92 bytes**, CRC-16 over all 90 payload bytes (offsets `0x00-0x59`), CRC stored at `0x5A/0x5B` | **108 bytes**, CRC-16 over all 106 payload bytes (offsets `0x00-0x69`), CRC stored at `0x6A/0x6B` |
| Command frame (AM3352 → panel) | 64 bytes (62 data bytes + 2-byte CRC) | 64 bytes (62 data bytes + 2-byte CRC) |
| ARM-side builder/parser | `FUN_8002F9AC` (build) / `FUN_80031970` (parse) | `FUN_8003066C` (build) / `FUN_8002FF2C` (parse) |
| M16C-side builder/handler | status frame built by its own frame-builder function; command frame validated by its own receive handler (both per-panel, mirrored designs on shifted RAM bases) | same design, shifted RAM base and a different handshake-flag pair from the left panel |

Both ends check the CRC the same logical way: the M16C side uses its
own on-chip hardware CRC-16 unit (seeded `0xFFFF`), while the AM3352
side uses an equivalent software CRC-16 table and accepts a frame when
the CRC residue over the *whole* frame (including the frame's own
trailing CRC bytes) comes out to zero. The two panels mirror the same
protocol design with different RAM addresses and GPIO handshake pins,
not a different protocol.

### What's still open

- The semantic meaning of the two per-state lookup tables inside the
  20-byte LED section (likely per-key colour/preset data).
- Which physical silkscreen LED, button or analog control corresponds
  to each bitmap slot, keymatrix row/column, or analog channel (needs
  either the still-unobtained schematics or a live, one-control-at-a-time
  probe - see [`../data/keymatrix_left.tsv`](../data/keymatrix_left.tsv)
  and [`../data/keymatrix_right.tsv`](../data/keymatrix_right.tsv) for
  the current, unlabelled slot layout).
- What command code 1 is actually meant to trigger.
- The tick rate behind the state machine's shared countdown timer.
