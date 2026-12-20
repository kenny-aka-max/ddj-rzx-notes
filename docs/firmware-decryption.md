# Firmware update container format

**This repository does not include any Pioneer/AlphaTheta firmware,
firmware contents, or decryption keys.** Everything in this document
is a description of the *container format* - how the publicly
downloadable update file is structured - not its contents, and not
the means to unlock it.

## Getting the firmware yourself

If you want to examine your own unit's firmware, download the
official DDJ-RZX firmware updater directly from Pioneer DJ's own
support site. This repository doesn't mirror, host, or link around
that - get it straight from the manufacturer.

## The container

The updater's main payload is a single opaque, AES-encrypted
container file. Structurally:

- It's wrapped by the PC-side updater tool's own container format
  (which is not itself encrypted, and is simply the updater
  application's packaging).
- The actual firmware payload inside that is AES-encrypted. Every
  released version examined starts with the same fixed header bytes,
  and ends with a short plaintext version-tag footer identifying the
  release - everything in between is opaque ciphertext without the
  right key.
- This project has not found the decryption key anywhere in the
  update package, the PC-side updater application, or any
  network traffic exchanged during a real update - a live capture of
  an actual firmware update showed the file transferred byte-for-byte
  unmodified from the PC to the unit, meaning whatever can decrypt it
  must already live on the device side, not get negotiated over the
  wire.

## Where the key comes from

This device shares a lot of its engineering lineage with Pioneer DJ's
**XDJ-RX**, a closely related, earlier product (confirmed by
matching internal build-system metadata between the two). The
[xdj-rx-tools](https://github.com/thomas-alrek/xdj-rx-tools) project
documents obtaining that product's own firmware decryption key from
Pioneer's own published GPL compliance source release for that
product, rather than by extracting it from the encrypted firmware
itself.

**That same key has been found to successfully decrypt the DDJ-RZX's
firmware container too**, consistent with the shared lineage above.
This repository does not restate that key - if you want to decrypt
your own, lawfully-downloaded firmware, obtain the key the same way
that project describes (from Pioneer's own GPL release), or use that
project's own tooling, rather than asking here for a copy of it.

## The exact cipher scheme

[xdj-rx-tools](https://github.com/thomas-alrek/xdj-rx-tools) also
documents, in its own public GPL-licensed source, exactly how the
container is encrypted - confirmed here to match the DDJ-RZX's
`DDJRZX.UPD` too (verified by reproducing its own already-published,
known-good decrypted image byte-for-byte):

- No header; the encrypted body starts at file offset 0.
- A 16-byte footer at the end: a 12-byte NUL-padded model-ID string,
  followed by a little-endian CRC32 of the encrypted body (used by the
  updater as an integrity check, not a cryptographic signature).
- **AES-256-CBC, independently reset every 512 bytes** - not one
  continuous stream over the whole file.
- The IV for each 512-byte sector is just that sector's 0-based index,
  as a little-endian 32-bit integer, zero-padded out to 16 bytes -
  the classic (and, by modern standards, weak) Linux kernel
  "cryptoloop" `losetup -e aes` IV scheme. This is a legacy embedded
  Linux convention Pioneer used as-is, not anything custom.
- The 32-byte key itself is derived from the on-device passphrase file
  by taking its first line and truncating/NUL-padding it to 32 bytes -
  again, standard `losetup`-with-no-hash behavior, not a KDF. (This
  repository still does not restate the passphrase file's contents -
  see above for how to obtain it.)

None of this is specific to this project; it is simply restating what
`xdj-rx-tools` already documents in public, GPL-licensed source, now
confirmed to apply unchanged to the DDJ-RZX's own container.

This also isn't limited to two products: the same algorithm, applied with
a key obtained the same way (from that *other* product's own published
GPL compliance release, never the DDJ-RZX's or XDJ-RX's), has now been
independently confirmed to cleanly decrypt a current **XDJ-XZ** firmware
update too - footer model string and integrity check both correct, output
a valid ISO 9660 image. Three for three suggests this is a shared, whole-
product-line convention rather than something specific to any one device,
which is worth knowing if you're working on a different sibling product
and wondering whether any of this applies to you.

## What's inside (high-level summary)

Once decrypted, the `DDJRZX.UPD` payload is a standard mountable **ISO 9660** image containing the embedded Linux system for the **i.MX6** (display/network) side:
- **Bootloader & Kernel**: U-Boot and a Linux `3.0.101` kernel.
- **Root filesystem**: A minimal embedded Linux userland (DirectFB-based display stack, `imageRecv` network daemon, and standard init/shell utilities), with no USB host-mode storage drivers or audio decode libraries.

## How the update process works (end-to-end)

The official updater (`DDJUpdate.exe`) handles two separate update targets, matching the dual-SoC hardware split:

1. **Entering Update Mode**: Powering on the unit while holding **SYNC + SHIFT** puts it into network update mode.
2. **i.MX6 Linux Side (`DDJRZX.UPD`)**:
   - The i.MX6 brings up `g_ether.ko` (`usb0` at `192.168.110.1/24` with `dhcpd`).
   - **TCP port `10000`**: receives `DDJRZX.UPD` byte-for-byte (`nc -l -p 10000 > DDJRZX.UPD`).
   - **TCP port `10001`**: receives the PC's IP address (`nc -l -p 10001 -w 10 > /tmp/ipaddr`).
   - **TCP port `10002`**: status/error channel back to the PC (`nc ${pc_ipaddr} 10002`).
   - `decrypt_update.sh` mounts `DDJRZX.UPD` via `losetup -e aes` using the on-device key, copies `lib/*`, and executes `./update NET ${ip_addr}` (no asymmetric signature check in `decrypt_update.sh` itself).
   - The `update` binary (`NandDownloader` / `UbootNandDownloader` / `UbifsNandDownloader`) expects `release.txt` and `fw_env.txt`, uses A/B NAND partitions (`bootargs_nand_A` / `bootargs_nand_B`), and verifies flash writes via `nanddump` + `md5sum`.
3. **AM3352 / DSP / Panel MCU Side (`DDJ-RZX_UP.upd`)**:
   - The `DDJ-RZX_UP.upd` container holds the sub-images for the **AM3352** RTOS (`main_image`), **DSP**, and the two **M16C/64A** panel microcontrollers (`SUB` / `SUB_B` / `EUP` / `EUP_B`), which are flashed over the AM3352's internal links (SPI / shared memory).
   - That internal link is a dedicated SPI bridge, `/dev/spidev2.0` on
     the i.MX6 side, separate from the panel-scanning SPI link
     documented in [`panel-link-protocol.md`](panel-link-protocol.md).
     It exchanges fixed 232-byte frames in each direction (CRC-16 over
     the first 48 bytes on the way out, over 230 bytes on the way
     back, byte-swapped to big-endian on the wire), polled roughly
     every 500 microseconds by a dedicated real-time-priority thread.
     A single command byte in the outgoing frame (`0xA5`) is what
     actually puts the AM3352 side into update mode and is what the
     i.MX6 updater waits to see acknowledged before it starts flashing
     anything - this is the concrete mechanism behind the "### UPDATE
     START ... ### / ### Waiting for Update Start Acknowledgement from
     AM3352... ###" messages the updater prints.
   - That same 232-byte bridge is not update-only - in normal operation
     it is how the AM3352 side pushes the **Utility settings menu**
     (reached on real hardware by holding **[WAKE UP (UTILITY)]** for
     over a second, per the service manual) to the i.MX6 side for
     display on the center screen: a 208-byte structured record at
     response bytes `0x14`-`0xe3` (right before the frame's own CRC),
     sent as a three-part sequence (record-kind byte `0x13`, then
     `0x23`, then `0x33`) that fills a double-buffered, 14-row table
     (each row: a row number, two display-flag bits, a 25-byte label,
     and a 14-byte value string) before the i.MX6 side swaps it onto
     the visible screen. This is a genuine runtime protocol detail, not
     an update-mode-only mechanism - the same link carries both.

## Why document this at all

Knowing that the container is "just AES, with a key sourced from the
vendor's own GPL compliance release for a sibling product" - rather
than some exotic, undocumented scheme - is itself useful preservation
information: it tells you this firmware isn't permanently opaque, and
points at where the legitimate key actually comes from, without this
project needing to redistribute anything Pioneer hasn't already
chosen to publish itself (via the GPL release).

## Integrity checks on the update process (or lack thereof)

Reverse-engineering of the update path (`decrypt_update.sh`, the
`update` binary, and `UbifsNandDownloader`) found **no internal SHA
hash, HMAC, RSA/ECDSA signature, or any other cryptographic integrity
check** on the decrypted firmware content itself. What the device does
verify:

- **Container-level CRC32**: the AES-encrypted `DDJRZX.UPD` payload has
  a 12-byte NUL-padded model-ID string + little-endian CRC32 of the
  encrypted body. This is checked by the PC-side updater before
  transfer and is **not** a cryptographic signature - it guards against
  accidental corruption during download, not against tampering.
- **Flash write verification**: after programming each NAND block,
  `nanddump` + `md5sum` is used to confirm the bytes were written
  correctly to the physical flash. This checks that the write
  succeeded, not that the content is authentic.

**Consequence**: once you have the AES key (obtained from Pioneer's
own GPL compliance release for the XDJ-RX, as documented above), you
can modify the decrypted `DDJRZX.UPD` contents however you like,
re-encrypt it with `losetup -e aes` using the same key, and flash it
to the unit via the same TCP port `10000` path. The device will
decrypt your modified image and program it without any internal
signature or SHA gate stopping it.

## A/B NAND banks

The embedded Linux side keeps **two redundant copies of the kernel
image only** - not the whole system - across two NAND partitions:

- `/dev/mtd3`, labelled in the updater's own strings as `"Linux Kernel
  Bank A"`.
- `/dev/mtd4`, labelled `"Linux Kernel Bank B"`.

Both are written from the same `images/uImage` file; U-Boot keeps
matching per-bank boot-argument environment variables,
`bootargs_nand_A` and `bootargs_nand_B`, so it can be pointed at
either one. This is the standard embedded-Linux A/B pattern for a
crash-safe kernel update: write the new kernel to the *inactive*
bank, verify the write, then flip the boot selector - so a failed or
interrupted update to one bank can't leave the unit unable to boot.

The root filesystem (`/dev/mtd5`, `images/rootfs.cramfs`) and the
other partitions (`u-boot.bin.nand` on `/dev/mtd0`, `pdj.tar.gz` on
`/dev/mtd7`, `gui.tar.gz` on `/dev/mtd9`, plus a UBIFS-formatted
target) are each written once, with **no A/B pair** - only the kernel
gets the redundant-bank treatment.

The `update` binary's own logic for which bank becomes active is a
genuine environment-variable toggle (it reads the current
`kernel_bank` value, compares it, and writes one of two values back),
not a hardcoded reset to a fixed bank - but the exact two values it
toggles between, and whether a dual-target update (one that flashes
both banks in the same run) also flips the selector afterward, were
not fully pinned down from the binary alone. Treat "which bank is
active after an update" as a real but not completely nailed-down
mechanism, not a settled fact.
