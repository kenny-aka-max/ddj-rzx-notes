# rb7-screens: first public build

Screens for the DDJ-RZX under rekordbox 7.3.0 and 7.2.20, plus a finder for
other versions, and an emulator (preview.bat, needs Python and Pillow) that
shows the screens without the controller. See README.txt inside the zip.

Data reading checked on both versions. Touch and screen buttons of the new
layout have not been tried on hardware.

Unsupported third-party software; use at your own risk.

Update: settings are now one file, `rzx.ini`, in the rekordbox folder beside
`version.dll`, with the log (off unless `log=1`) beside it. Nothing is read from
`C:\tmp` any more. Upgrading: run `install.bat` again, choose `I`.

Update 2: TIME MODE and AUTO CUE buttons update the screens at once; fixed a
fault when reconnecting a dropped screen connection; sliding sideways on the
Sampler Repeat page no longer moves the Beat FX level. Not yet tried on a
controller.

Update 3: fixed a needle-search bug where dragging the main waveform (as
opposed to tapping the thin overview strip) never did anything; added logging
for the Combo FX / Sampler Repeat touch-to-MIDI sends, to help diagnose why
they might not be having an effect. Also: moving an already-installed
rekordbox folder to another PC with a plain copy, instead of running the
installer there, tends to break `rzx.ini`/`rzx.log`/`rzx_mapping.csv`'s write
permission in the copy, so settings changes and logging can silently stop
working — see the README.

Update 4: first confirmation on real hardware. Combo FX and Sampler Repeat's
vertical touch axis (Sound Color FX level) works, once an effect type is
picked with the controller's own selector — the touch pad only adjusts it,
it does not pick one. Needle search sends the right messages (confirmed in
the log) but rekordbox never seeks; traced to the two lines
`install_needle.ps1` adds to the mapping being typed `Value` when every
other 14-bit control in rekordbox's mapping uses `KnobSliderHiRes` with a
matching low-byte row. See the README's Status table for the full picture.

Update 5: fixed `install_needle.ps1` (now `KnobSliderHiRes`, matching
rekordbox's own 14-bit controls) and `install.bat` now runs it automatically
- if you installed before this update, run it again to fix an existing wrong
mapping line in place. Not yet confirmed on hardware.
