# Screen emulator

[← Project front page](../../README.md) · [rekordbox 7 screens plugin](../README.md)

A stand-in for the three screens, to try the plugin with no controller connected.
It needs no firmware. To run the unit's own program instead, see the
[QEMU emulator](../../emulation-tool/README.md).

![The three screens in the screen emulator](../../docs/images/rb7-screens-emulator.png)

## How to run it

The emulator shows the three screens in a window on the same PC.

1. Install Python and Pillow (`pip install pillow`).
2. With `version.dll` installed, run `preview.bat` (in the zip), or
   `python preview.py` from this folder.
3. Start rekordbox in Performance mode and load a track.

Click and drag stand in for touch. Click the deck number box to change a side
screen's page. There are no controller buttons, so pad modes cannot be switched.
Close the emulator before using the real controller.
