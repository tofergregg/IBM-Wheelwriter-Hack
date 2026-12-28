#!/usr/bin/env python3
"""Talk to the Wheelwriter board: a line terminal that survives board reboots.

    pip install pyserial
    python3 wwterm.py                 # everything
    python3 wwterm.py -q              # hide the #H / #X heartbeat lines
    python3 wwterm.py --log ww.log    # also save everything to a file

Type a command (halfduplex on, println Hello, call 6b 0b80 0 0 0, ...) and
press Return; it goes to the board as one line. Board output is shown as it
arrives. When the board reboots (it does whenever the typewriter is switched
off), the port disappears; wwterm waits and reconnects by itself, which
screen cannot. Ctrl-C or Ctrl-D quits.

Only one program should have the port open at a time: if screen or a cat
loop is also reading it, each line of output goes to only one of them.
"""
import argparse
import glob
import sys
import threading
import time


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))
    return ports[0] if ports else None


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: auto-detect)")
    ap.add_argument("-q", "--quiet", action="store_true", help="hide #H and #X heartbeat lines")
    ap.add_argument("--log", help="append all board output to this file")
    args = ap.parse_args()

    import serial
    log = open(args.log, "a", buffering=1) if args.log else None
    state = {"ser": None}
    lock = threading.Lock()

    def reader():
        announced = False
        while True:
            port = args.port or find_port()
            if not port:
                if not announced:
                    print("-- waiting for the board --", flush=True)
                    announced = True
                time.sleep(0.5)
                continue
            try:
                ser = serial.Serial(port, 115200, timeout=0.2)
            except (serial.SerialException, OSError):
                time.sleep(0.5)
                continue
            print(f"-- connected: {port} --", flush=True)
            announced = False
            with lock:
                state["ser"] = ser
            buf = b""
            try:
                while True:
                    buf += ser.read(256)
                    while b"\n" in buf:
                        raw, buf = buf.split(b"\n", 1)
                        line = raw.decode(errors="replace").rstrip("\r")
                        if log:
                            log.write(line + "\n")
                        if args.quiet and line.startswith(("#H", "#X")):
                            continue
                        print(line, flush=True)
            except (serial.SerialException, OSError):
                print("-- board disconnected (rebooting?) --", flush=True)
            finally:
                with lock:
                    state["ser"] = None
                try:
                    ser.close()
                except Exception:
                    pass
                time.sleep(0.5)

    threading.Thread(target=reader, daemon=True).start()
    try:
        for line in sys.stdin:
            with lock:
                ser = state["ser"]
            if ser is None:
                print("-- not connected; command not sent --", flush=True)
                continue
            try:
                ser.write(line.rstrip("\r\n").encode("ascii", errors="replace") + b"\n")
            except (serial.SerialException, OSError):
                print("-- send failed; board disconnected --", flush=True)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
