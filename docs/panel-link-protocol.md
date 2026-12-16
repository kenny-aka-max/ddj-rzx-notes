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
