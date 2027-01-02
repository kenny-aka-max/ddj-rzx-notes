# Tools and data

[← Project front page](../README.md)

## Tools

| Tool | What it does |
|---|---|
| [`ddj_rzx_rgb_midi.py`](ddj_rzx_rgb_midi.py) | PC test utility: performs the SysEx handshake and keepalive, sends solid red/green/blue 800×480 frames to the three screens, and shows the address of each button or control you press on the middle screen. `--no-handshake` rides alongside rekordbox or VirtualDJ. The handshake was derived from USB/MIDI traffic, not firmware binaries |
| [`ddj_rzx_update_decrypt.py`](ddj_rzx_update_decrypt.py) | Decrypts your own downloaded `DDJRZX.UPD` (or a sibling product's) into its ISO image, as [described here](../docs/firmware-decryption.md). You pass your firmware file and key file with `--firmware` and `--key`; neither is shipped or derived here. Keep them outside the repository |

## Data tables

| File | Contents |
|---|---|
| [`keymatrix_left.tsv`](../data/keymatrix_left.tsv), [`keymatrix_right.tsv`](../data/keymatrix_right.tsv) | Panel key-matrix scan tables: frame offset/bit, column, sense port/pin, ARM address. See [panel link protocol](../docs/panel-link-protocol.md) |
| [`task_table_le.csv`](../data/task_table_le.csv) | Task table of the real-time system on the AM3352 |

## Tools that belong to other parts

| Tool | Where |
|---|---|
| Screen emulator (`preview.py`) | [rekordbox 7 screens](../rb7-screens/tools/README.md) |
| `rbprobe.py`, read-only probe for finding rekordbox addresses | [remapping guide](../rb7-screens/docs/REMAPPING.md) |
| Emulator relay and USB/IP devices | [QEMU emulator](../emulation-tool/README.md) |
