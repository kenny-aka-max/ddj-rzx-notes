# DDJ-RZX Reverse Engineering Notes

Unofficial projects for the Pioneer DJ **DDJ-RZX** controller/mixer: get its
screens working with rekordbox 7, try them without the hardware, and understand
how the unit works inside.

## Where to go

| I want to... | Go to |
|---|---|
| Use the controller's screens with rekordbox 7 | [**rekordbox 7 screens**](rb7-screens/README.md) |
| See those screens on my PC, without the controller | [**Screen emulator**](rb7-screens/tools/README.md) |
| Run the unit's own firmware on my PC | [**QEMU emulator**](emulation-tool/README.md) |
| Understand how the hardware and firmware work | [**How it works**](docs/README.md) |
| Use the test utilities and raw data | [**Tools and data**](tools/README.md) |

---

## rekordbox 7 screens

rekordbox 7 does not drive this controller's three screens. This plugin does,
from one small DLL placed beside `rekordbox.exe`. Current version: **v2.3.2**,
tested and working on a real DDJ-RZX with rekordbox 7.3.0.

<p>
<img src="docs/images/rb7-v23-cdj-middle-2deck.jpg" alt="CDJ-3000 theme, middle screen" width="49%">
<img src="docs/images/rb7-v23-rzx-middle.jpg" alt="RZX theme, middle screen" width="49%">
<img src="docs/images/rb7-v23-browse.jpg" alt="Track list with artwork and star ratings" width="49%">
<img src="docs/images/rb7-v23-rzx-side-pads.jpg" alt="RZX theme, pads" width="49%">
</p>

Waveforms for 2 or 4 decks, phrase analysis, track browser with key match, pads
and FX on the side screens, stem controls, two themes and on-screen settings.

**[Download](../../releases/latest)** ·
[Install](rb7-screens/README.md#install) ·
[All screenshots](rb7-screens/README.md#screenshots) ·
[Settings and controls](rb7-screens/docs/SETTINGS.md) ·
[**Everything about the plugin**](rb7-screens/README.md)

> Loading a DLL into rekordbox is not supported by its maker: read
> [the risk note](rb7-screens/README.md#risk) before using it.

## Screen emulator

A small Python window that stands in for the three screens, so the plugin can be
tried with no controller connected. Mouse clicks act as touches.

<img src="docs/images/rb7-screens-emulator.png" alt="The three screens in the screen emulator" width="100%">

**[How to run it](rb7-screens/tools/README.md)**

## QEMU emulator

Runs the unit's **real, unmodified** player program under QEMU and presents it
to your PC as a USB device. VirtualDJ works with it fully; rekordbox 6 only
experimentally. You need your own copy of the firmware and key.

<p>
<img src="docs/images/rekordbox6-tracks-playing.png" alt="rekordbox 6 driving the emulated unit" width="49%">
<img src="docs/images/mode-demo-three-screens.png" alt="The unit's built-in demo mode" width="49%">
</p>

**[Quick start and screenshots](emulation-tool/README.md)** ·
[how it was built](docs/emulation.md)

## How the hardware and firmware work

The DDJ-RZX is two computers in one box: an ARM chip running a real-time system
(controls, MIDI, audio) and a second one running Linux (the three screens). The
research notes cover the protocols between them and the PC.

**[Overview and all documents](docs/README.md)**

## Tools and data

A screen and MIDI test utility, a firmware update decryptor (bring your own
file and key), and panel and task tables.

**[Tools and data](tools/README.md)**

---

## Status

The rekordbox 7 screens are released and working (v2.3.2). The hardware research
is a work in progress: Sections may be incomplete or get corrected as
testing continues. Contributions / corrections from anyone else
reverse-engineering this or sibling hardware (XDJ-RX, CDJ-3000, etc.)
are welcome - please open an issue or PR with what you've
independently confirmed.

## About this repository

Independent, unofficial research notes, written from static and dynamic analysis
of the unit's publicly-downloadable firmware updater and live, read-only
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
- The rekordbox 7 screens record the memory offsets and class names of
  rekordbox needed for interoperability, and include no rekordbox or firmware
  files or code. Their code is [MIT-licensed](rb7-screens/LICENSE).
- If you build or run anything based on these notes, **do it only on
  hardware you own**, and understand that interacting with the
  device's serial console, test modes, or network services as
  described here can leave it in an unexpected state. The authors
  take no responsibility for damage to your own equipment.
- This project does **not** help anyone defeat copy protection on
  purchased media, access someone else's hardware without permission,
  or recover someone else's credentials. It is about making your own,
  legally-owned DJ controller more open.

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
