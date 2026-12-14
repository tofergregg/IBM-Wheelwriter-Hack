#!/usr/bin/env python3
"""Print a text file on the Wheelwriter through the rpc module.

The board must be serving module8088/rpc.bin (build with -DWW_ROM_IMAGE=rpc
-DWW_IRQ_PIN=26) and the typewriter must have booted with it.

    pip install pyserial
    python3 wwprint.py letter.txt          # or: echo hello | python3 wwprint.py -

Each line goes to the board as "println <text>"; the script waits for the
board's "#C" reply to every call before sending the next line, so the board's
256-call queue never overflows. Lines longer than MAX_LINE characters are
split (the board reads commands of up to 159 characters). Characters with no
EBCDIC equivalent are dropped by the board.
"""
import argparse
import glob
import sys
import time

MAX_LINE = 140


def find_port():
    ports = sorted(glob.glob("/dev/tty.usbmodem*") + glob.glob("/dev/ttyACM*"))
    if not ports:
        sys.exit("No USB serial port found. Is the board plugged in? Use --port.")
    return ports[0]


def wait_for(ser, predicate, timeout, verbose):
    end = time.time() + timeout
    while time.time() < end:
        s = ser.readline().decode(errors="replace").strip()
        if not s:
            continue
        if verbose:
            print("  <", s)
        if predicate(s):
            return s
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file", help="text file to print, or - for standard input")
    ap.add_argument("--port", help="serial port (default: auto-detect)")
    ap.add_argument("--lf", type=int, help="line feed in vertical units (board default 32)")
    ap.add_argument("--bidi", action="store_true", help="print alternate lines right to left")
    ap.add_argument("-v", "--verbose", action="store_true", help="show the board's replies")
    args = ap.parse_args()

    import serial  # pyserial
    text = sys.stdin.read() if args.file == "-" else open(args.file, encoding="utf-8").read()
    lines = []
    for raw in text.expandtabs(8).splitlines():
        raw = raw.rstrip()
        while len(raw) > MAX_LINE:
            lines.append(raw[:MAX_LINE])
            raw = raw[MAX_LINE:]
        lines.append(raw)

    ser = serial.Serial(args.port or find_port(), 115200, timeout=0.5)
    time.sleep(0.2)
    ser.reset_input_buffer()

    if args.lf:
        ser.write(f"lf {args.lf}\n".encode())
        if not wait_for(ser, lambda s: s.startswith("#OK lf"), 5, args.verbose):
            sys.exit("the board did not accept the lf command (old firmware?)")

    ser.write(f"bidi {'on' if args.bidi else 'off'}\n".encode())
    if not wait_for(ser, lambda s: s.startswith("#OK bidi"), 5, args.verbose):
        sys.exit("the board did not accept the bidi command (old firmware?)")

    for i, line in enumerate(lines, 1):
        ser.write(f"println {line}\n".encode("ascii", errors="replace"))
        ok = wait_for(ser, lambda s: s.startswith(("#OK println", "#ERR")), 5, args.verbose)
        if not ok or ok.startswith("#ERR"):
            sys.exit(f"line {i}: the board did not accept it ({ok or 'no answer'})")
        calls = int(ok.split()[3])
        for _ in range(calls):
            r = wait_for(ser, lambda s: s.startswith("#C"), 30, args.verbose)
            if r is None or "timeout" in r:
                sys.exit(f"line {i}: no reply from the typewriter ({r or 'nothing'})")
        print(f"{i}/{len(lines)}: {line}")


if __name__ == "__main__":
    main()
