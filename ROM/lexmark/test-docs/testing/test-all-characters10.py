#!/usr/bin/env python3

import sys
do_not_print = [
    7,   # beep
    10,  # line feed
    11,  # double line feed
    12,  # page feed
    13,  # carriage return
    15,  # turn on "compressed"?
    16,  # turn on "compressed"?
    17,  # turn on "compressed"?
    19,  # turn off "compressed"
    28,  # tab
    135, # beep
    138, # line feed
    139, # double line feed
    140, # page feed
    143, # turn on "compressed"?
    144, # turn on "compressed"?
    145, # turn on "compressed"?
    147, # turn off "compressed"
]

# special characters:
# 171 } or 1/2 
# 172 { or 1/4
# 241 ` or +- 
# 248 ~ or º
# 253 | or superscript 2

# still missing:
# <
# >
# \
# ^

# Generate rows of characters from standard to extended ASCII
for i in range(256):
    # Print the line label at the start of each 16-character row
    if i % 16 == 0:
        # Use proper DOS \r\n line ending before the next label
        sys.stdout.buffer.write(b"\r\n")
        sys.stdout.buffer.write(f"Line {i:03d}: ".encode("ascii"))

    # Write the raw character byte directly
    if i not in do_not_print:
        sys.stdout.buffer.write(f"[{i}]".encode("ascii"))
        sys.stdout.buffer.write(bytes([i]))
    else:
        sys.stdout.buffer.write(bytes([ord('.')]))

# Print one final DOS newline at the very end
sys.stdout.buffer.write(b"\r\n")

