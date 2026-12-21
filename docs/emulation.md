# Running the DDJ-RZX under QEMU - with real DJ software attached

This documents a working software emulation of the DDJ-RZX's i.MX6
("Linux/GUI") side, built by a companion research effort on top of the
[`cdj-nxs2-qemu`](https://github.com/Stijn-Jacobs/cdj-nxs2-qemu) (GPL-2.0-or-later)
project's approach for Pioneer's i.MX6-based players, plus a separate
USB/IP virtual-device layer that lets **real, unmodified official DJ
software** (VirtualDJ, and partially rekordbox 6) on the same Windows PC
recognize and drive the emulated unit over USB and network, exactly as it
would a physical one.

The **real** Pioneer player binary (`lcdapp`) runs unmodified inside the
QEMU guest; nothing in it is patched, patched-in, or reimplemented. This is
useful for preservation (running the unit's software without the physical
hardware) and for interoperability testing (checking how official or
third-party software actually talks to the device, without needing a spare
unit to risk).

Only the i.MX6 Linux side is executed. The AM3352 RTOS side (real panel
scanning, audio DSP, the physical M16C panel MCUs) is **not** run anywhere
in this setup - see "What this does not do" below for exactly what's
faked versus real.

**A ready, one-command tool for this is included:** [`../emulation-tool/`](../emulation-tool/).
On Windows with MSYS2 installed, `boot_ddjrzx.sh` (or either `.bat` launcher,
which just invokes it) builds the framework, decrypts and installs your own
firmware, boots QEMU with the correct three-screen layout, starts the
network relay, and attaches the USB/IP device - all the steps described
below, run in order, with the bugs found getting there already fixed (MSYS2
shell/PATH quirks, a 32-bit-ARM build fix, a QEMU netdev reconnect bug, and
more). The sections below explain what it does and why, and are what you'd
follow to reproduce this on another platform or from scratch.

## Part 1: booting the real player binary in QEMU

### Why the vendor kernel can't boot on stock QEMU

The vendor's own kernel image won't boot on a generic QEMU machine - it
contains Pioneer's i.MX6 board bring-up code (DDR training, clock tree,
UART/USB/SPI register setup) wired to the *real* chip's memory addresses,
which don't exist on QEMU's generic `virt` board (whose PL011 UART, DRAM
base, etc. are all at different addresses). Booting it there crashes
immediately in an exception loop before anything useful happens - this was
independently confirmed by directly reading QEMU's own `-d int` exception
logs from four separate attempts (`virt`, `versatile`, `vexpress`,
`mcimx6ul-evk`), every one of which produced nothing but repeated identical
Data/Prefetch/Undefined-Instruction exceptions and zero boot output.

### The working approach: a stock kernel, fake devices

