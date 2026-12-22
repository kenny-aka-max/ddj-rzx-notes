# Known address maps

Both are built into `version.dll`; you do not need to copy them anywhere.
They are here as reference, and as the file format for other versions:
`name=hex` lines, offsets from the start of `rekordbox.exe`, read from
`rzx.ini` beside `version.dll`. `vt_*` lines are optional: the DLL looks the classes
up by name. See [../docs/REMAPPING.md](../docs/REMAPPING.md).

| Version | Core data (decks, waveforms, cues, FX, browse) | Later additions (memory cues, Release FX, track details) |
|---|---|---|
| 7.3.0 | checked live | checked live |
| 7.2.20 | checked live | checked live (8 of 8 classes by name) |
