# Boot and peripherals (AM3352 side)

[← All documents](README.md)

How the real-time side brings the hardware up. This is from static analysis of
the firmware; it has not been checked with probes on the board, and several
items are identifications rather than certainties.

## Start-up

- A separate second-stage bootloader runs first. It turns off the caches and
  memory management unit, sets up the DDR3 memory interface, then starts the
  main image.
- Register use in the bootloader and the start-up routines matches the TI
  AM335x family, agreeing with the service manual.
- The main program then runs one initialisation routine per subsystem (power,
  flash, LEDs, clocks, serial buses, encoders, analog inputs, USB, controls).

## Peripherals

| Part | What was found |
|---|---|
| Power management | Very likely a TI TPS65910: the I2C address matches and 6 of 7 register names fit. One register does not |
| Flash | Holds saved settings; two are turned into timeout values at start |
| LEDs | Some are driven straight from the AM3352's GPIO0 and GPIO1 pins (six named pins); panel LEDs go through the [panel link](panel-link-protocol.md) |
| Knobs and faders (analog) | Read through the chip's two hardware SPI controllers, one converter channel set each |
| Rotary encoders | Positions are read from an external programmable-logic device over the memory bus; three channels found. A fault is logged instead of reporting a value |
| Clocks | A routine generates clocks with selectable bus, channel, frequency and count; not fully decoded |
| Second I2C bus | A further chip at address `0x60`, not identified |
| USB | The device side is a separate driver module with its own table of operations |

## Panel microcontroller firmware

The update carries images for both panel microcontrollers (M16C), left and
right, built from a shared template. Each has a second "B" image which is a
different build, not a plain backup copy. How the panels talk to the main chip
is in [panel link protocol](panel-link-protocol.md).

## Still open

- The identity of the chip at I2C address `0x60`.
- Which named LED pin lights which LED on the case.
- The clock routine's full behaviour.
