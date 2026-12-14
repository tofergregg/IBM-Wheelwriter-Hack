#!/usr/bin/env python3
"""Turn an option-ROM image into rom_image.c / rom_image.h.

Usage: bin2c.py <out_dir> [image.bin]

No image produces an empty image (the window then reads 0xFF, and the
typewriter ignores it because there is no 55 AA header).
"""
import os
import sys

WINDOW = 0x8000


def main() -> None:
    out_dir = sys.argv[1]
    src = sys.argv[2] if len(sys.argv) > 2 else ""
    data = b""
    if src:
        with open(src, "rb") as f:
            data = f.read()
        if len(data) > WINDOW:
            sys.exit(f"bin2c: {src} is {len(data)} bytes; the window holds {WINDOW}")

    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "rom_image.h"), "w") as h:
        h.write("#pragma once\n#include <stddef.h>\n#include <stdint.h>\n"
                "extern const uint8_t ww_rom_image[];\n"
                "extern const size_t ww_rom_image_len;\n")
    with open(os.path.join(out_dir, "rom_image.c"), "w") as c:
        c.write(f"/* generated from {src or '(no image)'} */\n")
        c.write('#include "rom_image.h"\n')
        c.write(f"const size_t ww_rom_image_len = {len(data)};\n")
        c.write(f"const uint8_t ww_rom_image[{max(len(data), 1)}] = {{\n")
        for i in range(0, len(data), 16):
            c.write("  " + ", ".join(f"0x{b:02x}" for b in data[i:i + 16]) + ",\n")
        c.write("};\n")


if __name__ == "__main__":
    main()
