# Audio routing and device exposure

These facts come from the official DDJ-RZX Setting Utility and from
ordinary Windows audio APIs - not from firmware analysis.

## External Mixer Mode channel routing

In External Mixer Mode, each of the unit's four mixer channels takes
its USB input from a **fixed** pair of USB audio channels - this is
not software-configurable, just how the unit wires things internally:

| Mixer channel | USB channel pair |
|---|---|
| CH1 | USB 1/2 |
| CH2 | USB 3/4 |
| CH3 | USB 5/6 |
| CH4 | USB 7/8 |

For any of this to actually carry audio, that channel's physical
input-selector switch on the unit itself must be set to **USB**
(as opposed to the analog Line/Phono inputs).

In Internal Mixer Mode, by contrast, USB 1/2 carries the master
output and USB 3/4 carries the headphone/cue output; the unit's own
outputs back to the host use USB 1/2 for CH1, 3/4 for CH2, 5/6 for
CH3, 7/8 for CH4's control-tone signal, and 9/10 for a dedicated
recording output.

## How the device presents itself to Windows

The whole unit shows up as a **single combined device**, labeled
something like "Line (PIONEER DJ DDJ-RZX)" - but it is a genuine
**10-channel multichannel WASAPI device**, not a plain stereo one.
This was confirmed two independent ways: the classic Windows Sound
Control Panel's Advanced tab format dropdown, and a direct
`max_output_channels` query via a standard Python audio library -
both agree on 10 channels.

A plain, ordinary application audio write targeting a specific
channel pair within that 10-channel device, with silence on the
other channels, played back with no error - meaning **no ASIO driver
and no external virtual-audio router (VoiceMeeter, ASIO4ALL, etc.) is
needed** to address individual channel pairs from normal application
code; opening the device in shared WASAPI mode is enough. Where ASIO
is used instead, it ran at 48 kHz with 256-sample buffers (about
5.3 ms of latency).

**Not yet confirmed**: whether multiple independent processes, each
writing their own stereo pair into their own channel offset of the
same 10-channel device at the same time, mix cleanly via WASAPI's own
shared-mode mixing - only a single writer has been tested so far.

## Setting Utility (`DDJ-RZX_Config.exe`)

The official Setting Utility exposes both driver-side settings (Sampling Rate, ASIO Buffer Size) and controller-side settings (**Internal / External Mixer Mode**, **Mixer MIDI Channel**, and **Control Tone / USB** channel input routing).

## Why real audio never crosses the internal i.MX6-AM3352 link

The unit has an internal SPI link between its two main processors (the
i.MX6, which drives the three screens, and the AM3352, which runs the
control-surface/RTOS side) - documented in
[`firmware-decryption.md`](firmware-decryption.md) as the bridge the
official updater uses to flash the AM3352/DSP/panel-MCU side, and in
[`midi-mapping.md`](midi-mapping.md) as also carrying the Utility-menu
text record. It is **not** an audio path, and can't be one: the link runs
at roughly 1.5 Mbit/s raw, while even the smallest plausible stereo PCM
format for this device would need over 90% of that just for one channel
pair, and the device's actual USB audio format (ten channels, 24-bit,
described below) needs 7-15x the link's entire raw capacity depending on
sample rate. The numbers rule it out before anything else does.

Real audio instead goes straight from USB into the AM3352 side, over a
second, separate USB identity the controller presents alongside its
MIDI/HID interface (see
[`emulation.md`](emulation.md#the-two-separate-usb-identities) for the
full device-identity breakdown): a vendor-class isochronous interface,
10 channels of 24-bit PCM, handled entirely on the AM3352 without the
i.MX6 (or anything it drives) ever being involved. The i.MX6 side has no
audio codec, no ALSA/sound kernel modules, and no audio strings anywhere
in its own software at all - consistent with the rest of this document's
conclusion that it's a display/network processor only.

## Why the DDJ-RZX can't decode audio standalone - confirmed from a sibling product

Earlier sections of this project's private notes closed the question of
whether the DDJ-RZX's i.MX6 (the chip that drives its three screens) could
ever get decoded audio into its mixer path, using the official service
manual's own block diagram: there is simply no audio wiring between that
chip and the rest of the unit at all.

A direct comparison with Pioneer's **XDJ-RX** - a closely related
standalone player on the same i.MX6 BSP lineage, whose own firmware
container this project's decryption method (above) also opens - confirms
this isn't a limitation of the chip itself. The XDJ-RX's firmware ships a
full standalone playback engine (decode, mixing, EQ, effects) as an
ordinary Linux userspace process on its i.MX6, output through ALSA to a
real DAC. The DDJ-RZX's firmware simply never includes that software or
that DAC wiring, because a DJ *controller* has no need to decode audio on
its own - Rekordbox/VirtualDJ do that on the connected PC instead. Same
chip family, same era of BSP; the difference is entirely in what Pioneer
chose to ship for each product, not in what the silicon can do.
