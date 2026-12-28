#!/usr/bin/env python3
"""Print an image on the Wheelwriter, one period per pixel.

The board must be serving module8088/rpc.bin (built with -DWW_ROM_IMAGE=rpc
-DWW_IRQ_PIN=26), the typewriter must have booted with it, and nothing else
(such as screen) may hold the serial port.

    pip install pillow pyserial
    python3 wwraster.py photo.jpg --preview out.png     # look first, no board needed
    python3 wwraster.py photo.jpg                       # then print it
    python3 wwraster.py logo.png --native               # one dot per pixel, as drawn
    python3 wwraster.py logo.png --native 2             # each pixel a 2 x 2 block of dots

The image is scaled to --width inches, turned to black and white with
Floyd-Steinberg dithering, and printed row by row, alternating direction.
Each dark pixel is a "." struck at an exact carrier position, so spacing comes
from the typewriter's microspacing, not from the character width:

  horizontal: 1/120 inch per unit (--dx, default 3 = 1/40 inch per pixel)
  vertical:   about 1/192 inch per unit (--dy, default 5 = about 1/38 inch)

The defaults make pixels square. Larger steps print faster and lighter.

Calls sent to the board (INT 6Bh, through the rpc module):
  AH=09 AL=2 CX=x       absolute carrier move to x
  AH=07 AL=4Bh          print "." (EBCDIC 4Bh); CL = escapement, DH=80h moves
                        right afterwards, 90h left; CH=1 = no advance
  AH=0A AL=80h DX=dy    paper feed one pixel row
"""
import argparse
import glob
import sys
import time

DOT = 0x4B          # "." in EBCDIC
WINDOW = 48         # calls in flight; the board queues up to 256


def find_port():
    ports = sorted(glob.glob("/dev/tty.usbmodem*") + glob.glob("/dev/ttyACM*"))
    if not ports:
        sys.exit("No USB serial port found. Is the board plugged in? Use --port.")
    return ports[0]


def flatten(img):
    """Any mode to 8-bit grey, with transparent areas treated as white paper."""
    from PIL import Image, ImageOps
    img = ImageOps.exif_transpose(img)
    if img.mode in ("RGBA", "LA", "PA") or (img.mode == "P" and "transparency" in img.info):
        rgba = img.convert("RGBA")
        paper = Image.new("RGBA", rgba.size, (255, 255, 255, 255))
        img = Image.alpha_composite(paper, rgba)
    return img.convert("L")


def load_bitmap(path, width_in, dx, dy, threshold, invert, no_dither, native=0):
    """Image -> rows of booleans (True = strike a dot).

    native=N: no resampling. Each image pixel becomes an N x N block of dots
    (N=1: one dot per pixel) and is made black or white by --threshold, never
    dithered, so a hand-made bitmap prints exactly as drawn.
    Otherwise the image is scaled to width_in inches and dithered."""
    from PIL import Image, ImageOps
    img = flatten(Image.open(path))
    if invert:
        img = ImageOps.invert(img)
    if native:
        cols, rows = img.width * native, img.height * native
        img = img.resize((cols, rows), Image.NEAREST)
        bw = img.point(lambda v: 255 if v >= threshold else 0, mode="1")
    else:
        cols = max(1, round(width_in * 120 / dx))
        # pixel aspect: a pixel is dx/120 in wide and dy/192 in tall
        rows = max(1, round(img.height / img.width * cols * (dx / 120) / (dy / 192)))
        img = img.resize((cols, rows), Image.LANCZOS)
        if no_dither:
            bw = img.point(lambda v: 255 if v >= threshold else 0, mode="1")
        else:
            bw = img.convert("1")          # Floyd-Steinberg
    px = bw.load()
    return [[px[x, y] == 0 for x in range(cols)] for y in range(rows)]


def plan(bitmap, dx, dy, left):
    """Turn the bitmap into a list of (AX, CX, DX) INT 6Bh calls."""
    calls = []
    pos = None                      # carrier position, unknown at the start
    blank = 0                       # pending paper feed, in units
    for y, row in enumerate(bitmap):
        xs = [left + i * dx for i, on in enumerate(row) if on]
        if xs:
            if blank:
                calls.append((0x0A80, 0, blank))
                blank = 0
            rtl = y % 2 == 1
            if rtl:
                xs.reverse()
            step = -dx if rtl else dx
            for k, x in enumerate(xs):
                if pos != x:
                    calls.append((0x0902, x, 0))
                    pos = x
                nxt = xs[k + 1] if k + 1 < len(xs) else None
                # escape toward the next dot when it is adjacent, otherwise strike in place
                if nxt == x + step and x + step >= 0:
                    calls.append((0x0700 | DOT, dx, 0x9000 if rtl else 0x8000))
                    pos = x + step
                else:
                    calls.append((0x0700 | DOT, 0x0100 | dx, 0x9000 if rtl else 0x8000))
        blank += dy
    if blank:
        calls.append((0x0A80, 0, blank))
    calls.append((0x0902, 0, 0))    # back to the margin
    return calls


