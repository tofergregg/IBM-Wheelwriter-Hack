#!/usr/bin/env python3

import sys

# Loop safely through the control character block
for i in range(1, 32):
    # Ignore native carriage-control codes to avoid breaking your margins
    if i in [0, 7, 8, 9, 10, 11, 12, 13]:
        continue

    # Print the byte label
    sys.stdout.buffer.write(f"Byte {i:02d}: ".encode("ascii"))
    # Send the raw control byte
    sys.stdout.buffer.write(bytes([i]))
    # Send a proper DOS newline to force printing
    sys.stdout.buffer.write(b"\r\n")
