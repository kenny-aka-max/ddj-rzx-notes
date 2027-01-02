# DDJ-RZX screens for rekordbox 7

![The three screens in the included emulator](../docs/images/rb7-screens-emulator.png)

rekordbox 7 does not drive the DDJ-RZX's three screens. This does, from a small
`version.dll` placed beside `rekordbox.exe`: it reads the deck data from the
running rekordbox and draws its own 800x480 screens for the controller.

Unofficial. Not affiliated with Pioneer DJ / AlphaTheta. The artwork on the
screens is drawn by this code; it contains no Pioneer or rekordbox files or code.

[← Project front page](../README.md)

**[Download](../../../releases/latest)** · [Features](#what-you-get) · [Install](#install) ·
[Screenshots](#screenshots) · [Settings and controls](docs/SETTINGS.md) · [Screen emulator](tools/README.md) ·
[Status](#status) · [More documents](#documentation) · [Risk](#risk)

## What you get
- Two themes: the RZX look (default) and a CDJ-3000 style one, dark or light.
- Settings on the screen (the gear on the middle screen): theme, song title,
  beat phase, pad colours, time and key display, track list stars and more.
- Middle screen: scrolling waveforms for 2 or 4 decks, horizontal or vertical,
  with SYNC/MASTER; track browser with artist, BPM, key, genre, album, rating, comment, and the
  folder path at the top.
- Browsing: the track list you are looking at, folders and playlists, and the
  Collection columns (Date Added, Genre, Artist, Album and their sublevels).
- Stems (when stem separation is on in rekordbox): a stem screen on each side,
  by knob or touch, and from the Beat FX knobs, ON buttons and Release FX lever.
- Key match: keys that mix with the current track are green in the track list.
- Side screens: the pads of the selected mode (hot cue names and colours, Pad
  FX, sampler names, beat jump), BEAT FX selectors, RELEASE FX, time, tempo,
  BPM, loop, overview with hot and memory cues; track info, memory cue list,
  Combo FX and Sampler Repeat X/Y pages.
- Touch: pads, FX choice, needle search, quantize, master, key lock, tempo range.
- Phrase analysis (intro, verse, chorus and more) under the side screens' small
  waveforms; can be switched off.
- Beat phase, bar count, artwork and track overviews; Sound Color FX menus.
- Settings are kept when you update.

**Every setting and control: [SETTINGS](docs/SETTINGS.md).**

## Install
Download the zip from Releases, unzip, then:
- **rekordbox 7.3.0 or 7.2.20:** close rekordbox, run `install.bat`, pick the
  version, `I`. Start rekordbox in Performance mode and turn LINK on.
- **Another version:** see [docs/REMAPPING.md](docs/REMAPPING.md) or the
  `README.txt` in the zip.

Updating: remove, then install. Remove with `install.bat`, `U`; your `rzx.ini`
is kept. A rekordbox update installs into a new folder,
so it starts clean.

## Screenshots

### New in v2.3.2
Captured with a real library. All settings and controls: [SETTINGS](docs/SETTINGS.md).

| | |
|---|---|
| ![Keys that mix, in the track list](../docs/images/rb7-v232-key-match.jpg) | ![SYSTEM settings with the stem controls](../docs/images/rb7-v232-settings-system.jpg) |
| Track list: keys that mix are green | Settings, SYSTEM page |

### New in v2.3.1
Phrase analysis under the small waveform, captured with a real track.

| | |
|---|---|
| ![Phrases, CDJ-3000 theme](../docs/images/rb7-v231-phrases-cdj.jpg) | ![Phrases, RZX theme](../docs/images/rb7-v231-phrases-rzx.jpg) |
| CDJ-3000 theme | RZX theme |
| ![Phrase analysis setting](../docs/images/rb7-v231-phrase-setting.jpg) | |
| Settings, SYSTEM page | |

### New in v2.3
Captured with real tracks, except the settings and effect menus (made-up data).

| | |
|---|---|
| ![CDJ-3000 theme, 2 decks](../docs/images/rb7-v23-cdj-middle-2deck.jpg) | ![CDJ-3000 theme, side screen](../docs/images/rb7-v23-cdj-side-left.jpg) |
| CDJ-3000 theme, 2 decks | CDJ-3000 theme, side screen |
| ![4 decks](../docs/images/rb7-v23-cdj-middle-4deck.jpg) | ![4 decks, vertical](../docs/images/rb7-v23-cdj-middle-vertical-4deck.jpg) |
| 4 decks | 4 decks, vertical |
| ![RZX theme](../docs/images/rb7-v23-rzx-middle.jpg) | ![RZX theme, pads](../docs/images/rb7-v23-rzx-side-pads.jpg) |
| RZX theme | RZX theme, pads |
| ![Track list with artwork and stars](../docs/images/rb7-v23-browse.jpg) | ![Settings](../docs/images/rb7-v23-settings.jpg) |
| Track list with artwork and stars | Settings |
| ![Sound Color FX menu](../docs/images/rb7-v23-color-fx-menu.jpg) | ![2 decks, vertical](../docs/images/rb7-v23-cdj-middle-vertical.jpg) |
| Sound Color FX menu | 2 decks, vertical |

### Earlier
Drawn by this code with made-up tracks.

| | |
|---|---|
| ![Waveforms](../docs/images/rb7-waveforms.jpg) | ![Track list](../docs/images/rb7-browse.jpg) |
| Middle screen: waveforms | Track list; played tracks are ticked |
| ![Collection columns](../docs/images/rb7-collection.jpg) | ![Genres](../docs/images/rb7-genres.jpg) |
| BACK on the Collection tab | Inside Genre |
| ![Folders](../docs/images/rb7-folders.jpg) | ![STEMS button](../docs/images/rb7-stems-button.jpg) |
| Playlist folders | Side screen with the STEMS button |
| ![4 stems](../docs/images/rb7-stems-4.jpg) | ![3 stems](../docs/images/rb7-stems-3.jpg) |
| Stems, 4-stem setting | Stems, 3-stem setting |

## Browsing
- Turn the browse knob: the middle screen shows what rekordbox is moving through.
- **BACK:** the Collection columns, if the Collection tab is open. Again: one
  column to the left, then the folders.
- **Push the knob:** opens the next column or a folder; otherwise goes to the
  track list.
- A tick marks tracks that have played for a minute on a deck since rekordbox
  started.

## Stems
Shown only when stem separation is enabled in rekordbox.

| Hold either SHIFT and turn | Controls |
|---|---|
| TRIM | BASS (on / muted; with 4 stems only, else TRIM works as usual) |
| HI | VOCAL |
| MID | INST |
| LOW | DRUMS |

The knobs of any mixer channel work with either SHIFT, and the stem screen shows
which deck they are changing. It opens while SHIFT is held or from the STEMS
button. The Beat FX knobs, FX ON buttons and Release FX lever work stems too:
see [SETTINGS](docs/SETTINGS.md#stems). There you can tap a name to cut it, slide a bar, RESET it at once, or
FADE it back.

## Try it without the controller
The [screen emulator](tools/README.md) shows the three screens in a window on the
same PC, with no controller connected.

## Status
| | |
|---|---|
| New in v2.3.2 | FX section stem controls, key match and the deck info order: tried on real hardware |
| New in v2.3.1 | phrase analysis strip and taller RZX small waveforms: working |
| New in v2.3 | tested and working on real hardware (rekordbox 7.3.0). Not tried on 7.2.20 |
| 7.3.0 | data checked against rekordbox's window; confirmed working on real hardware (see below) |
| New in v2.2.1 | the folder path, the picture changes and the speed-ups were tried on real hardware during development (rekordbox 7.3.0, a processor with AVX2). Not tried on 7.2.20, on a processor without AVX2, or with `avx2=0` on a controller |
| v2.2 features | stems (4 and 3), the stem screens, the track list and browsing were tried on real hardware (7.3.0) |
| 7.2.20 | data checked from the running program, newest additions included; screens work on real hardware with an earlier build. v2.2 browsing: only the track list, Collection list and folders were checked, without the controller |
| Confirmed working on real hardware (7.3.0 and 7.2.20) | needle search; Beat FX picking on all three slots; Release FX picking; Combo FX HOLD, knob return and setup menu; Sound Color FX SINGLE and MULTI buttons, their lamps and setting screens; the COLOR screen button; the controller's physical TIME MODE button, which changes both time mode and auto cue (hold); both sides' own FX units; pads lighting up when pressed; screens at 60fps |
| Tested OS | Windows 11 (by the author); reported working on Windows 10 by a user |
| Known gaps | Sampler Repeat's sideways (beats) axis sends nothing; Sound Color FX names on the setup menu are fixed; the Multi setting screen has no ON/OFF row; effects cannot be reassigned to the six Single mode buttons; no deck video; controller utility settings not covered; the on-screen AUTO CUE and MT (Master Tempo) buttons do nothing on hardware (use the physical button for auto cue) |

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
      quality=           50..100 picture quality; unset: 90 middle, 93 sides
      sharp_colour=1     0 = smaller, softer side screen pictures
      resend_ms=250      how often an unchanged picture is sent again
      avx2=1             0 = do not use the processor's AVX2 instructions
      needle_search=1    0 = off
      handshake=1        0 = leave the controller's MIDI output to rekordbox
      (name=hex lines)   addresses for a version that is not built in
- The installer adds lines to rekordbox's `MidiMappings\DDJ-RZX.midi.csv`
  (needle search, effect selection, stems, beat loop and key shift) and keeps the
  original as `.bak`; uninstalling puts it back.
- Picking a Beat FX for slots 2 and 3, and the SINGLE/MULTI buttons, have no
  MIDI control, so the DLL calls rekordbox's own code for them. It looks for
  that code by pattern at start-up; if it is not found, the effect picker steps
  through the list instead and SINGLE/MULTI do nothing.
- SINGLE and MULTI open a SOUND COLOR FX SETTING screen on the middle display;
  the same button or CLOSE shuts it. Touching Combo FX or Sampler Repeat puts
  the color FX bar in Single mode and switches an effect on if none is.
- Combo FX: lifting the finger puts both knobs back and switches the effect off.
  With HOLD on they stay until HOLD is tapped again or RELEASE FX is used.
- While a finger is on Combo FX, the first Beat FX of that side's unit (left
  FX1, right FX2) is switched on if all three are off, and off again on lifting.
  It relies on rekordbox's button lights, so until rekordbox has reported them
  nothing is switched.
- It shares rekordbox's MIDI connection and never opens the ports itself.
- Some users have seen rekordbox stutter; on the test machine this also
  happened without the DLL.

## Documentation
[SETTINGS](docs/SETTINGS.md) · [DATA-MAP](docs/DATA-MAP.md) · [REMAPPING](docs/REMAPPING.md) ·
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
