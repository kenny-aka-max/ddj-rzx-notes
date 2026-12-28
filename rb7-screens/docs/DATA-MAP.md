# Where every piece of data comes from

Checked on rekordbox 7.3.0 (and, for most of it, 7.2.20). `base` is the load
address of `rekordbox.exe`, `*x` means "read the pointer at x", `i` is the deck
0..3. Named values (`bpm`, `anlz`, ...) differ per version and live in
`src/rzx_profile.h` or `rzx.ini` in the rekordbox folder. Numbers written literally are
field offsets that have so far been **the same** on 7.2.20 and 7.3.0.

## Static chains (found by `rzx_find`)

| Data | Chain | Type |
|---|---|---|
| BPM (after tempo) | `*(*(*(base+bpm) + 8*i) + bpm_obj) + 0x1A0` | float |
| Play position | same object `+0x130` | int64, samples at 44100 Hz |
| Analysis file | `*(*(*(base+anlz) + 8 + 8*i) + 0x3F0)` | UTF-8 path of `ANLZ0000.DAT` |
| Artwork file | same object `+0x3E8` | UTF-8 path of a jpg |
| Track info block | `info = *(*(*(*(base+title) + title_path0) + title_path1) + 8*i)` | |
| Title | `*(*(info + title_tail0) + title_tail1)` | UTF-8 |
| Artist | `*(*(info + title_tail0) + artist)` | UTF-8 |
| Deck UI object | `ui = *(*(*(base+uiplayer) + 0x4C0) + 0x50 + 8*i)` | |
| Key | `*(*(ui + 0x4D0) + 0x40)` | UTF-8 |
| Tempo range | `ui + 0x50C` | uint32 percent (6, 10, 16, 100) |
| Button states | `*(ui + X) + 0x94`, byte, **0 = lit** | X: 838 loop, 918 sync, 938 master, 970 slip, A10 quantize |

An emptied deck keeps its last analysis path; it is treated as empty when the
title is empty and BPM is 0.

## Objects found by class (vtable looked up from the RTTI name)

| Profile name | RTTI name | vtable of base at |
|---|---|---|
| `vt_cue` | `.?AVWidgetWaveView@djplay@@` | 0 |
| `vt_fx_panel` | `.?AVRbxMultiFxUnitPanel@effectGui@@` | 872 |
| `vt_fx_button` | `.?AVFxOnButton@effectGui@@` | 0 |
| `vt_release` | `.?AVRbxReleaseFxPanel@effectGui@@` | 0 |
| `vt_row` | `.?AUCue@analyzer@@` | 0 |
| `vt_list` | `.?AVCustomTableListBox@browse@@` | 240 |
| `vt_model` | `.?AVBrowseListViewer@browse@@` | 296 |
| `vt_record` | `.?AVRowDataTrack@db@@` | 0 |

### Cue and loop times
Four cue objects (`vt_cue`, 16-byte aligned) listed in deck order in one
pointer array. At `+0x230`: 13 entries of 16 bytes, first field float ms.
Entry 0 = CUE, 1 and 2 = loop in and out, 5..12 = hot cues A..H (negative =
empty).

### Cue rows (colour, comment, memory cues)
`vt_row`: `+0x08` id (same in duplicate rows), `+0x0C` cue number (0 = memory,
1,2,3 = A,B,C, 5.. = D..), `+0x10` ms, `+0x38` comment `char*` (only some
duplicates have it), `+0x4C` colour number 0..62.
Each track keeps a plain array of row pointers. For a loaded track, an object
holds the pointer to that array with the track's `ANLZ0000.DAT` path `0x48`
bytes before it: that is how a memory cue list is matched to its deck.

### BEAT FX panel (unit 1 = the lower-addressed panel)
`+0x28 + 8*slot` on-button (`vt_fx_button`): `+0x198` effect name, `+0x231`
lit. `*(panel+0x2C8+8*slot) + 0x208` beat text. `*(panel+0x290) + 0x190 + 8*ch`
channel buttons (CH1..4, sampler, master).

### RELEASE FX
`vt_release` object with `int` at `+0x1A8` = 1 (FX unit 1). Name:
`*(*(panel+0x210)+0x198)`.

