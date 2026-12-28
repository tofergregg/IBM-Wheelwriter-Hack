#!/usr/bin/env python3
# coding=utf-8

import sys
import os

from PIL import Image

MAXWIDTH = 500

if len(sys.argv) != 2:
    print("Usage:\n\t./sendImage image")
    quit()
im = Image.open(sys.argv[1])
im = im.convert('RGB')

# # resize to at most MAXWIDTH  wide
# if im.width > MAXWIDTH:
#     wpercent = (MAXWIDTH / float(im.width))
#     hsize = int((float(im.height) * float(wpercent)))
#     im = im.resize((MAXWIDTH, hsize), Image.ANTIALIAS)
# b = im.tobytes()
# 
# b2 = b''
# for idx, byte in enumerate(b):
#     if byte < 150:
#         b2 += bytes(0)
#     else:
#         b2 += bytes(255)

# im2 = Image.frombytes('RGB', (im.width, im.height), b2)
# im2.show()
#im.show()
#quit()

for y in range(im.height):
    dot_str = ''
    for x in range(im.width):
        pix = im.getpixel((x,y))[0]
        #print(pix)
        if (pix == 0):
            dot_str += '.'
        else:
            dot_str += ' '
    print(dot_str)
    dot_str = dot_str[:100]
    #import pdb;pdb.set_trace()
    if '.' in dot_str:
        os.system(f"./send_command.py characters '{dot_str}' 3")
    os.system(f"./send_command.py return 2")


