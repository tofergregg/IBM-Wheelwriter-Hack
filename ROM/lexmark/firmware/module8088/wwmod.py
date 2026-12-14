#!/usr/bin/env python3
"""Finish a Wheelwriter option module: pad it, add the trailer, set the checksum.

Usage:  wwmod.py <in.raw> <out.bin>      build a module from nasm output
        wwmod.py --check <module.bin>    verify a module's checksum

The WW30 boot ROM (X200, routine at E000:0F89) accepts a module when the
8-bit sum of
    the bytes at offsets 1, 2, 4 and 8 of the first paragraph, plus
    byte 0 of paragraphs 1, 2, 4, 8, ... (powers of two, within the module)
equals the byte at offset 0Eh of the module's last paragraph. The length in
paragraphs is the word at offset 4. Verified against IBM's printer option ROM
and the WW30 X200 ROM, which both pass.

The last paragraph also carries IBM's trailer at offsets 8-0Dh (00 FF and a
4-byte part number, which the boot ROM copies into a table); we fill it with
00 FF 01 43 99 01 so it has the same shape.
"""
import sys

TRAILER = bytes([0x00, 0xFF, 0x01, 0x43, 0x99, 0x01])


def ww30_checksum(img: bytes, paras: int) -> int:
    s = img[1] + img[2] + img[4] + img[8]
    p = 1
    while p <= paras - 1:
        s += img[p * 16]
        p <<= 1
    return s & 0xFF


def build(raw: bytes) -> bytes:
    if raw[:2] != b"\x55\xaa":
        sys.exit("wwmod: input does not start with 55 AA")
    paras = int.from_bytes(raw[4:6], "little")
    size = paras * 16
    if len(raw) > size - 16:
        sys.exit(f"wwmod: code is {len(raw)} bytes; module is {size} bytes "
                 f"and the last paragraph is reserved")
    img = bytearray(raw) + bytes(size - len(raw))
    last = size - 16
    img[last + 8:last + 14] = TRAILER
    img[last + 14] = ww30_checksum(img, paras)
    return bytes(img)


def check(img: bytes) -> bool:
    paras = int.from_bytes(img[4:6], "little")
    want = img[(paras - 1) * 16 + 14]
    got = ww30_checksum(img, paras)
    print(f"id {img[2]:02X}  flags {img[3]:02X}  {paras * 16} bytes  "
          f"checksum {got:02X} vs stored {want:02X}: {'OK' if got == want else 'BAD'}")
    return got == want


def main() -> None:
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        sys.exit(0 if check(open(sys.argv[2], "rb").read()) else 1)
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    img = build(open(sys.argv[1], "rb").read())
    open(sys.argv[2], "wb").write(img)
    check(img)


if __name__ == "__main__":
    main()
