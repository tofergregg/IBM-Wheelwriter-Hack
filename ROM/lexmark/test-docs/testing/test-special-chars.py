#!/usr/bin/env python3

import sys

"""
To run through printer:

./test-special-chars.py | lpr -l -P Wheelwriter

The printer must be in Code Page 850 mode, which
must be set manually, it seems:

1. Turn on typewriter
2. Type Code-5 to get into printer mode
3. Type 6 to put printer offline (will move to middle)
4. Type Code-Shift-W to put into Page 850 mode
5. Press 6 again to go back to online mode (will not move)
6. Profit
"""
ESC = 0x1b
CARROT = 0x5e 
CR = '\r\n'
CHARS = {'<'  :0x15,
         '>'  :0x14,
         '\\'  :0xfc,
         '^'  :0xbd, # was 0x9b
         '`'  :0xf1,
         '{'  :0xac,
         '}'  :0xab,
         '|'  :0xfd,
         '~'  :0xf8,
         }

# set 2nd character mode
# sys.stdout.buffer.write(bytes([ESC, 0x36]))

sys.stderr.write("Is typewriter in Code Page 850 mode? Y/n: ")
response = input()
if len(response) > 0 and response[0].lower() == 'n':
    quit()

for char, val in CHARS.items():
    sys.stdout.buffer.write(f"Val: {hex(val)}:".encode("ascii"))
    sys.stdout.buffer.write(bytes([ESC, CARROT, val]))
    sys.stdout.buffer.write(f"{CR}".encode("ascii"))


