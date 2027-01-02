# DDJ-RZX QEMU emulator

[← Project front page](../README.md) · [Full technical write-up](../docs/emulation.md)

Runs the unit's real, unmodified player program (`lcdapp`, the Linux/screen side)
under QEMU, and makes Windows see it as a connected DDJ-RZX over USB/IP.

This is not the [screen emulator](../rb7-screens/tools/README.md),
which only shows what the rekordbox 7 plugin draws and needs no firmware.

![The unit's built-in demo mode on all three screens](../docs/images/mode-demo-three-screens.png)

## What works

| Software | State |
|---|---|
| VirtualDJ | Screens, MIDI handshake and LED feedback; the tested path |
| rekordbox 6 | Screens only, experimental and manual, with [open issues](../docs/emulation.md#rekordbox-6-experimental-manual-only-two-partial-approaches) |

The real-time (AM3352) side is not executed; its replies are imitated. See
[what it does not do](../docs/emulation.md#what-this-still-does-not-do).

## You need

- Windows with MSYS2.
- [usbip-win2](https://github.com/vadimgrn/usbip-win2), unless you only boot the unit.
- Your own firmware update file from the manufacturer, and your own key file.
  Neither is included: see [firmware decryption](../docs/firmware-decryption.md).

## Quick start

Double-click `Launch DDJ-RZX Emulator.bat`. The first time it asks for your
firmware file and key file, and remembers their paths (never the key itself).

From a shell:

    ./boot_ddjrzx.sh --firmware <DDJRZX.UPD> --key <key file>

| File | Does |
|---|---|
| `Launch DDJ-RZX Emulator.bat` | Builds, boots all three screens, network relay and USB device |
| `Launch DDJ-RZX Emulator (boot only, no network).bat` | Boots the screens only |
| `Attach rekordbox 6 (DDJ-RZX screens).bat` | Experimental rekordbox 6.8.8 attach; can crash it |
| `boot_ddjrzx.sh` | The script behind the launchers; options are listed at its top |
| `ddjrzx.conf`, `standin-kinds/`, `ddjrzx-framework.patch`, `ddjrzx-version.info` | Model profile, fake devices and changes for the [cdj-nxs2-qemu](https://github.com/Stijn-Jacobs/cdj-nxs2-qemu) framework |
| `tools/` | Network relay, the two USB/IP devices, rekordbox 6 attach script, window resizer |

> Do not repeatedly attach and detach the USB device: rapid cycling has caused
> a Windows crash. [Details](../docs/emulation.md#rekordbox-6-experimental-manual-only-two-partial-approaches).

## rekordbox 6 with the emulated unit

<p>
<img src="../docs/images/rekordbox6-usb-detected.png" alt="rekordbox 6 detecting the emulated unit" width="32%">
<img src="../docs/images/rekordbox6-idle-decks.png" alt="Idle deck screens" width="32%">
<img src="../docs/images/rekordbox6-tracks-playing.png" alt="Two tracks playing" width="32%">
</p>

Produced with the manual rekordbox approaches, with no modification to
rekordbox or the firmware.
