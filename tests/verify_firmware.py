"""Validate the built firmware and binary ESP-IDF partition table without hardware."""
import json
from pathlib import Path
import struct
import unittest


class Firmware(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = Path("build")
        cls.info = json.loads((cls.build / "project_description.json").read_text())
        data = (cls.build / "partition_table/partition-table.bin").read_bytes()
        cls.parts = {}
        for pos in range(0, len(data), 32):
            magic, kind, subtype, offset, size, name, flags = struct.unpack_from(
                "<HBBII16sI", data, pos)
            if magic in (0xFFFF, 0xEBEB):
                break
            if magic != 0x50AA:
                raise ValueError("Invalid partition entry")
            label = name.rstrip(b"\0").decode("ascii")
            if label in cls.parts:
                raise ValueError("Duplicate partition")
            cls.parts[label] = offset, size, kind

    def test_partition_boundaries(self):
        self.assertTrue({"nvs", "factory", "zb_storage", "zb_fct"} <= self.parts.keys())
        end = 0
        for offset, size, kind in sorted(self.parts.values()):
            self.assertGreaterEqual(offset, end)
            self.assertGreater(size, 0)
            self.assertEqual(offset % (65536 if kind == 0 else 4096), 0)
            end = offset + size

    def test_target_and_image_fit(self):
        self.assertEqual(self.info["target"], "esp32h2")
        app = self.build / self.info["app_bin"]
        offset, size, kind = self.parts["factory"]
        self.assertEqual(kind, 0)
        self.assertGreater(app.stat().st_size, 24)
        self.assertLessEqual(app.stat().st_size, size)
        self.assertEqual(app.read_bytes()[0], 0xE9)
        flash = json.loads((self.build / "flasher_args.json").read_text())
        self.assertEqual(int(flash["app"]["offset"], 0), offset)


if __name__ == "__main__":
    unittest.main(verbosity=2)
