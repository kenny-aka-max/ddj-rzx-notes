# DDJ-RZX screens for rekordbox 7

![The three screens in the included emulator](../docs/images/rb7-screens-emulator.png)

rekordbox 7 does not drive the DDJ-RZX's three screens. This does, from a small
`version.dll` placed beside `rekordbox.exe`: it reads the deck data from the
running rekordbox and draws its own 800x480 screens for the controller.

Unofficial. Not affiliated with Pioneer DJ / AlphaTheta. The artwork on the
screens is drawn by this code; it contains no Pioneer or rekordbox files or code.

## What you get
- Middle screen: scrolling waveforms for 2 or 4 decks, horizontal or vertical,
  with SYNC/MASTER; track browser with artist, BPM, key, genre, album, rating, comment.
- Side screens: the pads of the selected mode (hot cue names and colours, Pad
  FX, sampler names, beat jump), BEAT FX selectors, RELEASE FX, time, tempo,
  BPM, loop, overview with hot and memory cues; track info, memory cue list,
  Combo FX and Sampler Repeat X/Y pages.
- Touch: pads, FX choice, needle search, quantize, master, key lock, tempo range.

## Install
Download the zip from Releases, unzip, then:
- **rekordbox 7.3.0 or 7.2.20:** close rekordbox, run `install.bat`, pick the
  version, `I`. Start rekordbox in Performance mode and turn LINK on.
- **Another version:** see [docs/REMAPPING.md](docs/REMAPPING.md) or the
  `README.txt` in the zip.

Remove with `install.bat`, `U`. A rekordbox update installs into a new folder,
so it starts clean.

## Try it without the controller
The emulator shows the three screens in a window on the same PC.

1. Install Python and Pillow (`pip install pillow`).
2. With `version.dll` installed, run `preview.bat` (in the zip), or
   `python tools/preview.py`.
3. Start rekordbox in Performance mode and load a track.

Click and drag stand in for touch. Click the deck number box to change a side
screen's page. There are no controller buttons, so pad modes cannot be switched.
Close the emulator before using the real controller.

## Status
| | |
|---|---|
| 7.3.0 | data checked against rekordbox's window |
| 7.2.20 | data checked from the running program, newest additions included; screens work on real hardware with an earlier build |
| Confirmed working on real hardware | needle search; the vertical touch axis of Combo FX and Sampler Repeat (Sound Color FX level), once an effect type is picked with the controller's selector; the screens themselves, running at 60fps |
| Tested OS | Windows 11 (by the author); reported working on Windows 10 by a user |
| Not yet tried on hardware | Combo FX sideways drag (Beat FX depth, with the unit switched on by the touch), the faster reconnect, screen buttons (including TIME MODE and AUTO CUE), vinyl badge |
| Known gaps | Sampler Repeat's sideways (beats) axis sends nothing; touching does not pick a Sound Color FX type; no deck video; controller utility settings not covered |

## Behaviour worth knowing
- Everything of ours sits in the rekordbox folder beside `version.dll`:
  `rzx.ini`, `rzx.log`, `rzx_mapping.csv`. The installer creates them and lets
  ordinary users write to those three files (rekordbox cannot create files in
  Program Files), so install with `install.bat` rather than copying the DLL.
  **If you move a whole already-installed rekordbox folder to another PC (a
  plain copy, not through the installer), those three files usually lose that
  write permission in the copy** — `rzx.log` then won't appear or update even
  with `log=1`, and settings changes may silently not take. Re-run
  `install.ps1` as administrator on the new PC, pointed at that rekordbox
  version, to fix it (it re-grants the permission whether or not the files
  already exist).
- `rzx.ini` (read when rekordbox starts):

      log=0              1 = write rzx.log (includes track titles and paths)
      fps=60             5..60 screen frames a second
      needle_search=1    0 = off
      handshake=1        0 = leave the controller's MIDI output to rekordbox
      (name=hex lines)   addresses for a version that is not built in
- rekordbox is handed a copy of its DDJ-RZX MIDI mapping with two needle search
  lines added; the file in Program Files is not changed.
- While a finger is on Combo FX, the first Beat FX of that side's unit (left
  FX1, right FX2) is switched on if all three are off, and off again on lifting.
  It relies on rekordbox's button lights, so until rekordbox has reported them
  nothing is switched.
- It shares rekordbox's MIDI connection and never opens the ports itself.
- Some users have seen rekordbox stutter; on the test machine this also
  happened without the DLL.

## Documentation
[DATA-MAP](docs/DATA-MAP.md) · [REMAPPING](docs/REMAPPING.md) ·
[mappings](mappings/) · [screen protocol](../docs/screen-protocol.md) ·
[security handshake](../docs/security-handshake.md) · [MIDI](../docs/midi-mapping.md)

## Risk
Loading a DLL into rekordbox is not supported by its maker and may be against
its licence terms. It can crash or slow rekordbox. Use it on your own machine
and hardware, at your own risk, and test before playing out.

`src/stb_image_write.h` is Sean Barrett's public-domain library.

## Licence
The code in this folder is under the [MIT licence](LICENSE); `src/stb_image_write.h`
keeps its own public-domain terms.
