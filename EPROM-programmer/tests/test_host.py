import contextlib
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("eprom", Path(__file__).parents[1] / "tools" / "eprom.py")
eprom = importlib.util.module_from_spec(spec)
spec.loader.exec_module(eprom)


class HostTests(unittest.TestCase):
    def test_crc_vector(self):
        self.assertEqual(eprom.crc16(b"123456789"), 0x29B1)

    def test_image_validation_and_padding(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / "image.bin"
            p.write_bytes(b"\x00\x80")
            with self.assertRaises(ValueError):
                eprom.prepare_image(p, 4)
            self.assertEqual(eprom.prepare_image(p, 4, True), b"\x00\x80\xff\xff")
            with self.assertRaises(ValueError):
                eprom.prepare_image(p, 1, True)
            p.write_bytes(b"")
            with self.assertRaises(ValueError):
                eprom.prepare_image(p, 4, True)

    def test_read_crc_and_count(self):
        p = eprom.Programmer.__new__(eprom.Programmer)
        data = b"\x00\x80\xff"
        p.command = lambda command: f"DATA {data.hex()} {eprom.crc16(data):04X}"
        self.assertEqual(p.read_block(0, 3), data)
        with self.assertRaises(RuntimeError):
            p.read_block(0, 4)
        p.command = lambda command: "DATA 0080FF 0000"
        with self.assertRaises(RuntimeError):
            p.read_block(0, 3)

    def test_invalid_image_cannot_erase(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "bad.bin"
            path.write_bytes(b"a")
            p = eprom.parser()
            args = p.parse_args(["--port", "fake", "--chip", "sst39sf040", "program", str(path), "--erase"])
            with patch.object(eprom, "Programmer") as cls:
                with self.assertRaises(ValueError):
                    eprom.run(args, p)
                cls.assert_not_called()

    def test_dump_never_overwrites(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "backup.bin"
            path.write_bytes(b"important")
            p = eprom.parser()
            args = p.parse_args(["--port", "fake", "--size", "4", "read", str(path)])
            with patch.object(eprom, "Programmer") as cls:
                with self.assertRaises(FileExistsError):
                    eprom.run(args, p)
                cls.assert_not_called()
            self.assertEqual(path.read_bytes(), b"important")

    def test_eeprom_erase_is_rejected(self):
        p = eprom.parser()
        args = p.parse_args(["--port", "fake", "--chip", "at28c256", "erase"])
        with contextlib.redirect_stderr(io.StringIO()), patch.object(eprom, "Programmer") as cls:
            with self.assertRaises(SystemExit):
                eprom.run(args, p)
            cls.assert_not_called()

    def test_eeprom_full_image_and_final_verify(self):
        events = []
        class Fake:
            def __init__(self, port):
                self.data = bytearray(b"\xff" * 32768)
            def select(self, chip, size):
                events.append((chip, size))
            def write_block(self, a, data):
                self.data[a:a+len(data)] = data
                events.append((a, len(data)))
            def verify(self, image):
                self.asserted = bytes(self.data) == image
                if not self.asserted:
                    raise RuntimeError("mismatch")
                events.append("verified")
            def close(self):
                events.append("closed")
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "image.bin"
            path.write_bytes(bytes(range(256)) * 128)
            p = eprom.parser()
            args = p.parse_args(["--port", "fake", "--chip", "at28c256", "program", str(path)])
            with contextlib.redirect_stderr(io.StringIO()), patch.object(eprom, "Programmer", Fake):
                eprom.run(args, p)
        self.assertEqual(events[0], ("at28c256", 32768))
        self.assertEqual(events[-2:], ["verified", "closed"])
        self.assertEqual(len(events), 259)

    def test_sd_source_check_precedes_erase(self):
        p = eprom.parser()
        args = p.parse_args(["--port", "fake", "--chip", "sst39sf040", "sd-program", "FLASH.BIN", "--erase"])
        with patch.object(eprom, "Programmer") as cls, contextlib.redirect_stderr(io.StringIO()):
            eprom.run(args, p)
            calls = [c.args[0] for c in cls.return_value.ok.call_args_list]
            self.assertEqual(calls, ["SDCHECK FLASH.BIN", "ERASE", "SDPROGRAM FLASH.BIN"])


if __name__ == "__main__":
    unittest.main()
