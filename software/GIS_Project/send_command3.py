#!/usr/bin/env python3
# coding=utf-8

# note: if you are on linux, you might have to run
# with sudo
# If you don't want to run with sudo, you can try
# adding dialout to your user (requires a logout to
# take effect:
#    $ sudo usermod -a -G dialout $USER

import os
import sys
import argparse
import socket
import json
from time import sleep as sleep
import errno

import struct
import zlib

DATA_AMOUNT = 1024


def getArgs():
    parser = argparse.ArgumentParser(prog=sys.argv[0])
    parser._action_groups.pop()

    subparsers = parser.add_subparsers(help='sub-command help', dest='command')

    parser_a = subparsers.add_parser('characters', help='characters help')
    parser_a.add_argument('string_to_print', help='e.g., "this is some text"')
    parser_a.add_argument('spacing', type=int, default=10, nargs='?', help='e.g., 12 (default is 10)')

    parser_b = subparsers.add_parser('return', help='return help')
    parser_b.add_argument('vertical', type=int, default=16, nargs='?', help='e.g., 10 (default is 16)')

    subparsers.add_parser('reset', help='reset help')

    parser_d = subparsers.add_parser('movecursor', help='movecursor help')
    parser_d.add_argument('horizontal', type=int, help='horizontal microspaces, positive is right, negative is left, e.g. 10')
    parser_d.add_argument('vertical', type=int, help='vertical microspaces, positive is down, negative is up, e.g., -10')

    parser_e = subparsers.add_parser('image', help='print a small PNG as microdots')
    parser_e.add_argument('image_path', help='path to a small image file, e.g., moog.png')
    parser_e.add_argument('--threshold', type=int, default=128,
                          help='0-255 luminance threshold; darker pixels print as dots (default: 128)')
    parser_e.add_argument('--invert', action='store_true', help='print light pixels instead of dark pixels')
    parser_e.add_argument('--max-width', type=int, default=None,
                          help='resize image to this width before printing, preserving aspect ratio')
    parser_e.add_argument('--max-height', type=int, default=None,
                          help='resize image to this height before printing, preserving aspect ratio')
    parser_e.add_argument('--scale', type=int, default=1,
                          help='microspaces between dots, and vertical microspaces between image rows (default: 1)')
    parser_e.add_argument('--dry-run', action='store_true', help='show the dot pattern and commands without sending them')

    subparsers.add_parser('microspaces', help='prints the number of horizontal microspaces so far on a line')

    return vars(parser.parse_args())


def setup_connection():
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server_address = ('localhost', 10000)
    sock.connect(server_address)
    return sock


def send_command(args):
    sock = setup_connection()

    try:
        message = json.dumps(args)
        sock.sendall(message.encode())
        sock.shutdown(socket.SHUT_WR)

        sock.setblocking(0)
        done = False
        while True:
            try:
                data = sock.recv(DATA_AMOUNT).decode('utf-8')
                if len(data) > 0:
                    if data[-1] == '\0':
                        done = True
                        data = data[:-1]
                    print('Received: %s\n' % data)
                    if done:
                        break
                sleep(0.25)
            except socket.error as serr:
                sleep(0.25)
                if serr.errno != errno.EAGAIN:
                    raise serr

    finally:
        sock.close()


def command_message(args):
    if args['command'] == 'characters':
        return 'Typing "%s" with spacing %d.' % (args['string_to_print'], args['spacing'])
    if args['command'] == 'return':
        return 'Returning cursor to beginning of line.'
    if args['command'] == 'reset':
        return 'Reseting typewriter.'
    if args['command'] == 'movecursor':
        return 'Moving cursor %d microspaces horizontally and %d microspaces vertically.' % (args['horizontal'], args['vertical'])
    if args['command'] == 'microspaces':
        return 'Querying for current number of microspaces.'
    if args['command'] == 'image':
        return 'Printing image "%s" as microdots.' % args['image_path']
    return None


