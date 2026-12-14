#!/usr/bin/env python3
"""Receive a memory dump from the Wheelwriter Interface board.

The board serves the dump module (module8088/dump.asm). When the typewriter
boots, the module copies the configured memory regions over the bus and the
board streams them here over USB serial. This tool saves each region as a
.bin file, checks it, and reports any option-module headers it finds.

    pip install pyserial
    python3 wwdump.py                       # default regions, auto-detect port
    python3 wwdump.py --regions 4000:1000   # just 40000-4FFFF
    python3 wwdump.py --replay session.log  # re-process a saved session

Then switch the typewriter on (or off and on). Regions are hex
SEGMENT:PARAGRAPHS pairs; a paragraph is 16 bytes, so 1000 paragraphs is
64 KB. The default dumps the whole 1 MB address space except our own
window: 0000:2000, 2000:6000, 8800:7800.

Output (in --out, default ./dump):
    mem_XXXXX-YYYYY.bin   one file per region (linear addresses)
    memory.bin            all regions in one 1 MB image (gaps are 0xFF)
    session.log           everything the board sent
"""
import argparse
import glob
import os
import sys
import time


def find_port(quiet_fail=False):
    ports = sorted(glob.glob("/dev/tty.usbmodem*") + glob.glob("/dev/ttyACM*"))
    if not ports:
        if quiet_fail:
            return None
        sys.exit("No USB serial port found. Is the board plugged in? Use --port.")
    if len(ports) > 1:
        print(f"Several ports found, using {ports[0]}: {', '.join(ports)}")
    return ports[0]


def ww30_checksum(img, paras):
    s = img[1] + img[2] + img[4] + img[8]
    p = 1
    while p <= paras - 1:
        s += img[p * 16]
        p <<= 1
    return s & 0xFF


