# Tools and data

[← Project front page](../README.md)

## Tools

| Tool | What it does |
|---|---|
| [`ddj_rzx_rgb_midi.py`](ddj_rzx_rgb_midi.py) | PC test utility: performs the SysEx handshake and keepalive, sends solid red/green/blue 800×480 frames to the three screens, and shows the address of each button or control you press on the middle screen. `--no-handshake` rides alongside rekordbox or VirtualDJ. The handshake was derived from USB/MIDI traffic, not firmware binaries |
| [`ddj_rzx_update_decrypt.py`](ddj_rzx_update_decrypt.py) | Decrypts your own downloaded `DDJRZX.UPD` (or a sibling product's) into its ISO image, as [described here](../docs/firmware-decryption.md). You pass your firmware file and key file with `--firmware` and `--key`; neither is shipped or derived here. Keep them outside the repository |
| [`rzx_map_capture.py`](rzx_map_capture.py) | Checks the control map on a real unit over ordinary MIDI: `--mode press` asks for each control and says MATCH or DIFFERENT, `--mode discover` names whatever you press, `--mode light` sends messages and records what lights up. Needs `mido` and `python-rtmidi`; close other DJ software first |

## Data tables

| File | Contents |
|---|---|
| [`keymatrix_left.tsv`](../data/keymatrix_left.tsv), [`keymatrix_right.tsv`](../data/keymatrix_right.tsv) | Panel key-matrix scan tables: frame offset/bit, column, sense port/pin, ARM address. See [panel link protocol](../docs/panel-link-protocol.md) |
| [`control-map.csv`](../data/control-map.csv) | MIDI message for each button, knob and fader, from firmware analysis. See [MIDI mapping](../docs/midi-mapping.md) |
| [`task_table_le.csv`](../data/task_table_le.csv) | Task table of the real-time system on the AM3352 |

## Tools that belong to other parts

| Tool | Where |
|---|---|
| Screen emulator (`preview.py`) | [rekordbox 7 screens](../rb7-screens/tools/README.md) |
| `rbprobe.py`, read-only probe for finding rekordbox addresses | [remapping guide](../rb7-screens/docs/REMAPPING.md) |
| Emulator relay and USB/IP devices | [QEMU emulator](../emulation-tool/README.md) |
