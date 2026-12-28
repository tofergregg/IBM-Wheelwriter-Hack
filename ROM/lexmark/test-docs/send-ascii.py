#!/usr/bin/env python3

import subprocess
import sys

"""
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

def send_text(text):
    # Prepare the printing process to match: | lpr -P Wheelwriter
    try:
        process = subprocess.Popen(
            ['lpr', '-P', 'Wheelwriter'],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE
        )
        
        # Send the payload to the printer and close the stream
        stdout, stderr = process.communicate(input=text.encode('latin-1'))
        
        if process.returncode == 0:
            print(f"Successfully sent ascii text to  Wheelwriter queue.")
        else:
            print(f"Error from lpr: {stderr.decode('utf-8', errors='ignore')}")
            
    except Exception as e:
        print(f"Execution failed: {e}")

def convert_for_ascii(text):
    new_text = ""
    for ch in text:
        if ch == '\n':
            new_text += '\r\n'
        elif ch not in CHARS:
            new_text += ch
        else:
            new_text += f"{bytes([ESC, CARROT, CHARS[ch]]).decode("latin-1")}"
    return new_text

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(f"Usage:\n\t{sys.argv[0]} filename.txt")
        quit()

    sys.stderr.write("Is typewriter in Code Page 850 mode? Y/n: ")
    response = input()
    if len(response) > 0 and response[0].lower() == 'n':
        quit()

    filename = sys.argv[1]

    with open(filename, "r") as f:
        text = f.read()

    text = convert_for_ascii(text)
    send_text(text)


