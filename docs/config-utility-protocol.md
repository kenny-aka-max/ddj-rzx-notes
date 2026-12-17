# DDJ-RZX_Config.exe's wire protocol (fully decoded, firmware side confirmed)

Pioneer's own "DDJ-RZX Setting Utility" (`DDJ-RZX_Config.exe`) - the
app that sets CONTROLLER OUTPUT USB-channel routing, USB output level,
mixer mode, and ASIO buffer size - does **not** talk to the device over
the USB HID interface. A live USB capture (USBPcap) while changing
settings showed it uses plain **USB vendor control transfers on
endpoint 0** against the main composite device (`VID_2B73 PID_0014`)
instead, and tracing the AM3352 firmware's own handler for those
requests confirmed exactly what each one does on the device side.

## The continuous status poll

While the utility's window is open, regardless of whether anything is
being changed, the host sends this roughly every 100ms:

| Field | Value |
|---|---|
| `bmRequestType` | `0xC0` (vendor, device-to-host) |
| `bRequest` | `0x00` |
| `wValue` | `0x0000` |
| `wIndex` | `0x8002` |
| `wLength` | `6` |

In the capture this ran, the 6-byte response was constant
(`04 04 04 04 04 04`) across every setting change tested. Firmware
tracing (below) explains why: **this particular GET does not read back
the routing/level/mixer settings at all** - it reads a separate, 4-entry
runtime status table unrelated to the configuration record. There is no
GET anywhere in the firmware's accepted request set that reads the
routing/level/mixer configuration back.

## Setting a value

Each UI change (a dropdown selection) produces exactly one control
transfer, host-to-device, with **no data stage** - the new value is
carried entirely in `wValue`:

| Field | Value |
|---|---|
| `bmRequestType` | `0x40` (vendor, host-to-device) |
| `bRequest` | `0x03` |
| `wValue` | `(setting index << 8) \| encoded value` |
| `wIndex` | a page/category selector - `0x8002` (channel routing), `0x8003` (USB output level), and `0x800c` (mixer mode) have been observed |
| `wLength` | `0` |

Six real UI changes (five CONTROLLER OUTPUT routing dropdowns, plus the
USB Output Level dropdown) each produced one such transfer, about two
seconds apart, matching the pace of clicking through them by hand. The
high byte of `wValue` looks like it selects which dropdown row changed;
the low byte looks like the new selection's index into that dropdown's
own option list - neither has been mapped against the actual option
text yet. The USB Output Level change used a different `wIndex`
(`0x8003`) from the five routing rows (`0x8002`), matching how it's
visually separated in the tool's own UI. A single, separate command
(`wValue=0x0000`, `wIndex=0x800c`) is the best candidate for the mixer
mode toggle, though only one direction of that toggle showed up in the
capture used here.

**Changing the ASIO buffer size produced no device traffic at all** -
it's a host-side driver setting with nothing for the device to know.

## The firmware side: what each request actually does

Tracing the AM3352 firmware's own EP0 vendor handler confirms the wire
capture above and fills in everything it couldn't show on its own.

Only two request shapes are accepted at all; anything else stalls:

- **SET**: `bmRequestType = 0x40`, `bRequest = 0x03`, `wLength = 0`.
- **GET**: `bmRequestType = 0xC0`, `bRequest = 0x00`.

A SET doesn't write anything directly - it's turned into a small
message and queued for an asynchronous worker task, which then writes
one byte into a **7-byte per-device configuration record** (two such
records exist, one per USB instance slot):

| `wIndex` | Accepted `hi` (`wValue`'s high byte) | Record byte written |
|---|---|---|
| `0x8002` | `1` or `2` | offset `hi-1` (CONTROLLER OUTPUT row 1/2) |
| `0x8002` | `3` or `4` | offset `hi-1` (row 3/4) |
| `0x8002` | `5` | offset `4` (row 5) |
| `0x8003` | `0..3` | offset `5` (USB Output Level - 4 possible values) |
| `0x800c` | `0` or `1` | offset `6` (MIXER MODE - 2 possible values) |
| anything else | - | **silently ignored, no error** |

For the `0x8002` rows, the actual byte stored isn't `wValue`'s low byte
directly - it's looked up through a small internal 22-entry table first,
so the wire value and the stored value differ (e.g. the capture's
`wValue = 0x0106` on row 1 ends up storing a `4` in the record, not a
`6`). The five routing rows each accept more distinct codes than one
capture session will ever exercise by hand (5, 6, 6, 6, and 9 codes
respectively for rows 1 through 5) - there are more routing options in
the firmware than most dropdowns likely show if any are hidden/internal,
though that hasn't been checked against the tool's actual dropdown
lists yet.

**There is no GET anywhere in the accepted request set that reads this
7-byte record back** - confirming why the status poll above never
changes. A few GET pages do exist beyond the one this capture exercised
(`0x8001`, a persistent 16-bit value backed by SPI flash and never seen
touched by this utility; `0x8003`/`0x8004`/`0x8006`, fixed or
instance-flag status bytes) - none of them expose the routing/level/mixer
settings either.

## What's still open

- **Who reads the 7-byte record to actually change the audio routing.**
  An extensive static search of the firmware (ARM and Thumb-2 code, plus
  the separate M16C sub-controller image) found no code anywhere that
  references this record's address - every routing/level/mixer effect
  documented above is inferred from the UI-to-request mapping, not yet
  proven at the audio path itself. This may mean the actual consumer
  lives somewhere not covered by the firmware images examined so far.
- **Full UI-option coverage** - the exact dropdown text for each
  accepted code, beyond the handful one capture session touched by hand.
- **The persistent flash-backed value** (`0x8001`'s GET) - its purpose
  and the code that's supposed to write it weren't identified.
- Whether the vendor HID interface (see
  [`shell-access.md`](shell-access.md)) is used by anything else - this
  utility doesn't touch it at all.

A repeat capture changing exactly one setting at a time, with the exact
before/after UI state noted for each, would resolve the UI-mapping
question directly; the missing consumer would need either a live
on-device trace or firmware material not yet available.