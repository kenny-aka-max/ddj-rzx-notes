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

## What's inside (high-level summary)

Once decrypted, the `DDJRZX.UPD` payload is a standard mountable **ISO 9660** image containing the embedded Linux system for the **i.MX6** (display/network) side:
- **Bootloader & Kernel**: U-Boot and a Linux `3.0.101` kernel.
- **Root filesystem**: A minimal embedded Linux userland (DirectFB-based display stack, `imageRecv` network daemon, and standard init/shell utilities), with no USB host-mode storage drivers or audio decode libraries.

## Why document this at all

Knowing that the container is "just AES, with a key sourced from the
vendor's own GPL compliance release for a sibling product" - rather
than some exotic, undocumented scheme - is itself useful preservation
information: it tells you this firmware isn't permanently opaque, and
points at where the legitimate key actually comes from, without this
project needing to redistribute anything Pioneer hasn't already
chosen to publish itself (via the GPL release).
