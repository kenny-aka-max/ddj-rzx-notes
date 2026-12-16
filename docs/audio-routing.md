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
