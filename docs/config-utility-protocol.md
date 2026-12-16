# DDJ-RZX_Config.exe's wire protocol (partially reverse engineered)

Pioneer's own "DDJ-RZX Setting Utility" (`DDJ-RZX_Config.exe`) - the
app that sets CONTROLLER OUTPUT USB-channel routing, USB output level,
mixer mode, and ASIO buffer size - does **not** talk to the device over
the USB HID interface. A live USB capture (USBPcap) while changing
settings shows it uses plain **USB vendor control transfers on
endpoint 0** against the main composite device
(`VID_2B73 PID_0014`) instead.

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
(`04 04 04 04 04 04`) across every setting change tested - the response
format isn't understood yet.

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

## What's not covered here

- The exact `wValue` encoding for each dropdown's full option list.
- The `wIndex` page map beyond the three values above.
- The status-poll response format.
- Whether the vendor HID interface (see
  [`shell-access.md`](shell-access.md)) is used by anything else - this
  utility doesn't touch it at all.

A repeat capture changing exactly one setting at a time, with the exact
before/after UI state noted for each, would resolve the open questions
directly.
