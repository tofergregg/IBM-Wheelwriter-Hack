#!/usr/bin/env python3

import sys, textwrap

# 1. Read your clean Mac C++ source file
filename = 'main.cpp'
if len(sys.argv) > 1:
    filename = sys.argv[1]

with open(filename, "r") as f:
    text = f.read()

# 2. Run the character translation mapping based on your keyboard layout discovery
# Note: Order matters to avoid breaking previous replacements!
translated = ""
for char in text:
    if char == "{": translated += "["   # Strikes left curly brace
    elif char == "}": translated += "]"  # Strikes right curly brace
    elif char == "<": translated += ";"  # Strikes clean less-than sign
    elif char == ">": translated += "'"  # Strikes clean greater-than sign
    elif char == "|": translated += "\\"  # Strikes vertical bar
    elif char == "\\": translated += "~"  # Strikes backslash
    else: translated += char

# 3. Format the translated text to wrap strictly at 20 characters
chunks = textwrap.wrap(translated, width=20, drop_whitespace=False, replace_whitespace=False)

# 4. Join the lines together using true DOS line endings (\r\n)
dos_output = "\r\n".join(chunks) + "\r\n"

# 5. Safely stream the raw 7-bit data straight to your Wheelwriter printer port
sys.stdout.buffer.write(dos_output.encode("ascii", errors="ignore"))
