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

Update 4: first confirmation on real hardware. Needle search works (the line
added to rekordbox's mapping copy was typed `Value`; it is `KnobSliderHiRes`,
like rekordbox's other 14-bit controls), and so does the vertical axis of Combo
FX and Sampler Repeat (Sound Color FX level).

Update 5: a dropped screen no longer freezes the deck updates for 3 seconds at
each reconnect attempt, and dragging on Combo FX switches the Beat FX unit on
while the finger is down, so the sideways axis has an effect to act on. Both
are not yet tried on hardware.

Update 6: a user reported it working on Windows 10 (developed and tested by
the author on Windows 11). The screens themselves run at 60fps on real
hardware.
