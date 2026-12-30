# DDJ-RZX Reverse Engineering Notes

Independent, unofficial research notes on the Pioneer DJ **DDJ-RZX**
controller/mixer, written from static and dynamic analysis of the
unit's publicly-downloadable firmware updater and live, read-only
observation of a personally-owned unit. The goal is **interoperability
and preservation** - understanding the control surface, network
protocols, and platform well enough that third-party software
(Mixxx-style open mappings, home-brew tools, long-term preservation
efforts) can support this hardware, and so this knowledge doesn't
disappear if official support ever ends.

This repository follows the same spirit as other community hardware
research projects for Pioneer DJ / AlphaTheta gear, such as
[xdj-rx-tools](https://github.com/thomas-alrek/xdj-rx-tools) for the
XDJ-RX.

## New: the DDJ-RZX screens under rekordbox 7

**v2.3:** a CDJ-3000 style theme, on-screen settings and working Sound Color FX.

<img src="docs/images/rb7-v23-cdj-middle-2deck.jpg" alt="CDJ-3000 theme, middle screen" width="49%">
<img src="docs/images/rb7-v23-cdj-side-left.jpg" alt="CDJ-3000 theme, side screen" width="49%">

![Left, middle and right screens drawn from a running rekordbox 7, shown in the included emulator](docs/images/rb7-screens-emulator.png)

rekordbox 7 does not drive this controller's screens. [`rb7-screens/`](rb7-screens/)
does: waveforms for two or four decks, track and folder browser, stem controls,
hot and memory cues, Pad FX and sampler names, BEAT FX and RELEASE FX, track
details and touch.

<p>
<img src="docs/images/rb7-waveforms.jpg" alt="Waveforms on the middle screen" width="32%">
<img src="docs/images/rb7-browse.jpg" alt="Track list with artist, BPM and key" width="32%">
<img src="docs/images/rb7-stems-4.jpg" alt="Stem controls on a side screen" width="32%">
</p>

More in [the screenshots](rb7-screens/README.md#screenshots).

- **Download and install:** see [Releases](../../releases) and the
  [install guide](rb7-screens/README.md#install). Built-in maps for rekordbox
  7.3.0 and 7.2.20.
- **Another rekordbox version:** [mapping guide](rb7-screens/docs/REMAPPING.md)
  (written so an AI assistant can follow it) and
  [data map](rb7-screens/docs/DATA-MAP.md).
- **No controller:** the included emulator shows the screens on your PC.

It records the memory offsets and class names of rekordbox needed for
interoperability, and includes no rekordbox or firmware files or code.
Its code is [MIT-licensed](rb7-screens/LICENSE).

## Legal / safety notice

- **This is not affiliated with, endorsed by, or sponsored by Pioneer
  DJ, AlphaTheta Corporation, or any of their subsidiaries.** "DDJ-RZX"
  and "Pioneer DJ" are trademarks of their respective owners, used
  here only to identify the hardware this research describes.
- **No Pioneer/AlphaTheta firmware, firmware contents, binaries, or
  decryption keys are included in this repository**, in any form -
  no extracted strings, no disassembly listings, no binary excerpts,
  no container images, no passwords or password hashes pulled from
  the device. Everything here is *original, hand-written description*
  of how the hardware and its protocols behave, produced by the
  authors from their own analysis.
- To follow anything in here that touches the firmware itself (e.g.
  the decryption notes), **you download the official firmware update
  from Pioneer DJ's own site yourself**, and you are expected to have
  your own lawful way to decrypt it (see
  [`docs/firmware-decryption.md`](docs/firmware-decryption.md)) - this
  project does not provide that key.
- Everything here was produced against hardware the authors legally
  own, for the purpose of **interoperability** (building/enabling
  third-party control software) and **preservation** (documenting how
  the device works before any of this knowledge is lost). This is the
  same legal basis long-recognized for reverse-engineering consumer
  hardware for interoperability (e.g. 17 U.S.C. §1201(f) in the US).
- If you build or run anything based on these notes, **do it only on
  hardware you own**, and understand that interacting with the
  device's serial console, test modes, or network services as
  described here can leave it in an unexpected state. The authors
  take no responsibility for damage to your own equipment.
- This project does **not** help anyone defeat copy protection on
  purchased media, access someone else's hardware without permission,
  or recover someone else's credentials. It is about making your own,
  legally-owned DJ controller more open.

## What's in here

| Doc | Covers |
|---|---|
| [`docs/hardware-overview.md`](docs/hardware-overview.md) | The two-SoC architecture (AM335x "RTOS" side + i.MX6 "Linux/GUI" side), the panel micro, DSP, and how they fit together |
| [`docs/midi-mapping.md`](docs/midi-mapping.md) | The controller's MIDI control-surface mapping - pads, jogs, mixer, FX, touch screens, view/LED controls |
| [`docs/network-protocol.md`](docs/network-protocol.md) | The USB-network link, its ports, and the `PDJ-Netsearch` device-discovery beacon |
| [`docs/screen-protocol.md`](docs/screen-protocol.md) | **Fully solved and confirmed on hardware**: the per-screen image wire protocol, including a working recipe for driving all three screens independently of any official software |
| [`docs/security-handshake.md`](docs/security-handshake.md) | The host-authentication handshake used by DJ software talking to the unit over MIDI SysEx - documented for interoperability, cross-confirmed by two independent reverse-engineering efforts |
| [`docs/audio-routing.md`](docs/audio-routing.md) | How External Mixer Mode routes USB audio channels, and how the unit presents itself as an audio device to Windows |
| [`docs/test-mode.md`](docs/test-mode.md) | The factory/service diagnostic menu found in the RTOS firmware, and how the unit decides whether to boot into it |
| [`docs/shell-access.md`](docs/shell-access.md) | The Linux side's serial-console login path - what's there and what it would take to use it, without providing any credential |
| [`docs/firmware-decryption.md`](docs/firmware-decryption.md) | The update-file container format, and where the decryption key would need to come from (not provided here) |
| [`docs/config-utility-protocol.md`](docs/config-utility-protocol.md) | Pioneer's own DDJ-RZX Setting Utility's wire protocol - plain USB vendor control transfers, not HID, with a live-captured "set value" command |
| [`docs/emulation.md`](docs/emulation.md) | Running the real, unmodified i.MX6/Linux player binary under QEMU, plus a USB/IP virtual device that gets real DJ software to recognize and drive it - full support (screens, MIDI handshake, LED feedback) on VirtualDJ via a one-command launcher ([`emulation-tool/`](emulation-tool/)); rekordbox 6 gets its screens working too, through two separate experimental, manual-only approaches, each with its own open issues - with reproduction steps for all of it |

### Screenshots: real rekordbox 6 driving the emulated unit's screens

Produced through the experimental, manual-only rekordbox approaches
described in [`docs/emulation.md`](docs/emulation.md#rekordbox-6-experimental-manual-only-two-partial-approaches) -
not run by the main launcher. No modification to rekordbox or the firmware - this is the unmodified
player binary (`lcdapp`) running under QEMU, being driven by an
unmodified rekordbox 6.

<p>
<img src="docs/images/rekordbox6-usb-detected.png" alt="rekordbox 6 detecting the emulated DDJ-RZX" width="32%">
<img src="docs/images/rekordbox6-idle-decks.png" alt="Idle deck screens, no track loaded" width="32%">
<img src="docs/images/rekordbox6-tracks-playing.png" alt="Two tracks loaded and playing, live waveforms" width="32%">
</p>

The unit's own `MODE_DEMO` - the built-in marketing demo loop, unrelated to
any DJ software - runs correctly too, firmware-driven only (see
[`docs/emulation.md`](docs/emulation.md#part-2-the-spi-bridge-protocol-imx6-am3352)):

<p>
<img src="docs/images/mode-demo-three-screens.png" alt="The unit's own built-in MODE_DEMO marketing demo loop, running across all three screens" width="100%">
</p>

## What's *not* in here (on purpose)

- No copy of, or excerpt from, any Pioneer/AlphaTheta firmware image,
  update file, or extracted filesystem.
- No decryption keys, password hashes, or other device-specific
  secrets.
- No disassembly listings, decompiled source, or binary diffs.
- No instructions for pirating, counterfeiting, or bypassing the
  purchase of Pioneer DJ software or hardware features.

## Acknowledgements

The screen protocol and security handshake docs build on independent
analysis by a separate, PC-side companion research effort that
reverse-engineered the same protocols from the official applications'
own side - arriving at the same answers from the opposite direction,
which is a big part of why those two docs can be stated with high
confidence.

## Tools & Data

- [`tools/ddj_rzx_rgb_midi.py`](tools/ddj_rzx_rgb_midi.py) — Standalone PC test utility that performs the SysEx handshake/keepalive (derived from wire-protocol analysis of USB/MIDI traffic for interoperability, not from firmware binaries), sends solid Red/Green/Blue 800×480 `DrawVideo` frames to the three screens, and renders pressed MIDI button/control addresses on the middle screen (pass `--no-handshake` to ride alongside Rekordbox/VirtualDJ).
- [`tools/ddj_rzx_update_decrypt.py`](tools/ddj_rzx_update_decrypt.py) — Decrypts your own, lawfully-downloaded `DDJRZX.UPD` (or sibling-product) update container into its plain ISO 9660 image, implementing exactly the algorithm [`docs/firmware-decryption.md`](docs/firmware-decryption.md) documents. Takes your firmware file and your own key file as command-line paths - this repository does not ship, embed, or derive either; put them anywhere on disk (a scratch folder outside this repo is good practice) and pass their paths with `--firmware`/`--key`.
- [`docs/panel-link-protocol.md`](docs/panel-link-protocol.md) — AM3352 ↔ M16C/64A panel-MCU clocked-serial protocol (147 switches, 42 analog channels, 4 relative-motion channels, LED bitmaps).
- [`data/keymatrix_left.tsv`](data/keymatrix_left.tsv) & [`data/keymatrix_right.tsv`](data/keymatrix_right.tsv) — Panel-MCU key-matrix scan tables (frame offset/bit, column, sense port/pin, and ARM global address).
- [`data/task_table_le.csv`](data/task_table_le.csv) — RTOS task table extracted from the AM3352 firmware.

## Status

Work in progress. Sections may be incomplete or get corrected as
testing continues. Contributions / corrections from anyone else
reverse-engineering this or sibling hardware (XDJ-RX, CDJ-3000, etc.)
are welcome - please open an issue or PR with what you've
independently confirmed.