1. A **stock, generic Linux kernel** (kernel.org source, not the vendor's)
   built for QEMU's `virt` machine - no Pioneer-specific hardware
   assumptions at all.
2. The DDJ-RZX's own **rootfs/initramfs**, repacked from the
   already-decrypted firmware update (see
   [`firmware-decryption.md`](firmware-decryption.md)) to run under that
   generic kernel, completely unmodified.
3. A small `LD_PRELOAD` shared library (a "stand-in", the same mechanism
   `cdj-nxs2-qemu` uses for its other i.MX6 players, e.g. the XDJ-RX) that
   intercepts the handful of `open`/`ioctl`/`mmap` calls the real player
   binary makes to talk to hardware, and answers them itself.

### Devices the stand-in library fakes

Worked out by decompiling the player's own device-access functions, one
stand-in device at a time, by watching the serial console for the next
thing it tried to open and failed on:

| Device | What it's for | Stand-in behavior |
|---|---|---|
| `/dev/gpiodrv` | 21 GPIO lines (panel buttons/LEDs) | Reports idle-high |
| `/dev/ak4187_0/1/2-0048` | the three touch controllers | Forwards real mouse/touch events from QEMU's virtual tablet device, scaled into the controller's own ADC coordinate range |
| `/dev/mxc_ipu` | i.MX6 Image Processing Unit (display + video-overlay pipeline) | Answers the format/config `ioctl`s, backs frame-buffer `mmap`s with real memory, and (once the video-overlay path mattered - see Part 3) copies the decoded video buffer onto the output buffer the player reads back |
| `/dev/fb0`/`fb1`/`fb2`/`fb4` | the unit's three screens' framebuffers | `fb0`/`fb2`/`fb4` (center/left/right) are blitted to QEMU's own virtio-gpu output, genuinely visible in a window |
| `/dev/spidev2.0` | the SPI bridge to the AM3352 RTOS (panel/button/USB state) | Answers the player's polls with a synthetic panel-state frame - see "The SPI bridge protocol" below |

With every one of those served, the player boots with **zero hardware
errors** and its GUI genuinely renders on screen - confirmed visually, not
just inferred from logs - and reacts to real touch input from the host's
mouse.

## Part 2: the SPI bridge protocol (i.MX6 ↔ AM3352)

This is the same physical link described from the AM3352/M16C firmware's
own side in [`panel-link-protocol.md`](panel-link-protocol.md); from the
i.MX6 Linux player's side, it talks to the AM3352 over `/dev/spidev2.0`
(ECSPI2). Making the stand-in's fake response actually get accepted and
acted on needed three separate, non-obvious fixes:

1. **Frame length is 232 bytes each way, not 64.** An early guess capped
   the response at 64 bytes (the part that looked constant in early
   captures); the extra ~170 bytes carry panel state the UI genuinely
   needs, and a truncated response left that state permanently stale.
2. **A CRC-16/X-25 check on the response.** The player computes a
   CRC-16/X-25 (polynomial `0x8408`, the same algorithm used on the M16C
   panel frames) over the first 230 bytes of the response and requires the
   trailing 2 bytes to make that checksum's residue zero before it will
   act on the response at all. A checksum-invalid response (an all-zero
   frame, for instance) is **silently discarded** and retried - this
   looked like a closed "gate" at first, but was actually a plain checksum
   reject, with no gate involved.
3. **A startup-completion flag that turns out to open on its own.** The
   response is only parsed once a background thread inside the player
   finishes its own startup sequence and sets a ready flag. An early
   working theory assumed this flag might never be set in QEMU and
   proposed binary-patching the player to force it open - that patch is
   **not needed and should not be used**: once every device the player
   depends on at startup is genuinely served (in particular, once the
   touch controllers stop failing to open), the flag opens correctly on
   its own, on the completely unmodified player binary. An earlier
   "symptom" that looked like a permanently closed flag turned out to be
   an unrelated single corrupted byte in a working copy of the initramfs,
   not a real blocker.

With all three addressed, the loop closes end-to-end: a synthetic SPI
response reaches the player's parser, passes its checksum, and produces a
real, visible change in what's drawn on screen - on the unmodified player
binary throughout. The parsed fields include a play/transport state, a
per-deck/mixer state, eight fader values, several knob/mixer values,
jog/encoder position, and multiple pad/button groups, all wired to
edge-triggered UI handlers (a field has to *change* between polls to
produce a visible reaction, not just hold a value).

A field sweep found five distinct top-level screen states selected by
particular response bits. All five now have firmware-confirmed names, read
straight out of the player's own state-name table: `MODE_NORMAL` (the
four-deck overview), `MODE_SERVICE`, `MODE_UTILITY`, `MODE_DEMO`, and
`MODE_SCR_SAVER`. One of those, `MODE_UTILITY`, was fully solved: it's the
same on-unit settings menu real hardware reaches by holding **[WAKE UP
(UTILITY)]** for a second (see
[`midi-mapping.md`](midi-mapping.md#the-units-midi-mode-setting-and-why-third-party-mappings-need-general-mode)
for what's in it) - it renders empty in the sweep only because the sweep
never sent it the structured 208-byte menu record the AM3352 pushes over
the same SPI bridge; feeding that record through the stand-in makes the
real 14-row settings table render correctly, labels and all. `MODE_DEMO` -
the unit's built-in marketing demo loop - also renders correctly: a
feature-description slide on the left screen, a live-looking 4-deck
overview with a sampler pad section in the center, another deck/sampler
view on the right, firmware-driven and unmodified, no DJ software
involved:

![The unit's own built-in MODE_DEMO marketing demo loop, running across all three screens](images/mode-demo-three-screens.png)

`MODE_SERVICE` still renders blank - but this is now understood rather
than just observed: the player's own screen-content function that would
push imagery for the other states has explicit cases for three of the
five numeric states and an unconditional "do nothing" fallthrough for
everything else, state 1 (`MODE_SERVICE`) included. It isn't a missing
asset or a timing gate this testing failed to trigger - that particular
function simply has no code path for this state at all. Whether some
*other*, not-yet-located function handles it under a different trigger
(a dedicated service-mode entry sequence, say) is still open.

## Part 3: getting real DJ software to recognize the emulated unit

This is the newer and larger half of the work, and it closes most of what
an earlier version of this document called "not currently exposed to
Windows at all."

### The two separate USB identities

The physical controller presents **two independent USB devices** down one
cable:

- **`2b73:000f`** - a CDC-ECM network adapter (Windows calls it a Belcarra
  USBLAN device named "DDJ-RZX", obtaining `192.168.110.254/24` by DHCP
  from the unit at `192.168.110.1`). This is the transport the
  screen-image protocol rides on (see
  [`screen-protocol.md`](screen-protocol.md)) - it is **not** audio or
  MIDI.
- **`2b73:0014`** - a composite media device: a Pioneer vendor-specific
  audio interface (class `0xFF`, with an isochronous pair), a standard
  UAC1 AudioControl interface (used only to group the MIDI interface, not
  for standard audio), a MIDI-Streaming interface, and a HID interface.
  This carries USB-MIDI (buttons/LEDs/the SysEx authentication handshake
  described in [`security-handshake.md`](security-handshake.md)) and the
  vendor isochronous audio path.

Decompiling the AM3352 firmware's own USB descriptor tables recovered the
**exact, complete configuration descriptor** for `2b73:0014` - every
interface, endpoint, and class-specific descriptor byte, cross-checked
against Windows's own live Plug-and-Play view of a real connected unit
(interface numbering, endpoint directions, HID report descriptor length,
etc. all match).

The firmware actually carries **two** descriptor profiles for this
identity, not one - a 3-interface, 64-byte-endpoint full-speed profile
(`bConfigurationValue=2`) and a 4-interface high-speed profile with the
vendor isochronous pair (`bConfigurationValue=1`). These are not two
simultaneous configurations; they're USB's normal full-speed/high-speed
*alternate descriptor* mechanism for one device. The firmware selects
between them by reading the AM335x MUSB core's own `POWER` register
(`HSENAB`/`HSMODE` bits) right after attach and picking the matching
table entry - no link-negotiation logic of its own, just reading back
what the USB core already decided. On any present-day USB host
(including the USB/IP setup below) that resolves to the high-speed
profile, which is the one Windows actually shows in Plug-and-Play (HID
at interface 3, matching the recovered descriptor above).

### A host-side USB/IP virtual device for `2b73:0014`

[USB/IP](https://github.com/vadimgrn/usbip-win2) is a standard way to make
a software-only USB device appear to Windows: a small server speaks the
USB/IP wire protocol over a TCP socket, and a USB/IP client driver (on
Windows, the open-source `usbip-win2`) presents whatever that server
describes as a real local USB device, through a standard emulated USB host
controller.

A prototype server for exactly `2b73:0014`, built from the recovered
descriptor tree above, answers:

- Standard enumeration (device/config/string/HID descriptors, exactly as
  recovered from the firmware).
- The USB-MIDI SysEx authentication handshake (poll → device-ready →
  host-hello → device-challenge → host-response → accept), reproducing the
  real device's FNV-1a-based exchange described in
  [`security-handshake.md`](security-handshake.md).
- UAC endpoint sample-rate control (`SET_CUR`/`GET_CUR` on 44.1/48/96 kHz),
  both the standard-endpoint and class-endpoint request forms (the real
  Pioneer audio driver uses the class form).
- The `DDJ-RZX_Config.exe` vendor control-transfer protocol, for the parts
  already documented in [`config-utility-protocol.md`](config-utility-protocol.md).
- A control channel for injecting synthetic device→host MIDI (so button
  presses / LED changes can be tested without real hardware).
- The isochronous audio endpoints, currently answering with silence (no
  real vendor audio protocol implemented yet).

With this attached through `usbip-win2`, **Windows enumerates the emulated
unit as a genuine USB Composite Device** - a MIDI endpoint named "DDJ-RZX",
an audio endpoint, and a HID child device, all reporting no driver
problems, indistinguishable at the PnP level from a real connected
controller.

### VirtualDJ: fully working, screens included

With the USB/IP device attached and a small host-side network relay
bridging the QEMU guest's emulated Ethernet to the loopback interface (so
the guest's UDP discovery beacon and TCP screen connections can reach a
real Windows process on `127.0.0.1`), **VirtualDJ connects to the emulated
unit exactly as it would a physical one**:

- It completes the USB-MIDI SysEx handshake once (an early attempt had a
  response-timing bug that caused a 47,000-message handshake storm that
  silently blocked VirtualDJ's window from ever opening - fixed by matching
  the real device's "only announce ready while still unauthenticated"
  behavior, confirmed by comparing against a real device's own USB capture).
- It discovers the unit's screen service over the network plane and opens
  TCP connections on three ports (one per screen).
- It streams real `ClearVideo`/`DrawVideo` JPEG frames to the emulated
  unit, which the real player binary decodes with its own `libjpeg` and
  pushes through the i.MX6's image-processing-unit video-overlay path -
  which needed its own stand-in fix (the overlay path is separate from the
  plain framebuffer path used for the stock GUI, and wiring it through was
  a second, distinct piece of work from Part 1's display stand-in).
- The result, confirmed by screenshot: **VirtualDJ's actual deck screens
  (waveform, hot cues, transport) render live on the three emulated
  screens**, continuously updating as VirtualDJ's own UI changes.
- Sending synthetic device→host MIDI through the USB/IP server's control
  channel (e.g. a note for the Deck-2 MASTER button) makes VirtualDJ update
  the corresponding controller LED back over the same MIDI link - proving
  the control-surface path is genuinely two-way, not just handshake-deep.

### rekordbox 6: experimental, manual-only, two partial approaches

**VirtualDJ is the fully-supported, tested path** - `emulation-tool/boot_ddjrzx.sh`
handles it completely automatically (build, boot, network relay, USB/IP
device, all in one command). rekordbox 6 is harder, remains experimental,
and is **not** run automatically by the launcher; two separate approaches
were tried, each getting partway there with its own real, unresolved
issues. Pick one manually if you want to experiment with rekordbox
specifically - neither is a finished, clean recipe yet.

rekordbox 6 only starts its DDJ-RZX network/screen manager (`DdjManager`)
once it has found an active Windows network adapter whose description is
**exactly** `"DDJ-RZX"` - i.e. it's gated on the real unit's `2b73:000f`
CDC-ECM/Belcarra-USBLAN network identity being present.

**Approach A - [`tools/rb6_frida_attach.py`](../emulation-tool/tools/rb6_frida_attach.py)
(run by hand, or via the included `.bat`):** injects a fake adapter answer
into rekordbox's own process via Frida and directly calls its internal
`DdjManager::start`, bypassing the real enumeration entirely. Gets the
center screen rendering real `DrawVideo`/`DrawImageAt` content from an
unmodified rekordbox - but **crashes rekordbox if it reaches the side
screens** (root-caused: a null field on an internal singleton that only
rekordbox's real enumeration would normally populate, since this approach
bypasses it). USB-MIDI control does not come up this way either. See the
script's own docstring for the full known-issues list; it targets
rekordbox 6.8.8's exact code addresses and will need updating for a
different build.

**Approach B - [`tools/ddjrzx_usbip_netdev.py`](../emulation-tool/tools/ddjrzx_usbip_netdev.py),
a second, real USB/IP device** implementing the actual `2b73:000f` identity
(a genuine CDC-ECM gadget, its own small DHCP server, an L2 bridge into the
QEMU guest's network) so **Windows creates a genuine, driver-backed network
adapter named exactly "DDJ-RZX"** - nothing faked inside rekordbox's own
process. With that adapter present and attached as a second USB/IP port
alongside the existing `2b73:0014` device, rekordbox enumerates on its own,
and - once that device is detached/reattached once over USB/IP (a real PnP
replug) - runs its own, completely unmodified `DdjManager::stop`/`::start`,
performs the real UDP PDJ-Netsearch discovery, and opens all six TCP screen
channels (`45123`-`45128`) to the guest. Confirmed live: a ~100-second
streaming session with ~155,000 frames crossing the link and ~17,000 back,
zero dropped frames, real screen content rendering (see the screenshots
below) - genuinely further along than Approach A in one sense (real
enumeration, no process-internal faking), but with its own serious open
issues:
- USB-MIDI still doesn't come up: root-caused to rekordbox's internal
  `USBDeviceValidation` scanning the legacy `\\.\HCD0`-`\\.\HCD9`
  host-controller interface, which `usbip-win2`'s virtual USB controller
  (a modern UDE-based driver) never registers at all - confirmed by
  directly probing for it with and without the device attached. This isn't
  fixable by changing our device's descriptors; it would need a different
  USB/IP driver with an older-style virtual host-controller model.
- The one session where the six-screen stream stopped after roughly 95
  seconds turned out not to be an automatic disconnect: the cause traced
  back to the test operator closing rekordbox's main window partway
  through. A follow-up run left rekordbox completely untouched and the
  same six-port stream stayed up, error-free, for over 18 minutes straight
  - confirming there's no hidden timer or retry limit cutting the link off
  on its own. What *does* matter for stability is the UDP discovery beacon
  the emulated unit sends: rekordbox only keeps its screen/video mode
  active while it keeps hearing a fresh discovery reply roughly once a
  second, and the unit's own side gives up on an unanswered beacon after
  about 10 seconds. A relay or bridge standing in for the device has to
  keep answering every beacon continuously - a one-time reply is not
  enough to hold the link open.
- **Repeatedly detaching/reattaching the `2b73:0014` USB/IP device in quick
  succession has triggered a real Windows bugcheck** (`DRIVER_IRQL_NOT_LESS_OR_EQUAL`),
  attributed by Windows' own crash report to Pioneer's real
  `DDJ-RZXAudio64.sys` audio driver, which binds to the emulated device
  automatically since it reports the real unit's VID/PID. A single attach
  for normal use has not shown this; only rapid, repeated cycling did. If
  you try this approach, avoid cycling the device's attach/detach state
  repeatedly in a short span.

## What this still does not do

- **The AM3352 RTOS itself is never executed.** Every SPI-bridge response,
  every USB-MIDI reply, and every HID/audio answer described above is
  synthesized by the stand-in/USB-IP layers from static analysis of the
  firmware, not produced by real RTOS or panel-MCU code running anywhere.
  Building an actual QEMU machine model for that SoC family would be a much
  larger undertaking.
- **Real audio streaming itself is not implemented, though its wire
  format and control protocol are now known.** The vendor isochronous
  interface (`2b73:0014`, interface 0 alternate setting 1: two
  asynchronous isochronous endpoints, `0x01` OUT / `0x82` IN) carries 10
  channels of 24-bit PCM, packed little-endian, 30 bytes per
  sample-frame, at 44.1/48/96 kHz - confirmed from the firmware's own
  USB descriptor tables plus the real, signed Pioneer driver
  (`DDJ-RZXAudio64.sys`, a PortCls/KS miniport, not a standard USB Audio
  Class driver) bound to a real unit. Sample-rate selection is a
  **class-endpoint** control request (`bmRequestType 0x22` for `SET_CUR`
  / `0xA2` for `GET_CUR`, endpoint 2) - the USB/IP server now accepts
  both that form and the standard-endpoint form (confirmed by replaying
  the real driver's exact logged request bytes; it previously only
  matched the standard form and STALLed the real driver's class request
  five times on every stream-start attempt). PCM data itself now moves on
  both endpoints: `0x01` OUT is unpacked and written to a real WAV file,
  and `0x82` IN generates a framed test tone at the negotiated rate.
  Confirmed live with the real driver bound to the emulated device -
  Windows showed it as a normal audio device ("Line (3- PIONEER DJ
  DDJ-RZX)"), and a 440 Hz tone played through it round-tripped to a
  captured WAV measuring exactly 440.0 Hz, at full real-time speed (a
  1-second tone takes about 1 second to play, sustaining roughly 8,000
  isochronous packets/s each direction at 48 kHz). Getting there took a
  second pass: the server originally answered everything - audio and the
  MIDI/HID idle polls the real driver sends tens of thousands of times a
  second - on one blocking, serial path, which held playback to under half
  real-time. It now parses and dispatches requests without blocking,
  throttles the idle MIDI/HID polls to a sane rate instead of answering
  them as fast as they arrive, and schedules audio completions against a
  drift-free clock so brief delays don't accumulate into a slowdown.
- **rekordbox 6 isn't a finished, clean recipe either way** - both
  approaches above are experimental and manual-only, not run by
  `boot_ddjrzx.sh`. Approach A crashes rekordbox on the side screens;
  Approach B's six-screen stream isn't stable long-term (~100 seconds
  before stopping) and carries a driver-stability caution of its own.
  Neither gets rekordbox's MIDI control surface working.
- `MODE_SERVICE` (Part 2) still renders blank - now root-caused to one
  specific draw function never having a code path for this state, though
  whether another function handles it under a different trigger is still
  open.

None of this is a dead end - each is a scoped, understood next step, not a
wall. The fact that both of the two most popular third-party DJ
applications already render live video on the emulated unit's three
screens, with VirtualDJ additionally driving real two-way MIDI control, is
itself the headline result.

## Reproducing the Part 1/2 emulation (boots the real player, interactive panel)

You will need your own lawful copy of the DDJ-RZX firmware, already
decrypted per [`firmware-decryption.md`](firmware-decryption.md) - this
guide does not provide firmware, keys, or any extracted binary.

1. **Toolchain.** A Linux-capable build environment (MSYS2/MinGW64 on
   Windows works) with a C compiler, `make`/`ninja`/`meson`, `clang`+`lld`
   (cross-builds the guest kernel), `flex`/`bison` (QEMU's own build needs
   these; easy to miss on a fresh MSYS2 install - confirmed by testing
   against one), and the [Zig](https://ziglang.org/) compiler (builds the
   stand-in library against the older glibc ABI the firmware's userland
   uses). On MSYS2:
   ```
   pacman -S --needed mingw-w64-x86_64-{gcc,glib2,pkgconf,ninja,meson,SDL2,gtk3,python,pixman,zlib} bison flex make diffutils patch
   ```
2. **Get the framework.** Clone
   [`cdj-nxs2-qemu`](https://github.com/Stijn-Jacobs/cdj-nxs2-qemu). It
   ships `build.sh`, `setup.sh`, and `start.sh` - read their own
   `--help`/header comments; they are the actual supported entry points,
   not something to reinvent. Run:
   ```
   ./build.sh source patches vm linux
   ```
   to get a patched `qemu-system-arm`, a stock Linux 6.12 guest kernel
   built with clang/lld, and the base stand-in library built with Zig.
3. **Add a model profile.** Under `models/`, a profile for this controller
   sets (at minimum): `MODEL_FAMILY=i.MX6`, `MODEL_PLATFORM=linux`,
   `MODEL_LINUX_FAMILY=imx6-pdj`, `MODEL_LAUNCH=vm`, `MODEL_GUEST_ARCH=arm`,
   player path `/root/pdj/lcdapp`, your firmware file's name and SHA-256,
   `MODEL_CONTAINER=aescbc_sector_iso`, `MODEL_KEY=byok` (bring your own
   key - this project never embeds one), the rootfs mapping
   (`images/rootfs.cramfs:/ images/pdj.tar.gz:/root images/gui.tar.gz:/root/gui`),
   and a `MODEL_STANDINS` list naming each device row from the table in
   Part 1 (`spidev`, `ipu`, three `fbdev` rows for the three screens, three
   `tsc` rows for the touch controllers, plus the generic `imx6-pdj` family
   rows for GPIO/udev/etc.).
4. **Custom device kinds.** Two device "kinds" are specific to this
   controller and aren't part of the upstream framework out of the box:
   `spidev` (serves `/dev/spidev2.0`, implementing the frame-length/CRC
   behavior from Part 2) and `ipu` (serves `/dev/mxc_ipu`, including the
   video-overlay compositing used in Part 3). Both are small, self-written
   C files (a few hundred lines each) built against the framework's own
   stand-in build system - write them against the device-access behavior
   you decompile from your own copy of `lcdapp`, the same way this was
   originally worked out: watch the serial console for the next device
   call the player makes and fails on, decompile what it expected, answer
   it, repeat.
5. **Set up and start.** From a fresh clone:
   ```
   ./setup.sh --model <your-model-id>
   ./start.sh --model <your-model-id>
   ```
   `setup.sh --dry-run` shows every step without changing anything first,
   if you want to see what it will do. A roughly-800×480 display mode hint
   (`video=Virtual-1:800x480` on the kernel command line, or an equivalent
   `--win-size`/zoom-to-fit display option) avoids a cropped or tiny
   window.

This is a from-scratch build, not a one-command script for *this*
controller specifically - the framework's build/setup/start pipeline is
real and reusable, but the two custom device kinds and the model profile
are work you do yourself, following the same iterative decompile-and-serve
process this was originally worked out with.

## Reproducing Part 3 (real DJ software attached)

This layer is a separate, standalone piece on top of the QEMU guest above:

1. **Install a USB/IP client.** On Windows,
   [`usbip-win2`](https://github.com/vadimgrn/usbip-win2) provides a
   signed virtual USB host controller driver and an `usbip.exe` CLI.
2. **Run a USB/IP server for `2b73:0014`.** This needs a small USB/IP
   protocol server implementing the descriptor tree and control/endpoint
   behavior described in Part 3 - the exact descriptor bytes are
   recoverable from your own decrypted AM3352 firmware image the same way
   the device descriptor and strings already documented in this repository
   were recovered. A server speaking the standard USB/IP `OP_REQ_DEVLIST`/
   `OP_REQ_IMPORT`/URB framing over a TCP socket is enough; no kernel
   module is needed on the Windows side beyond `usbip-win2`'s own driver.
3. **Attach it:**
   ```
   usbip.exe list -r 127.0.0.1
   usbip.exe attach -r 127.0.0.1 -b 1-1
   usbip.exe port
   ```
   Windows Device Manager should then show a USB Composite Device with a
   MIDI endpoint, an audio endpoint, and a HID child, all with no driver
   problems.
4. **Bridge the network/screen plane.** VirtualDJ (and, with its own
   network identity faked, rekordbox) expects to reach the controller's
   screen service over the CDC-ECM network link. Since the QEMU guest's
   network is otherwise isolated, a small host-side relay process that
   speaks QEMU's `-netdev socket` framing on one side and plain
   loopback UDP/TCP on the other (answering the guest's discovery beacon,
   then forwarding the resulting TCP connections both ways) bridges the
   two. The guest side also needs its network interface actually named
   `usb0` (the player's own code builds the interface name as `usb%d`, not
   `eth%d`) - a kernel command-line option or an init-time rename
   accomplishes this.
5. **Start the DJ software normally** once the USB/IP device is attached
   and the relay is running. **For VirtualDJ this works immediately** -
   the fully-supported path, nothing further needed. **rekordbox 6 needs
   one more, manual, experimental step** - pick one:
   - Run [`tools/rb6_frida_attach.py`](../emulation-tool/tools/rb6_frida_attach.py)
     (or the included `.bat`) after rekordbox is open. Simplest, but
     crashes rekordbox if it reaches the side screens (see its own
     docstring for the full known-issues list).
   - Or attach a **second** USB/IP device for the real `2b73:000f` network
     identity with [`tools/ddjrzx_usbip_netdev.py`](../emulation-tool/tools/ddjrzx_usbip_netdev.py)
     (a genuine CDC-ECM/Belcarra-USBLAN gadget, its own DHCP server, a
     bridge into the guest's network) so Windows creates a real adapter
     named exactly `"DDJ-RZX"` and rekordbox's screen manager starts
     through its own, completely unmodified enumeration path - then
     detach/reattach the `2b73:0014` device **once** (a real PnP replug;
     do not cycle this repeatedly - see the driver-stability caution
     above) to make rekordbox run its restart handler and start
     `DdjManager`.

Neither rekordbox approach is a finished, clean recipe - see "rekordbox 6:
experimental, manual-only, two partial approaches" above for what each one
gets you and its own open issues (USB-MIDI, and the six-screen stream's
long-term stability).
