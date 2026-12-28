#!/usr/bin/env python3

import sys

# Sweep cleanly from byte 173 up to the top of the ASCII table (255)
for i in range(128, 256):
    sys.stderr.write(f"Byte {i}\n")
    # Write the raw byte and a space
    sys.stdout.buffer.write(bytes([i]) + b" ")
    sys.stdout.buffer.flush()
    sys.stderr.write("Press <return>")
    input()

sys.stdout.buffer.write(b"\r\n")
