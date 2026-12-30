DDJ-RZX screens for rekordbox 7

Known versions (7.2.20, 7.3.0):
  Close rekordbox, run install.bat, pick the version, choose I.
  Start rekordbox, Performance mode, turn LINK on.

Other version:
  1. run install.bat, Other version, I.
  2. Start rekordbox, Performance mode, 4 decks.
     Load 4 DIFFERENT tracks, one on each deck.
  3. run install.bat, Other version, F. Type each title when asked.
  4. Restart rekordbox.

  On another version, please note:
  - Nobody has tried one yet. Test with nothing important playing.
  - Effect picking, SINGLE/MULTI and the setting screens need no addresses:
    they are looked for by class name and code pattern when rekordbox starts.
  - Not found: Beat FX slots 2 and 3 step through the list instead, and
    SINGLE/MULTI may do nothing.
  - They also rely on rekordbox's internal layout, checked on 7.2.20 and 7.3.0
    only. If it changed, rekordbox could crash, or the MULTI screen could
    change the wrong channel. Remove the add-on if so.
  - To see what was found: put log=1 in rzx.ini (rekordbox folder), restart,
    load a track and read rzx.log.


Upgrading: close rekordbox, run install.bat and choose U, then run it again
and choose I. Your settings (rzx.ini) are kept.
Settings: tap the gear on the middle screen.

Stems (when enabled in rekordbox): either SHIFT + TRIM / HI / MID / LOW =
BASS / VOCAL / INST / DRUMS, or the STEMS button on a side screen.

Remove: install.bat, choose U.

No controller? Try the screens in a window:
  install Python, then:  pip install pillow
  run preview.bat, then start rekordbox and load a track.
