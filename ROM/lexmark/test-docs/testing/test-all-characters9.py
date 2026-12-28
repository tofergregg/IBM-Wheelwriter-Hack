#!/usr/bin/env python3

import sys
# Generate rows of characters from standard to extended ASCII
# for i in range(32, 127):
# for i in range(172, 256):
# for i in range(153, 256):
for i in range(0, 32):
    # Print the line label at the start of each 16-character row
    if i % 16 == 0:
        # Use proper DOS \r\n line ending before the next label
        if i > 32:
            sys.stdout.buffer.write(b"\r\n")
        sys.stdout.buffer.write(f"Line {i:03d}: ".encode("ascii"))

    # Write the raw character byte directly
    sys.stdout.buffer.write(bytes([i]))

# Print one final DOS newline at the very end
sys.stdout.buffer.write(b"\r\n")

