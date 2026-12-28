#!/usr/bin/env python3

import sys

# Sweep cleanly from byte 173 up to the top of the ASCII table (255)
# for i in range(172, 256):
# 173: {
for i in range(168, 178):
    # Wrap lines every 10 characters to prevent buffer overflows
    sys.stderr.write(f"Byte {i:03d}\n")
    
    # Write the raw byte and a space
    sys.stdout.buffer.write(bytes([i]))
    sys.stdout.buffer.write(b"\r\n")
    sys.stdout.buffer.flush()
    sys.stderr.write("Press <return>")
    input()

# sys.stdout.buffer.write(b"\r\n")
