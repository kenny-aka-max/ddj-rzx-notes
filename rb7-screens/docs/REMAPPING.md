# Mapping a new rekordbox version

Written so that a person, or an AI assistant given this repository, can do it.
Nothing here modifies rekordbox; all tools only read its memory.

## 0. What carries over by itself
- Classes are found by name in the running exe (`vt_*`).
- Files on disk (waveforms, grids, settings, pad and sampler XML).
- The controller's MIDI and screen protocol.

What moves with a new build: the four static bases (`bpm`, `anlz`, `title`,
`uiplayer`). What may move, rarely: the field offsets in
[DATA-MAP.md](DATA-MAP.md).

## 1. Automatic mapping (try this first)
1. Install `version.dll` into the new version's folder (installer, "Other version").
2. Start rekordbox, Performance mode, 4 decks. Load **4 different tracks**,
   one per deck (different titles and BPM).
3. Run `rzx_find.exe` (or installer option F). Type each title.
4. It adds the addresses to `rzx.ini` in the rekordbox folder. Restart rekordbox.

How it searches (`src/rzx_find.c`): it collects every heap pointer stored in
the exe's writable sections, then tries each as a base and keeps the one whose
chain yields analysis paths (`anlz`), a BPM matching each beat grid (`bpm`),
the titles you typed (`title`, trying both known path shapes) and four objects
with a tempo range and five buttons of one class (`uiplayer`).

## 2. Check it
Build the render test (below) and run it from an empty folder:

    ui_test.exe <rekordbox PID> <rekordbox.exe base address, hex>

It prints what it read (BPM, cues, FX, lists, track details) and writes one jpg
per screen. Compare each against rekordbox's own window. With `log=1` in `rzx.ini`,
`rzx.log` shows the addresses in use and how many classes were recognised (8 of 8 expected).

## 3. When something is wrong
Find which row of DATA-MAP.md feeds it, then:

| Symptom | Look at |
|---|---|
| Screens blank / nothing read | `anlz` chain; set `log=1` in `rzx.ini`, restart, read `rzx.log` |
| Class count below 8 | class renamed: search the exe for a similar `.?AV...` name, update `RZX_CLASSES` in `src/rzx_profile.h` (second number = which base class's vtable) |
| One field wrong, rest fine | that object's layout moved: dump it and look for a value you can see on screen |

Tools for that:

    python -X utf8 tools/rbprobe.py class .?AVRowDataTrack@db@@
    python -X utf8 tools/rbprobe.py dump <vtable rva> 480 "Some Track Title"

Method that worked for every field here: change **one thing** in rekordbox to a
known value (a rating, a cue comment, a beat length), dump the object before
and after, and keep the offset that changed as expected. Verify on two
different tracks or decks before trusting it.

For a static base `rzx_find` cannot find (changed path shape): find the value in
memory, use `rbprobe.py refs <address>` repeatedly to walk back to a pointer
stored inside `rekordbox.exe`.

## 4. Make it built in
Add a row to `RZX_BUILTIN` in `src/rzx_profile.h`, field order as the struct,
and add the version to `$known` in `installer/install.ps1`. Please contribute
the `mappings/<version>.txt` file.

## Building
Any mingw-style Windows compiler; developed with Zig 0.16 as `zig cc`, from `src/`:

    zig cc -shared -s -target x86_64-windows-gnu -O3 -o version.dll version_proxy.c version_proxy.def -lws2_32 -lwinmm -lgdi32 -luser32 -lgdiplus
    zig cc -s -target x86_64-windows-gnu -O2 -o rzx_find.exe rzx_find.c -lws2_32 -lwinmm -lgdi32 -luser32 -lgdiplus -lshell32
    zig cc -s -target x86_64-windows-gnu -O2 -o ui_test.exe ui_test.c -lws2_32 -lwinmm -lgdi32 -luser32 -lgdiplus

`ui_fake.exe <ANLZ0000.DAT> <image.jpg>` renders the screens without rekordbox.
`tools/preview.py` (Python + Pillow) stands in for the controller on the same PC.
