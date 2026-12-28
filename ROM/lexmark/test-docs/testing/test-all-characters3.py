#!/usr/bin/env python3
import sys

# Loop only through safe printable 7-bit ASCII characters
for i in range(32, 127):
    # Every 10 characters, print a label and wrap to a new line
    if (i - 32) % 10 == 0:
        if i > 32:
            sys.stdout.buffer.write(b"\r\n")
        sys.stdout.buffer.write(f"Byte {i:03d}->".encode("ascii"))
    
    # Write the character byte, followed by a space
    sys.stdout.buffer.write(bytes([i]) + b" ")

sys.stdout.buffer.write(b"\r\n")
