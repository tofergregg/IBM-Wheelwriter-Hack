#!/usr/bin/env python3
"""USB companion for MegaEPROM. Raw .bin images; pip install pyserial."""
import argparse
import binascii
from pathlib import Path
import re
import sys
import time

BLOCK = 128
SIZES = {"sst39sf040": 524288, "at28c256": 32768}


def crc16(data):
    return binascii.crc_hqx(data, 0xFFFF)


def prepare_image(path, size, pad=False):
    data = Path(path).read_bytes()
    if not data or len(data) > size:
        raise ValueError(f"Image must contain 1..{size} bytes; got {len(data)}")
    if len(data) != size:
        if not pad:
            raise ValueError(f"Expected {size} bytes; got {len(data)}. Use --pad to append FF bytes.")
        data += b"\xff" * (size - len(data))
    return data


class Programmer:
    def __init__(self, port):
        import serial
        self.serial = serial.Serial(port, 115200, timeout=1, write_timeout=5)
        time.sleep(2)  # USB opening usually resets the Mega
        self.serial.reset_input_buffer()
        if self.command("PING", timeout=5) != "MEGAEPROM 1":
            raise RuntimeError("Unexpected programmer firmware")

    def close(self):
        self.serial.close()

    def command(self, text, timeout=120):
        self.serial.write((text + "\n").encode("ascii"))
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            line = self.serial.readline()
            if not line:
                continue
            if not line.endswith(b"\n"):
                raise RuntimeError("Incomplete serial response; reconnect before continuing")
            reply = line.decode("ascii").strip()
            if reply.startswith("ERR "):
                raise RuntimeError(reply)
            return reply
        raise TimeoutError(f"Timed out waiting for {text.split()[0]}; device may still be busy")

    def ok(self, command, timeout=120):
        reply = self.command(command, timeout)
        if reply != "OK":
            raise RuntimeError(f"Unexpected response: {reply!r}")

    def select(self, chip, size):
        self.ok(f"CHIP READ {size}" if chip == "read" else f"CHIP {chip.upper()}")

    def read_block(self, address, count):
        reply = self.command(f"READ {address} {count}")
        parts = reply.split()
        if len(parts) != 3 or parts[0] != "DATA":
            raise RuntimeError(f"Invalid read reply: {reply!r}")
        try:
            data = bytes.fromhex(parts[1])
            crc = int(parts[2], 16)
        except ValueError as exc:
            raise RuntimeError("Invalid data encoding") from exc
        if len(data) != count or len(parts[2]) != 4 or crc16(data) != crc:
            raise RuntimeError(f"Read length/CRC error at 0x{address:05X}")
        return data

    def write_block(self, address, data):
        if not 0 < len(data) <= BLOCK:
            raise ValueError("Invalid write block size")
        self.ok(f"WRITE {address} {data.hex()} {crc16(data):04X}")

    def verify(self, image):
        for a in range(0, len(image), BLOCK):
            expected = image[a:a + BLOCK]
            actual = self.read_block(a, len(expected))
            if actual != expected:
                i = next(i for i, (x, y) in enumerate(zip(actual, expected)) if x != y)
                raise RuntimeError(f"Verify mismatch at 0x{a+i:05X}: expected {expected[i]:02X}, read {actual[i]:02X}")
            progress("Verify", a + len(expected), len(image))
        print(file=sys.stderr)


def progress(label, done, total):
    # One update per ~8 KiB, plus completion.
    if done % 8192 == 0 or done == total:
        print(f"\r{label}: {done}/{total} bytes", end="", file=sys.stderr, flush=True)


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--port", help="USB serial port; omitted only with --list-ports")
    p.add_argument("--list-ports", action="store_true")
    p.add_argument("--chip", choices=["read", *SIZES], default="read")
    p.add_argument("--size", type=lambda x: int(x, 0), help="READ mode capacity in bytes, e.g. 32768 or 0x8000")
    sub = p.add_subparsers(dest="action")
    for name in ("read", "verify", "program"):
        s = sub.add_parser(name)
        s.add_argument("file", type=Path)
        if name != "read":
            s.add_argument("--pad", action="store_true", help="Append FF to full chip capacity")
        if name == "program":
            s.add_argument("--erase", action="store_true", help="Erase entire SST flash before writing")
    sub.add_parser("id")
    sub.add_parser("blank")
    sub.add_parser("erase", help="Erase entire SST39SF040")
    s = sub.add_parser("sd-save", help="Save memory to a new SD file")
    s.add_argument("name")
    s = sub.add_parser("sd-program", help="Program full-size SD file")
    s.add_argument("name")
    s.add_argument("--erase", action="store_true")
    return p


