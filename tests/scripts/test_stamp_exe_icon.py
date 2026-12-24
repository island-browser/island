from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path
from typing import final

REPOSITORY = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPOSITORY / "scripts"))
try:
    import stamp_exe_icon
finally:
    sys.path.pop(0)

ICO = REPOSITORY / "src" / "main" / "windows" / "island.ico"


@final
class IconResourcesTests(unittest.TestCase):
    def test_the_group_names_every_image_of_the_icon(self) -> None:
        data = ICO.read_bytes()
        resources = stamp_exe_icon.icon_resources(data)
        count = struct.unpack_from("<H", data, 4)[0]
        self.assertEqual(len(resources.images), count)
        self.assertEqual(struct.unpack_from("<HHH", resources.group), (0, 1, count))
        self.assertEqual(len(resources.group), 6 + 14 * count)
        for index, image in enumerate(resources.images):
            size, number = struct.unpack_from("<IH", resources.group, 6 + 14 * index + 8)
            self.assertEqual((size, number), (len(image), index + 1))
            offset = struct.unpack_from("<I", data, 6 + 16 * index + 12)[0]
            self.assertEqual(image, data[offset : offset + size])

    def test_refuses_what_is_not_a_whole_icon(self) -> None:
        data = ICO.read_bytes()
        for broken in (b"", b"MZ" + data[2:], data[:20], data[:-1]):
            with self.assertRaises(ValueError):
                stamp_exe_icon.icon_resources(broken)

    def test_the_sandbox_build_stamps_the_copied_bootstrap(self) -> None:
        cmake = (REPOSITORY / "cmake" / "platform" / "windows.cmake").read_text(encoding="utf-8")
        copied = cmake.index('"${CEF_BINARY_DIR}/bootstrap.exe"')
        self.assertGreater(cmake.index("stamp_exe_icon.py"), copied)
        self.assertLess(cmake.index("stamp_exe_icon.py"), cmake.index("else()", copied))


if __name__ == "__main__":
    unittest.main()