### Browse list
List (`vt_list`): `+0x30` rows, `+0x40` highlighted row, `+0x98` model.
Model (`vt_model`): `+0x100` uint32 array, row -> record index.
Records: a `{pointer, int allocated, int used}` array of `vt_record` pointers;
the longest one in memory is the collection.

### Track record (`vt_record`)
`+0x20` title, `+0xD0` artist, `+0x108` album, `+0x180` genre, `+0x210` key,
`+0x360` comment, `+0x378` rating (byte 0..5), `+0x3A8` BPM x100, `+0x3E8`
artwork, `+0x3F0` analysis path. All text is `char*`.

## Files on disk (no offsets; unaffected by new builds unless the format changes)

| Data | File |
|---|---|
| 3-band waveform | `.2EX` beside the analysis file, tag `PWV7` |
| Beat grid | `ANLZ0000.DAT`, tag `PQTZ` |
| Beat jump size, auto loop, auto cue, quantize, time mode, master tempo | `%APPDATA%\Pioneer\rekordbox6\rekordbox3.settings` |
| Pad FX assignments | `...\rekordbox6\PadFxSettings.xml` (saved when Pad FX edit mode is left) |
| Sampler slots | `...\rekordbox6\SamplerSettings1.xml`; bank = the first `visibleBankL`, `Track idx` = bank*16 + slot; slots 0-7 decks 1/3, 8-15 decks 2/4 |

Pad FX `fxType` numbers follow rekordbox's own pick list: BEAT FX 0..16, SOUND
COLOR FX 19..27, SLIP LOOP 28, RELEASE FX 29..31, SCENE FX 32..40 (names in
`src/rzx_padfx.h`).

## Controller messages used
General mapping: [midi-mapping.md](../../docs/midi-mapping.md). Messages the DLL
watches, or sends to rekordbox as if from the controller (status in hex, `n` =
deck 0..3):

| Purpose | Message |
|---|---|
| Pad mode buttons (modes 0..7: hot cue, pad FX1, slicer, sampler, beat jump, pad FX2, slicer loop, velocity sampler) | `9n` note 1B, 1E, 20, 22, 69, 6B, 6D, 6F |
| Pad k of a mode (sent on tap) | `(97+n)` note mode*16 + k |
| Browse knob turn / push | `B6 40` / `96 41` |
| Zoom (SHIFT + browse) | `B6 64` |
| SYNC, MASTER, QUANTIZE, key lock, tempo range, auto loop (sent) | `9n` note 58, 5C, 35, 1A, 60, 14 |
| Next effect in BEAT FX slot 1..3 (sent) | `94` note 63, 64, 65 |
| Needle search (sent) | `(9C+n) 5B` touch; `(BC+n) 5B`/`7B` position, 14 bit |
| X/Y pages: BEAT FX level, Sound Color FX (sent) | `B4`/`B5` `02`+`22`; `B6` `17+n` + `37+n` |

rekordbox's shipped DDJ-RZX mapping has no needle search entry, so the DLL hands
rekordbox a copy of the mapping with two lines added (`src/rzx_mapping.h`).

## Screens
Protocol: [screen-protocol.md](../../docs/screen-protocol.md) and
[security-handshake.md](../../docs/security-handshake.md). Implementation:
`src/rzx_protocol.h`, `src/rzx_midi.h`, `src/version_proxy.c`.

## Vinyl mode
Vinyl mode is read from what rekordbox sends to the controller: note `0x3A`,
channel = deck, non-zero = on. (Not yet tested with hardware.)

## Browsing (added in v2.2)
Offsets on 7.3.0 and 7.2.20; class names are looked up at start-up.

- Components: `+0x30` parent, `+0x38` x, y, width, height, `+0xE8` flags
  (bit 1 = visible). Hidden pages keep their lists, so check the whole chain.
- Track lists (`CustomTableListBox@browse`): every page has one; use the visible
  one. Its model holds its own track records at `+0x128`.
- Folder trees (`CustomTreeView@browse`): `+0x148` root item. Item: `+0x28` view,
  `+0x38` children, `+0x60` bit 0 selected, `+0xE8` name (7.2.20: all 8 earlier).
- Collection columns (`BrowseCategoryFilterTable@browse`, model 288 bytes in):
  object `+0x148` list box, `+0x160` label, `+0x168` row names. List box:
  `+0x120` rows, `+0x130` selected.