def preview(bitmap, path, dx, dy, dot_in=0.014, ppi=400):
    """Draw what the page should look like: each dot at its true position
    (dx/120 in across, dy/192 in down) and roughly the size of a struck
    period (dot_in inches across), at ppi pixels per inch."""
    from PIL import Image, ImageDraw
    cw, ch = dx / 120 * ppi, dy / 192 * ppi
    rows, cols = len(bitmap), len(bitmap[0])
    margin = round(max(cw, ch))
    img = Image.new("L", (round(cols * cw) + 2 * margin, round(rows * ch) + 2 * margin), 255)
    d = ImageDraw.Draw(img)
    r = dot_in * ppi / 2
    for y, row in enumerate(bitmap):
        cy = margin + y * ch
        for x, on in enumerate(row):
            if on:
                cx = margin + x * cw
                d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=0)
    img.save(path, dpi=(ppi, ppi))


def send(calls, port, verbose):
    import serial
    ser = serial.Serial(port, 115200, timeout=0.2)
    time.sleep(0.2)
    ser.reset_input_buffer()
    sent = done = 0
    total = len(calls)
    start = last = time.time()
    while done < total:
        while sent < total and sent - done < WINDOW:
            ax, cx, dx = calls[sent]
            ser.write(f"call 6b {ax:x} 0 {cx:x} {dx:x}\n".encode())
            sent += 1
        s = ser.readline().decode(errors="replace").strip()
        if not s:
            if time.time() - last > 30:
                sys.exit(f"\nno reply from the board for 30 s ({done}/{total} calls done)")
            continue
        last = time.time()
        if verbose:
            print("  <", s)
        if s.startswith("#ERR"):
            sys.exit(f"\nboard error: {s}")
        if s.startswith("#C"):
            if "timeout" in s:
                sys.exit(f"\ntypewriter did not answer: {s}")
            done += 1
            if done % 25 == 0 or done == total:
                el = time.time() - start
                eta = el / done * (total - done)
                print(f"\r{done}/{total} calls, {el/60:.1f} min elapsed, "
                      f"about {eta/60:.1f} min left   ", end="", flush=True)
    print()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image")
    ap.add_argument("--width", type=float, default=6.0, help="printed width in inches (default 6)")
    ap.add_argument("--dx", type=int, default=3, help="horizontal pixel step, 1/120 in units (default 3)")
    ap.add_argument("--dy", type=int, default=5, help="vertical pixel step, about 1/192 in units (default 5)")
    ap.add_argument("--left", type=int, default=0, help="left offset in 1/120 in units (default 0)")
    ap.add_argument("--native", nargs="?", const=1, type=int, default=0, metavar="N",
                    help="no resampling: one dot per image pixel (or N x N dots with --native N); "
                         "pixels are thresholded, not dithered; --width is ignored")
    ap.add_argument("--invert", action="store_true", help="swap light and dark")
    ap.add_argument("--no-dither", action="store_true", help="plain threshold instead of dithering")
    ap.add_argument("--threshold", type=int, default=128, help="threshold for --no-dither (0-255)")
    ap.add_argument("--preview", metavar="PNG", help="write a preview image and stop")
    ap.add_argument("--port", help="serial port (default: auto-detect)")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()

    bitmap = load_bitmap(args.image, args.width, args.dx, args.dy,
                         args.threshold, args.invert, args.no_dither, args.native)
    dots = sum(map(sum, bitmap))
    calls = plan(bitmap, args.dx, args.dy, args.left)
    print(f"{len(bitmap[0])} x {len(bitmap)} pixels, {dots} dots, {len(calls)} calls, "
          f"{len(bitmap[0]) * args.dx / 120:.2f} x {len(bitmap) * args.dy / 192:.2f} in")
    if args.preview:
        preview(bitmap, args.preview, args.dx, args.dy)
        print(f"preview written to {args.preview}")
        return
    send(calls, args.port or find_port(), args.verbose)


if __name__ == "__main__":
    main()
