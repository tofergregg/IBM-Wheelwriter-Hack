#!/usr/bin/env python3

import sys

# A list of safe extended ASCII ranges to test without triggering printer commands
safe_ranges = list(range(128, 144)) + list(range(160, 255))

for idx, i in enumerate(safe_ranges):
    # Print a new line every 10 characters to prevent buffer overflow
    if idx % 10 == 0:
        if idx > 0:
            sys.stdout.buffer.write(b"\r\n")
        sys.stdout.buffer.write(f"Byte {i:03d}:".encode("ascii"))

    # Write the character byte, followed by a space for readability
    sys.stdout.buffer.write(bytes([i]) + b" ")

sys.stdout.buffer.write(b"\r\n")
