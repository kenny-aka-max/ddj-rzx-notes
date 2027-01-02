# How the DDJ-RZX works

[← Project front page](../README.md)

The DDJ-RZX is not one computer but two, each with its own operating system:

```
                          one USB cable
        PC  ─────────────────┬───────────────────────────┐
                             │                           │
                  USB audio + MIDI              USB network (screens)
                             │                           │
   panel micros ──► TI AM3352 (real-time OS) ◄─SPI─► NXP i.MX6 (Linux) ──► 3 screens
   (2x M16C)          │   controls, MIDI, mixing          GUI, draws what the
                      ▼                                   DJ software sends
                     DSP (audio)
```

- **AM3352, the "mixer" side:** MIDI control surface, faders and EQ routing,
  USB audio and MIDI. Runs eSOL NORTi, a small real-time system.
- **i.MX6, the "screen" side:** embedded Linux. Decodes the JPEG pictures that
  DJ software sends over the USB network link and shows them.
- **Panel microcontrollers:** scan the buttons, knobs, faders and jog wheels.
- There is no audio path between the two main chips.

Full detail: [hardware overview](hardware-overview.md).

## What happens when DJ software connects

1. Both sides find each other with a UDP broadcast: [network protocol](network-protocol.md).
2. The software authenticates over MIDI: [security handshake](security-handshake.md).
3. Controls and lights travel as MIDI: [MIDI mapping](midi-mapping.md).
4. Screen pictures travel over TCP: [screen protocol](screen-protocol.md).

## All documents

| Document | Covers |
|---|---|
| [Hardware overview](hardware-overview.md) | The two-chip design, the panel micro, DSP, storage and how they fit together |
| [MIDI mapping](midi-mapping.md) | Pads, jogs, mixer, FX, touch screens, view and LED controls |
| [Network protocol](network-protocol.md) | The USB-network link, its ports, and the `PDJ-Netsearch` discovery beacon |
| [Screen protocol](screen-protocol.md) | **Fully solved and confirmed on hardware**: the per-screen image protocol, with a working recipe for driving all three screens without official software |
| [Security handshake](security-handshake.md) | The MIDI SysEx authentication used by DJ software, cross-confirmed by two independent efforts |
| [Audio routing](audio-routing.md) | External Mixer Mode channel routing, and how the unit appears to Windows |
| [Config utility protocol](config-utility-protocol.md) | The Setting Utility's wire protocol: plain USB vendor control transfers, with a captured "set value" command |
| [Panel link protocol](panel-link-protocol.md) | AM3352 to panel-micro serial protocol: 147 switches, 42 analog channels, 4 motion channels, LED bitmaps |
| [Boot and peripherals](boot-and-peripherals.md) | What the AM3352 sets up at start: power chip, LEDs, knobs, encoders, panel firmware |
| [Test mode](test-mode.md) | The factory diagnostic menu and how to boot into it |
| [Shell access](shell-access.md) | The Linux serial-console login path, without providing any credential |
| [Firmware decryption](firmware-decryption.md) | The update-file format, and where the key would need to come from (not provided) |
| [Emulation](emulation.md) | Running the real player program under QEMU with DJ software attached |

Related: [rekordbox 7 screens](../rb7-screens/README.md) ·
[QEMU emulator](../emulation-tool/README.md) ·
[tools and data](../tools/README.md)

## Before touching a real unit

Serial console, test modes and network services can leave the unit in an
unexpected state. Use only hardware you own; see the
[legal and safety notice](../README.md#legal--safety-notice).
