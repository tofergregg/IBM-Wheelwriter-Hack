#!/usr/bin/env python3

import sys, textwrap, time

filename = 'main.cpp'
if len(sys.argv) > 1:
    filename = sys.argv[1]

with open(filename, "r") as f:
    text = f.read()

# 2. Break up consecutive operators to prevent the typewriter from triggering macro commands
text = text.replace("<<", "< <").replace(">>", "> >")

# 3. Format lines to strictly wrap at 20 characters
chunks = textwrap.wrap(text, width=20, drop_whitespace=False, replace_whitespace=False)
formatted_text = "\r\n".join(chunks) + "\r\n"

# 4. Stream data using the inverted raw byte map for your exact wheel layout
for char in formatted_text:
    if char == "{":
        # Raw byte 172 (Triggers physical left brace)
        sys.stdout.buffer.write(bytes([172]))
    elif char == "}":
        # Raw byte 171 (Triggers physical right brace)
        sys.stdout.buffer.write(bytes([171]))
    else:
        sys.stdout.buffer.write(char.encode("ascii", errors="ignore"))
    
    # 2-millisecond safety delay to prevent ancient buffer overruns
    time.sleep(0.002)