def run(args, p):
    if args.list_ports:
        from serial.tools import list_ports
        for port in list_ports.comports():
            print(f"{port.device}\t{port.description}")
        return
    if not args.port or not args.action:
        p.error("--port and a command are required")
    size = SIZES.get(args.chip, args.size)
    if size is None or not 0 < size <= 1048576:
        p.error("--chip read requires --size between 1 and 1048576 bytes")
    if args.chip != "read" and args.size is not None and args.size != size:
        p.error("--size disagrees with selected chip")
    if args.action in ("program", "sd-program", "erase", "id") and args.chip == "read":
        p.error("Choose --chip sst39sf040 or --chip at28c256 for writing")
    if (args.action in ("erase", "id") or getattr(args, "erase", False)) and args.chip != "sst39sf040":
        p.error("Erase/ID is supported only for SST39SF040; EEPROM overwrites directly")
    if args.action in ("sd-save", "sd-program") and not re.fullmatch(r"[A-Za-z0-9_]{1,8}(?:\.[A-Za-z0-9_]{1,3})?", args.name):
        p.error("SD filename must be a root-directory 8.3 name, e.g. FLASH.BIN")
    image = None
    if args.action in ("program", "verify"):
        image = prepare_image(args.file, size, args.pad)  # validate before any erase
    # Open destination exclusively before contacting hardware: never overwrite a dump.
    output = args.file.open("xb") if args.action == "read" else None
    programmer = None
    try:
        programmer = Programmer(args.port)
        programmer.select(args.chip, size)
        if args.action == "read":
            for a in range(0, size, BLOCK):
                data = programmer.read_block(a, min(BLOCK, size-a))
                output.write(data)
                progress("Read", a+len(data), size)
            output.flush()
            print(file=sys.stderr)
        elif args.action == "verify":
            programmer.verify(image)
        elif args.action == "program":
            if args.erase:
                print("Erasing entire SST flash...", file=sys.stderr)
                programmer.ok("ERASE")
            if args.chip == "sst39sf040":
                programmer.ok("BLANK")  # require erased flash before a full-image operation
            for a in range(0, size, BLOCK):
                data = image[a:a+BLOCK]
                programmer.write_block(a, data)
                progress("Program", a+len(data), size)
            print(file=sys.stderr)
            programmer.verify(image)
        elif args.action == "id":
            reply = programmer.command("ID")
            if reply != "ID BF B7":
                raise RuntimeError(f"Expected SST39SF040 ID BF B7, received {reply}")
            print(reply)
        elif args.action in ("erase", "blank"):
            programmer.ok(args.action.upper())
        elif args.action == "sd-save":
            programmer.ok(f"SDDUMP {args.name}", timeout=600)
        elif args.action == "sd-program":
            # Validate/open the source on the Mega BEFORE erasing anything.
            if args.erase:
                programmer.ok(f"SDCHECK {args.name}")
                programmer.ok("ERASE")
            programmer.ok(f"SDPROGRAM {args.name}", timeout=600)
        print("Done.", file=sys.stderr)
    finally:
        if programmer:
            programmer.close()
        if output:
            output.close()


def main():
    p = parser()
    try:
        run(p.parse_args(), p)
    except (OSError, ValueError, RuntimeError, TimeoutError) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        print("A failed operation may leave a partial dump or partially programmed chip.", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\nInterrupted. Allow any active write to finish before removing power.", file=sys.stderr)
        return 130
    except ImportError as exc:
        print(f"Missing dependency: {exc}. Install requirements.txt in your Python environment.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