def maybe_send_command(args, dry_run=False):
    msg = command_message(args)
    if msg:
        print(msg)
    if dry_run:
        print('DRY RUN:', args)
    else:
        send_command(args)


def paeth_predictor(a, b, c):
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def read_png_rgba_pixels(path):
    """Small dependency-free PNG reader. Returns (width, height, rows of RGBA tuples).

    Handles the PNG formats usually produced for small icons: 8-bit grayscale,
    RGB, indexed-color, grayscale+alpha, and RGBA. It also handles 1/2/4-bit
    grayscale and palette images.
    """
    data = open(path, 'rb').read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('image command currently expects a PNG file')

    pos = 8
    width = height = bit_depth = color_type = None
    palette = []
    transparency = b''
    compressed = bytearray()

    while pos < len(data):
        length = struct.unpack('>I', data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length

        if ctype == b'IHDR':
            width, height, bit_depth, color_type, compression, filter_method, interlace = struct.unpack('>IIBBBBB', chunk)
            if compression != 0 or filter_method != 0 or interlace != 0:
                raise ValueError('unsupported PNG compression/filter/interlace settings')
        elif ctype == b'PLTE':
            palette = [tuple(chunk[i:i + 3]) for i in range(0, len(chunk), 3)]
        elif ctype == b'tRNS':
            transparency = chunk
        elif ctype == b'IDAT':
            compressed.extend(chunk)
        elif ctype == b'IEND':
            break

    if width is None:
        raise ValueError('PNG is missing IHDR')

    if color_type == 0:
        channels = 1
    elif color_type == 2:
        channels = 3
    elif color_type == 3:
        channels = 1
    elif color_type == 4:
        channels = 2
    elif color_type == 6:
        channels = 4
    else:
        raise ValueError('unsupported PNG color type %d' % color_type)

    if bit_depth not in (1, 2, 4, 8):
        raise ValueError('unsupported PNG bit depth %d' % bit_depth)

    bits_per_pixel = channels * bit_depth
    row_bytes = (width * bits_per_pixel + 7) // 8
    raw = zlib.decompress(bytes(compressed))

    rows = []
    prev = bytearray(row_bytes)
    offset = 0
    for _ in range(height):
        filter_type = raw[offset]
        offset += 1
        scan = bytearray(raw[offset:offset + row_bytes])
        offset += row_bytes

        bpp_filter = max(1, (bits_per_pixel + 7) // 8)
        recon = bytearray(row_bytes)
        for i, value in enumerate(scan):
            left = recon[i - bpp_filter] if i >= bpp_filter else 0
            up = prev[i]
            up_left = prev[i - bpp_filter] if i >= bpp_filter else 0
            if filter_type == 0:
                recon[i] = value
            elif filter_type == 1:
                recon[i] = (value + left) & 0xff
            elif filter_type == 2:
                recon[i] = (value + up) & 0xff
            elif filter_type == 3:
                recon[i] = (value + ((left + up) // 2)) & 0xff
            elif filter_type == 4:
                recon[i] = (value + paeth_predictor(left, up, up_left)) & 0xff
            else:
                raise ValueError('unsupported PNG filter %d' % filter_type)

        pixels = []
        if bit_depth == 8:
            i = 0
            for _x in range(width):
                if color_type == 0:
                    g = recon[i]; i += 1
                    pixels.append((g, g, g, 255))
                elif color_type == 2:
                    r, g, b = recon[i:i + 3]; i += 3
                    pixels.append((r, g, b, 255))
                elif color_type == 3:
                    idx = recon[i]; i += 1
                    r, g, b = palette[idx]
                    a = transparency[idx] if idx < len(transparency) else 255
                    pixels.append((r, g, b, a))
                elif color_type == 4:
                    g, a = recon[i:i + 2]; i += 2
                    pixels.append((g, g, g, a))
                elif color_type == 6:
                    r, g, b, a = recon[i:i + 4]; i += 4
                    pixels.append((r, g, b, a))
        else:
            mask = (1 << bit_depth) - 1
            values = []
            for byte in recon:
                for shift in range(8 - bit_depth, -1, -bit_depth):
                    values.append((byte >> shift) & mask)
                    if len(values) == width:
                        break
                if len(values) == width:
                    break
            for v in values:
                if color_type == 3:
                    r, g, b = palette[v]
                    a = transparency[v] if v < len(transparency) else 255
                    pixels.append((r, g, b, a))
                else:
                    g = round(v * 255 / mask)
                    pixels.append((g, g, g, 255))

        rows.append(pixels)
        prev = recon

    return width, height, rows


def nearest_resample(rows, src_w, src_h, dst_w, dst_h):
    resized = []
    for y in range(dst_h):
        src_y = min(src_h - 1, int(y * src_h / dst_h))
        row = []
        for x in range(dst_w):
            src_x = min(src_w - 1, int(x * src_w / dst_w))
            row.append(rows[src_y][src_x])
        resized.append(row)
    return resized


def load_image_as_dots(image_path, threshold=128, invert=False, max_width=None, max_height=None):
    width, height, rows = read_png_rgba_pixels(image_path)

    if max_width is not None or max_height is not None:
        scale = 1.0
        if max_width is not None and width > max_width:
            scale = min(scale, max_width / width)
        if max_height is not None and height > max_height:
            scale = min(scale, max_height / height)
        if scale < 1.0:
            new_width = max(1, round(width * scale))
            new_height = max(1, round(height * scale))
            rows = nearest_resample(rows, width, height, new_width, new_height)
            width, height = new_width, new_height

    dots = []
    for y in range(height):
        row = []
        for x in range(width):
            r, g, b, a = rows[y][x]
            if a == 0:
                luminance = 255
            else:
                luminance = (299 * r + 587 * g + 114 * b) // 1000
            print_dot = luminance < threshold
            if invert:
                print_dot = not print_dot
            row.append(print_dot)
        dots.append(row)
    return dots

def print_image(args):
    scale = args['scale']
    if scale < 1:
        raise ValueError('--scale must be 1 or greater')

    dots = load_image_as_dots(args['image_path'], args['threshold'], args['invert'],
                              args['max_width'], args['max_height'])
    height = len(dots)
    width = len(dots[0]) if height else 0
    print('Image converted to %d x %d pixels; printing at scale %d microspace%s.' %
          (width, height, scale, '' if scale == 1 else 's'))

    if args['dry_run']:
        for row in dots:
            print(''.join('.' if pixel else ' ' for pixel in row))

    # Track the physical cursor location in microspaces, relative to the image's
    # top-left corner.  This avoids returning to x=0 after each row; instead we
    # jump directly from the end of one run to the start of the next run, often
    # combining the horizontal return and the downward movement in one command.
    current_x = 0
    current_y = 0

    for y, row in enumerate(dots):
        target_y = y * scale
        x = 0
        while x < width:
            if not row[x]:
                x += 1
                continue

            run_start = x
            while x < width and row[x]:
                x += 1
            run_len = x - run_start

            target_x = run_start * scale
            dx = target_x - current_x
            dy = target_y - current_y
            if dx != 0 or dy != 0:
                maybe_send_command({'command': 'movecursor', 'horizontal': dx, 'vertical': dy}, args['dry_run'])
                current_x = target_x
                current_y = target_y

            maybe_send_command({'command': 'characters', 'string_to_print': '.' * run_len, 'spacing': scale}, args['dry_run'])
            current_x += run_len * scale

    # maybe_send_command({'command': 'movecursor', 'horizontal': 0, 'vertical': 200}, args['dry_run'])


if __name__ == '__main__':
    args = getArgs()
    if args['command'] == 'image':
        print_image(args)
    else:
        maybe_send_command(args)
