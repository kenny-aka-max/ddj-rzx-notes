# Settings and controller functions (v2.3.2)

## Controls added or changed on the controller

### Stems
Stem separation must be on in rekordbox. "Either SHIFT" means the left or right one.

| Control | What it does |
|---|---|
| SHIFT + a channel's TRIM | BASS on / muted (4 stems only; with 3 stems TRIM works as usual) |
| SHIFT + a channel's HI / MID / LOW | VOCAL / INST / DRUMS level: full from the middle up, fading to nothing below |
| SHIFT + BEAT FX knobs 1, 2, 3 | VOCAL / INST / DRUMS level, the same way |
| SHIFT + BEAT FX ON 1, 2, 3 | VOCAL / INST / DRUMS off or on. While SHIFT is held, lit = heard. Replaces FX SELECT on these buttons |
| SHIFT + RELEASE FX lever | While a stem is down: hold it and the stems rise, faster the further you pull. Let go and they stay there. All the way down brings them back at once |

- On the FX section, the left unit works deck 1 or 3 and the right unit deck 2
  or 4, whichever that side is on.
- The BEAT FX knobs and ON buttons work **three stems only**. With 4 stems they
  never touch BASS (the lever brings a muted BASS back once the other three are full).
- With every stem up, the lever plays release effects as usual.
- After you let go of SHIFT, a turned knob does nothing until it is back where
  it was, so nothing jumps.
- The add-on only knows about stems changed by these controls or its own
  screens, not by the mouse in rekordbox.

### Other controller functions
| Control | What it does |
|---|---|
| BEAT FX and RELEASE FX selectors on the screens | pick the effect |
| COMBO FX, SAMPLER REPEAT | touch X/Y pages on the side screens; press twice quickly for the setup menu |
| Sound Color FX SINGLE / MULTI | open the SOUND COLOR FX SETTING screen on the middle display |
| TIME MODE | press: elapsed / remaining. Hold: auto cue |
| Browse knob, BACK | browse on the middle screen; SHIFT + turn zooms the waveforms |
| Side screens | touch: pads, needle search, quantize, master, key lock, tempo range, STEMS |

## On the screens
- **Four decks with song info:** the info blocks read 1, 2 over 3, 4, matching
  the sides of the decks.
- **Key match in the track list:** a key that mixes with the current track is
  boxed green (same Camelot number and letter, one number up or down with the
  same letter, or the same number with the other letter). The current track is
  the master deck's, otherwise the playing or last moved deck's.
- **Phrase analysis:** shown under the small waveform for analysed tracks.

## Settings
Tap the gear on the middle screen. Changes are saved. The default is listed first.

### DISPLAY
| Setting | Choices |
|---|---|
| Theme | RZX, CDJ-3000 |
| Appearance | DARK, LIGHT |
| Song title shows | CDJ-3000: NAME, NAME + ARTIST. RZX: NAME + ARTIST, NAME |
| Beat phase | CDJ-3000: BLOCKS, BARS, OFF. RZX: BLOCKS, OFF |
| Beat Jump buttons | OFF, ON |
| Pads light up when pressed | ON, OFF |
| Pad colours (all pad modes) | PLAIN, FILLED |
| Open pad mode menu when used | CDJ-3000: AUTOMATIC, OFF. RZX: always shown |
| Time shown (all decks) | REKORDBOX (as rekordbox has it), REMAIN, ELAPSED |
| Key shown as | REKORDBOX, musical (Em), Camelot (9A) |

### MIDDLE
| Setting | Choices |
|---|---|
| Decks shown | 2, 4 |
| Waveform direction | HORIZONTAL, VERTICAL |
| Song info (horizontal only) | OFF, ON |
| Deck column | CDJ-3000: ON, OFF. RZX: OFF, ON |
| Color FX panel (multi mode) | CDJ-3000: ON, OFF. RZX: OFF, ON |
| Hot cue names on waveforms | ON, OFF |
| Star ratings in the track list | ON, OFF |

### TOP BAR
CDJ-3000 theme only: choose and order the buttons along the top of the side
screens (STEMS, BEAT LOOP, KEY SHIFT, the pad modes, MEMORY CUE, TRACK INFO).

### COLOURS
The colours of the low, mid and high waveform bands, with a reset.

### SYSTEM
| Setting | Choices |
|---|---|
| Screen smoothness | 60 FPS, 30 FPS |
| Picture quality | HIGH (93%), NORMAL (85%), LOW (75%) |
| Touch needle search | ON, OFF |
| SHIFT + EQ knobs control stems | ON, OFF |
| SHIFT + FX knobs: stems (no BASS) | ON, OFF |
| SHIFT + FX ON: stems (no BASS) | ON, OFF (OFF gives FX SELECT back) |
| SHIFT + RELEASE FX: stems back | ON, OFF |
| End of track warning | 30 s, 15 s, 60 s, OFF |
| Log file | OFF, ON |
| SINGLE / MULTI menu opens on | ONE PRESS, TWO PRESSES |
| Phrase analysis on side screens | ON, OFF |

RESET ALL SETTINGS puts everything back.

![SYSTEM settings page](../../docs/images/rb7-v232-settings-system.jpg)
