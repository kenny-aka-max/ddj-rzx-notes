#!/usr/bin/env python3
"""
DDJ-RZX Firmware Update Container Decryptor
--------------------------------------------
Decrypts a Pioneer DJ "DDJRZX.UPD" (or sibling-product, e.g. XDJRX.UPD)
update container into its plain ISO 9660 image, and optionally verifies
and lists the result.

This tool does NOT ship, embed, or derive any Pioneer/AlphaTheta firmware,
firmware content, or decryption key. You supply both yourself:

  - Your own firmware update file, downloaded directly from Pioneer DJ's /
    AlphaTheta's own support site.
  - Your own key file, obtained the same way docs/firmware-decryption.md
    describes: from Pioneer's own published GPL compliance source release
    for this product line (see https://github.com/thomas-alrek/xdj-rx-tools
    for that project's own tooling for fetching it), or from your own
    device's own on-device passphrase file if you have independent lawful
    access to it. This repository does not provide the key.

Put your two files anywhere on disk and pass their paths on the command
line - there is no fixed folder this tool expects them in, but putting
them in a scratch directory of their own (not this repo's working tree)
is good practice, same as this project's own emulator launcher recommends.

Algorithm implemented (see docs/firmware-decryption.md for the full
writeup and provenance):
  - No header; the encrypted body starts at file offset 0.
  - A 16-byte footer: a 12-byte NUL-padded model-ID string, followed by a
    little-endian CRC32 of the encrypted body (an integrity check, not a
    cryptographic signature).
  - AES-256-CBC, independently reset every 512-byte sector.
  - IV per sector = that sector's 0-based index, little-endian 32-bit,
    zero-padded to 16 bytes (the classic Linux "cryptoloop" losetup -e aes
    scheme).
  - Key = the first line of your key file, raw ASCII bytes (NOT
    base64-decoded), truncated/NUL-padded to 32 bytes - standard
    losetup-with-no-hash behavior, not a KDF.

Usage:
    python3 ddj_rzx_update_decrypt.py --firmware DDJRZX.UPD --key aes256.key --out decrypted.iso
    python3 ddj_rzx_update_decrypt.py --firmware DDJRZX.UPD --key aes256.key --out decrypted.iso --list

Requires: pycryptodome (`pip install pycryptodome`)
"""

import argparse
import struct
import sys
import zlib
from pathlib import Path

try:
    from Crypto.Cipher import AES
except ImportError:
    print("This tool needs pycryptodome: pip install pycryptodome", file=sys.stderr)
    sys.exit(1)

SECTOR_SIZE = 512
FOOTER_SIZE = 16


def derive_key(key_file: Path) -> bytes:
    """First line of the key file: first 31 raw ASCII bytes + one forced NUL
    byte (32 bytes total) - this is losetup's own -N/no-hash key setup
    behavior (a NUL-terminated 32-byte C string, never a full 32 bytes of
    passphrase), not a KDF, and not simply the first 32 bytes of the line."""
    data = key_file.read_bytes()
    first_line = data.split(b"\n", 1)[0].rstrip(b"\r")
    return first_line[:31] + b"\x00"


def decrypt_container(upd_path: Path, key: bytes) -> tuple[bytes, str, bool]:
    """Returns (decrypted_body, model_string, footer_crc_ok)."""
    data = upd_path.read_bytes()
    if len(data) <= FOOTER_SIZE:
        raise ValueError(f"{upd_path} is too small to contain a footer")

    footer = data[-FOOTER_SIZE:]
    model = footer[:12].rstrip(b"\x00").decode("ascii", errors="replace")
    expected_crc = struct.unpack_from("<I", footer, 12)[0]

    body = data[:-FOOTER_SIZE]
    if len(body) % SECTOR_SIZE != 0:
        print(
            f"warning: encrypted body ({len(body)} bytes) is not a whole "
            f"number of {SECTOR_SIZE}-byte sectors - trailing bytes will "
            f"be left ciphertext",
            file=sys.stderr,
        )

    actual_crc = zlib.crc32(body) & 0xFFFFFFFF
    crc_ok = actual_crc == expected_crc

    nsectors = len(body) // SECTOR_SIZE
    out = bytearray()
    for i in range(nsectors):
        iv = i.to_bytes(4, "little") + b"\x00" * 12
        cipher = AES.new(key, AES.MODE_CBC, iv=iv)
        out += cipher.decrypt(body[i * SECTOR_SIZE : (i + 1) * SECTOR_SIZE])
    out += body[nsectors * SECTOR_SIZE :]  # any partial trailing sector, left as-is

    return bytes(out), model, crc_ok


def list_iso(iso_bytes: bytes) -> None:
    """Minimal ISO 9660 sanity check + top-level listing, no external deps."""
    if len(iso_bytes) < 0x8800 or iso_bytes[0x8001:0x8006] != b"CD001":
        print("Does not look like a valid ISO 9660 image (no CD001 at 0x8001).")
        return
    vol_id = iso_bytes[0x8028:0x8038].decode("ascii", errors="replace").strip()
    print(f"ISO 9660 volume label: {vol_id!r}")
    print("(For a full file listing, mount the .iso or open it with 7-Zip/archive manager.)")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--firmware", required=True, type=Path, help="Your own .UPD firmware file")
    ap.add_argument("--key", required=True, type=Path, help="Your own AES key file (first line used)")
    ap.add_argument("--out", required=True, type=Path, help="Where to write the decrypted .iso")
    ap.add_argument("--list", action="store_true", help="Print a quick sanity check of the decrypted ISO")
    args = ap.parse_args()

    if not args.firmware.is_file():
        sys.exit(f"error: firmware file not found: {args.firmware}")
    if not args.key.is_file():
        sys.exit(f"error: key file not found: {args.key}")

    key = derive_key(args.key)
    decrypted, model, crc_ok = decrypt_container(args.firmware, key)

    print(f"model string in footer: {model!r}")
    print(f"footer CRC32 check: {'OK' if crc_ok else 'MISMATCH (wrong key, or not this container format)'}")

    args.out.write_bytes(decrypted)
    print(f"wrote {len(decrypted)} bytes to {args.out}")

    if args.list:
        list_iso(decrypted)

    if not crc_ok:
        sys.exit(2)


if __name__ == "__main__":
    main()
