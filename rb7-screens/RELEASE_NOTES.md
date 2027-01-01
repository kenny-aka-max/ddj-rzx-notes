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

Update 7: confirmed on real hardware on rekordbox 7.3.0. Needle search and
the Combo FX / Sampler Repeat vertical touch axis both work (the latter only
once a Sound Color FX type is selected, as designed). The TIME MODE screen
button works; AUTO CUE and the MT (Master Tempo) screen buttons do not do
anything yet.

Update 8: Beat FX and Release FX can be picked on the touch screens, listed in
rekordbox's own order, in pages. Combo FX HOLD works and lifting restores the
knobs. The setup menu picks the Sound Color FX, and the controller's SINGLE and
MULTI buttons switch the color FX bar. SINGLE and MULTI light up and open their SOUND COLOR FX SETTING screens, and
the Combo FX and Sampler Repeat buttons light too. Checked on real hardware with
7.3.0 and 7.2.20.
Run `install.bat` again to upgrade (it updates the MIDI mapping).

Update 9 (v2.1): fixes from an hour of playing on both decks. The right side now
works with its own FX unit: the right screen shows unit 2's SINGLE/MULTI, Beat FX
and Release FX, and picking there no longer changes the left side. Pads pressed on
the controller light up on the screen. Run `install.bat` again and choose I: it
adds the right side's lines to the MIDI mapping.

Update 10 (v2.2): stems and browsing.

- Stem controls on the side screens when stem separation is on in rekordbox:
  either SHIFT + TRIM / HI / MID / LOW, or the STEMS button and touch.
- Track list with artist, BPM and key, and a tick on played tracks.
- BACK shows the Collection columns (Date Added, Genre, Artist, Album and their
  sublevels) and the folders; the screen follows the knob through them.
- Fixed: a playlist or filtered list could show songs that were not in it.

Run `install.bat` again and choose I: it adds the stem lines to the MIDI mapping.

Update 11 (v2.2.1): the browse screen shows the folder path at the top. Fewer
compression artifacts (higher quality; full colour on the side screens) and
steadier waveform scrolling. Faster: pictures are compressed with tables made
for each one, sent while the next is drawn, not re-sent at full rate when
unchanged, and compressed with AVX2 where the processor has it. New optional
`rzx.ini` settings: `quality`, `sharp_colour`, `resend_ms`, `avx2`. The middle
screen can still drop below 60fps when its picture is busy.

## v2.3

- CDJ-3000 style theme (dark or light); settings on the middle screen.
- Track artwork and star ratings, track overviews, beat phase with bars count,
  reworked 2-deck, 4-deck and vertical layouts, boot screen.
- Sound Color FX: SINGLE and MULTI switch the effect on; picking a Single effect
  now selects it (it used to sound like Filter); the menus highlight the choice.
- Uninstalling keeps `rzx.ini`.

## v2.3.1

- Phrase analysis strip under the small waveform on the side screens, both themes; on/off on the SYSTEM settings page.
- RZX theme: taller small waveforms.

## v2.3.2

- Stems from the FX section: SHIFT + Beat FX knobs 1-3 (level), SHIFT + FX ON
  1-3 (off / on, lit = heard), SHIFT + Release FX lever (bring stems back, as
  fast as you pull). Three stems only; each can be switched off in settings.
- Key match: keys that mix with the current track are green in the track list.
- Four-deck view: the song info blocks read 1, 2 over 3, 4.
- RZX theme: MASTER is no longer cut off on the narrow button.
- A settings and controls page: docs/SETTINGS.md.

Tried on real hardware.