class Session:
    def __init__(self, out_dir):
        self.out_dir = out_dir
        os.makedirs(out_dir, exist_ok=True)
        self.region = None          # [segment, paragraphs, bytearray]
        self.saved = []             # (linear start, bytes, ok)
        self.started = self.done = False
        self.flow_timeout = False
        self.problems = 0

    def line(self, s):
        if s.startswith("D "):
            if self.region is None:
                self.problem("data outside a region")
                return
            try:
                self.region[2] += bytes.fromhex(s[2:])
            except ValueError:
                self.problem(f"bad data line: {s!r}")
        elif s.startswith("#B"):
            self.started = True
            print(f"Dump started (boot-mode byte {s[3:]}).")
        elif s.startswith("#R"):
            seg, paras = (int(x, 16) for x in s.split()[1:3])
            self.region = [seg, paras, bytearray()]
            start = seg * 16
            print(f"  region {start:05X}-{start + paras * 16 - 1:05X} ...", end="", flush=True)
        elif s.startswith("#E"):
            self.end_region(s)
        elif s.startswith("#T"):
            self.flow_timeout = True
            print("\n  (the module stopped waiting for flow control; data may be lost)")
        elif s.startswith("#Z"):
            self.done = True
        elif s.startswith("#?"):
            self.problem(f"unexpected mailbox write {s[3:]}")
        elif s.startswith("log "):
            print(f"  [{s[4:]}]")
        elif s.startswith(("#ERR",)):
            print(s)

    def problem(self, msg):
        self.problems += 1
        print(f"\n  problem: {msg}")

    def end_region(self, s):
        if self.region is None:
            self.problem("region end without a start")
            return
        seg, paras, data = self.region
        sum_8088 = int(s.split()[1], 16)
        start, want = seg * 16, paras * 16
        ok = len(data) == want and (sum(data) & 0xFF) == sum_8088
        name = os.path.join(self.out_dir, f"mem_{start:05X}-{start + want - 1:05X}.bin")
        with open(name, "wb") as f:
            f.write(data)
        print(f" {len(data)} bytes, {'OK' if ok else 'MISMATCH'} -> {name}")
        if not ok:
            self.problems += 1
            print(f"    expected {want} bytes with sum {sum_8088:02X}; "
                  f"got {len(data)} bytes with sum {sum(data) & 0xFF:02X}")
        self.saved.append((start, bytes(data), ok))
        self.region = None

    def finish(self):
        image = bytearray(b"\xff" * 0x100000)
        for start, data, _ in self.saved:
            end = min(start + len(data), 0x100000)
            image[start:end] = data[:end - start]
        with open(os.path.join(self.out_dir, "memory.bin"), "wb") as f:
            f.write(image)
        print(f"\nWrote {os.path.join(self.out_dir, 'memory.bin')} (1 MB, gaps are FF).")
        self.report_modules(image)

    def report_modules(self, image):
        covered = set()
        for start, data, _ in self.saved:
            covered.update(range(start // 0x800, (start + len(data)) // 0x800))
        print("Option-module headers (55 AA) on 2 KB boundaries:")
        found = False
        for blk in sorted(covered):
            a = blk * 0x800
            if image[a:a + 2] != b"\x55\xaa":
                continue
            found = True
            paras = image[a + 4] | (image[a + 5] << 8)
            size = paras * 16
            line = (f"  {a:05X}: id {image[a + 2]:02X} flags {image[a + 3]:02X} "
                    f"length {size // 1024} KB")
            if a + size <= 0x100000 and paras >= 2:
                body = image[a:a + size]
                stored = body[size - 16 + 14]
                calc = ww30_checksum(body, paras)
                line += f", checksum {'OK' if calc == stored else 'BAD'}"
                line += f", part {body[size - 6:size - 2].hex()}"
            print(line)
        if not found:
            print("  none")


def open_serial(port, regions):
    import serial  # pyserial
    ser = serial.Serial(port, 115200, timeout=0.5)
    time.sleep(0.2)
    ser.reset_input_buffer()
    if regions:
        ser.write(f"regions {regions}\n".encode())
        t_end = time.time() + 3
        while time.time() < t_end:
            s = ser.readline().decode(errors="replace").strip()
            if s.startswith("#OK regions") or s.startswith("#ERR"):
                print(s)
                if s.startswith("#ERR"):
                    sys.exit(1)
                break
        else:
            sys.exit("The board did not answer the regions command.")
    return ser


class Status:
    """One live status line (the board's heartbeat), kept separate from the
    dump's own output. Anything else printed clears it first."""

    def __init__(self, verbose):
        self.verbose = verbose
        self.shown = False
        self.dumping = False        # no live line while region output is in progress

    def clear(self):
        if self.shown:
            sys.stdout.write("\r" + " " * 100 + "\r")
            self.shown = False

    def show(self, text):
        sys.stdout.write("\r" + text[:99].ljust(99))
        sys.stdout.flush()
        self.shown = True

    def say(self, text):
        # Keep the last heartbeat on screen as history rather than erasing it.
        if self.shown:
            sys.stdout.write("\n")
            self.shown = False
        print(text, flush=True)

    def board_line(self, s):
        if s.startswith("#B"):
            self.dumping = True
        elif s.startswith("#Z"):
            self.dumping = False
        if self.verbose:
            self.say(f"  < {s}")
        elif s.startswith("#H") and not self.dumping:
            self.show("  board: " + s[3:])
        elif s.startswith("#P"):
            self.say("  board: " + s[3:])


def read_lines_serial(port_arg, regions, log, verbose):
    """Yield the board's lines. Shows its heartbeat live, warns when it goes
    quiet, and reconnects when the port goes away or stays silent (the board
    reboots itself when the typewriter is switched off)."""
    import serial  # pyserial
    status = Status(verbose)
    port = port_arg or find_port()
    ser = open_serial(port, regions)
    print(f"Listening on {port}. Switch the typewriter on now (Ctrl-C to stop).")
    last_rx = time.time()
    warned = False
    while True:
        try:
            raw = ser.readline()
        except (serial.SerialException, OSError):
            raw, last_rx = b"", 0       # port vanished: reconnect now
        if raw:
            last_rx = time.time()
            warned = False
            s = raw.decode(errors="replace").strip()
            log.write(s + "\n")
            log.flush()
            status.board_line(s)
            if s.startswith(("#B", "#R", "#E", "#T", "#Z", "#?", "#ERR", "log ")):
                status.clear()
            yield s
            continue
        quiet = time.time() - last_rx
        if quiet > 3 and not warned:
            status.say(f"  no data from the board for {quiet:.0f} s (it sends a heartbeat every 2 s)")
            warned = True
        if quiet > 6:
            status.say("  reconnecting ...")
            try:
                ser.close()
            except Exception:
                pass
            while True:
                time.sleep(1)
                try:
                    port = port_arg or find_port(quiet_fail=True)
                    if port:
                        ser = open_serial(port, regions)
                        break
                except (serial.SerialException, OSError):
                    pass
            status.say(f"  reconnected on {port}")
            last_rx, warned = time.time(), False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: auto-detect)")
    ap.add_argument("--regions", help="hex SEG:PARAS list, e.g. 4000:1000,E000:2000")
    ap.add_argument("--out", default="dump", help="output directory (default ./dump)")
    ap.add_argument("--replay", help="process a saved session log instead of the board")
    ap.add_argument("--verbose", "-v", action="store_true",
                    help="print every line the board sends")
    args = ap.parse_args()

    sess = Session(args.out)
    if args.replay:
        lines = (l.rstrip("\n") for l in open(args.replay))
        log = open(os.devnull, "w")
    else:
        log = open(os.path.join(args.out, "session.log"), "w")
        lines = read_lines_serial(args.port, args.regions, log, args.verbose)

    try:
        for s in lines:
            sess.line(s)
            if sess.done:
                break
    except KeyboardInterrupt:
        print("\nStopped.")
    log.close()

    if not sess.started:
        print("No dump arrived. Check that the board serves the dump module "
              "(the status command shows dump=yes) and that the typewriter was switched on.")
        sys.exit(1)
    sess.finish()
    if sess.problems:
        print(f"\n{sess.problems} problem(s); see above.")
        sys.exit(1)
    print("\nAll regions arrived intact.")


if __name__ == "__main__":
    main()
