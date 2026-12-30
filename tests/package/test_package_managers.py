"""scripts/package_managers.py: the files package managers get from a release."""

from __future__ import annotations

import gzip
import hashlib
import importlib.util
import io
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from typing import final

REPOSITORY = Path(__file__).resolve().parents[2]
_SPEC = importlib.util.spec_from_file_location(
    "island_package_managers", REPOSITORY / "scripts" / "package_managers.py")
assert _SPEC is not None and _SPEC.loader is not None
managers = importlib.util.module_from_spec(_SPEC)
sys.modules[_SPEC.name] = managers
_SPEC.loader.exec_module(managers)

SUFFIXES = ("macosarm64.dmg", "macosx64.dmg", "windows64-setup.exe", "windowsarm64-setup.exe",
            "linux64.deb", "linuxarm64.deb")
SUMS = {f"island_browser-1.2.3-{suffix}": hashlib.sha256(suffix.encode()).hexdigest()
        for suffix in SUFFIXES}


def _deb(path: Path, control: str) -> None:
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w:xz") as tar:
        info = tarfile.TarInfo("./control")
        info.size = len(control.encode())
        tar.addfile(info, io.BytesIO(control.encode()))
    with path.open("wb") as handle:
        handle.write(b"!<arch>\n")
        for name, data in (("debian-binary", b"2.0\n"), ("control.tar.xz", buffer.getvalue())):
            handle.write(f"{name:<16}{0:<12}{0:<6}{0:<6}{100644:<8}{len(data):<10}`\n".encode())
            handle.write(data + b"\n" * (len(data) % 2))


@final
class PackageManagerTests(unittest.TestCase):
    def test_cask_takes_each_architecture_and_warns_about_gatekeeper(self) -> None:
        cask = managers.cask("1.2.3", SUMS)
        self.assertIn(f'sha256 arm:   "{SUMS["island_browser-1.2.3-macosarm64.dmg"]}"', cask)
        self.assertIn(f'intel: "{SUMS["island_browser-1.2.3-macosx64.dmg"]}"', cask)
        self.assertIn("not notarized", cask)
        self.assertIn("Open Anyway", cask)
        # The cask must not switch Gatekeeper's check off.
        self.assertNotIn("quarantine", cask)

    def test_winget_names_both_installers(self) -> None:
        files = managers.winget("1.2.3", SUMS)
        self.assertEqual(len(files), 3)
        installer = files["IslandBrowser.Island.installer.yaml"]
        for target in ("windows64", "windowsarm64"):
            name = f"island_browser-1.2.3-{target}-setup.exe"
            self.assertIn(f"/releases/download/v1.2.3/{name}", installer)
            self.assertIn(SUMS[name].upper(), installer)
        script = (REPOSITORY / "src" / "main" / "windows" / "island_browser.iss").read_text("utf-8")
        app_id = managers.WINDOWS_PRODUCT_CODE.removesuffix("_is1")
        self.assertIn(f"AppId={{{app_id}", script)

    def test_aur_checksums_match_the_release(self) -> None:
        files = managers.aur("1.2.3", SUMS)
        for target in ("linux64", "linuxarm64"):
            digest = SUMS[f"island_browser-1.2.3-{target}.deb"]
            self.assertIn(digest, files["PKGBUILD"])
            self.assertIn(digest, files[".SRCINFO"])

    def test_a_missing_file_or_a_prerelease_is_refused(self) -> None:
        with self.assertRaises(managers.PackagingError):
            managers.cask("1.2.4", SUMS)
        with self.assertRaises(managers.PackagingError):
            managers._require_release_version("1.2.3-nightly.4")

    def test_the_rpm_ships_the_setuid_sandbox_and_the_desktop_entry(self) -> None:
        spec = managers.rpm_spec("1.2.3", "linuxarm64", Path("/tmp/a.tar.gz"))
        self.assertIn("ExclusiveArch: aarch64", spec)
        self.assertIn("%attr(4755,root,root) /opt/island-browser/chrome-sandbox", spec)
        self.assertIn("/usr/share/applications/island-browser.desktop", spec)

    def test_apt_index_lists_each_package_with_its_checksum(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for arch in ("amd64", "arm64"):
                _deb(root / f"island_{arch}.deb",
                     f"Package: island-browser\nVersion: 1.2.3\nArchitecture: {arch}\n")
            managers.apt_index(root, timestamp=0)
            packages = (root / "Packages").read_bytes()
            self.assertEqual(gzip.decompress((root / "Packages.gz").read_bytes()), packages)
            digest = hashlib.sha256((root / "island_arm64.deb").read_bytes()).hexdigest()
            self.assertIn(f"Filename: ./island_arm64.deb\n".encode(), packages)
            self.assertIn(f"SHA256: {digest}".encode(), packages)
            release = (root / "Release").read_text("utf-8")
            self.assertIn(f"{hashlib.sha256(packages).hexdigest()} {len(packages)} Packages", release)


if __name__ == "__main__":
    unittest.main()
