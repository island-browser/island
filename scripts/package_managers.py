#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Writes what the package managers need from a published release. Stdlib only.

    python3 scripts/package_managers.py cask   --version 1.2.3 --sums SHA256SUMS.txt --out DIR
    python3 scripts/package_managers.py winget --version 1.2.3 --sums SHA256SUMS.txt --out DIR
    python3 scripts/package_managers.py aur    --version 1.2.3 --sums SHA256SUMS.txt --out DIR
    python3 scripts/package_managers.py rpm    --version 1.2.3 --target linux64 --archive X.tar.gz --out DIR
    python3 scripts/package_managers.py apt-index --packages DIR

`rpm` needs `rpmbuild`; the others run anywhere. `apt-index` turns a directory of `.deb` files
into a flat apt repository (`Packages`, `Packages.gz`, `Release`). Signing is left to the caller.
See docs/packaging.md.
"""

from __future__ import annotations

import argparse
import email.utils
import gzip
import hashlib
import io
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path
from typing import Final

REPOSITORY: Final = Path(__file__).resolve().parents[1]
LINUX: Final = REPOSITORY / "src" / "main" / "linux"
NAME: Final = "island-browser"
REPO_URL: Final = "https://github.com/island-browser/island"
HOMEPAGE: Final = "https://island.impelix.space/"
DESCRIPTION: Final = "Web browser with spaces, split view and a built-in agent"
WINGET_ID: Final = "IslandBrowser.Island"
# The AppId in src/main/windows/island_browser.iss, as Inno Setup names the uninstall key.
WINDOWS_PRODUCT_CODE: Final = "{931346E1-D512-4B8B-A48E-812B33C4D63F}_is1"
WINGET_SCHEMA: Final = "1.10.0"
ICON_SIZES: Final = (16, 32, 48, 64, 128, 256, 512)
RPM_ARCH: Final = {"linux64": "x86_64", "linuxarm64": "aarch64"}
# Required by soname, not by package name, so that one .rpm installs on Fedora, RHEL and openSUSE.
RPM_SONAMES: Final = (
    "libasound.so.2", "libatk-1.0.so.0", "libatk-bridge-2.0.so.0", "libatspi.so.0",
    "libcairo.so.2", "libcups.so.2", "libdbus-1.so.3", "libdrm.so.2", "libexpat.so.1",
    "libfontconfig.so.1", "libgbm.so.1", "libglib-2.0.so.0", "libgtk-3.so.0", "libnspr4.so",
    "libnss3.so", "libpango-1.0.so.0", "libsqlite3.so.0", "libX11.so.6", "libxcb.so.1",
    "libXcomposite.so.1", "libXdamage.so.1", "libXext.so.6", "libXfixes.so.3",
    "libxkbcommon.so.0", "libXrandr.so.2",
)
ARCH_DEPENDS: Final = (
    "alsa-lib", "at-spi2-core", "cairo", "dbus", "expat", "fontconfig", "glib2", "gtk3",
    "libcups", "libdrm", "libx11", "libxcb", "libxcomposite", "libxdamage", "libxext",
    "libxfixes", "libxkbcommon", "libxrandr", "mesa", "nspr", "nss", "pango", "sqlite",
)


class PackagingError(Exception):
    pass


def read_sums(path: Path) -> dict[str, str]:
    sums: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip():
            digest, name = line.split(maxsplit=1)
            sums[name.lstrip("*")] = digest
    return sums


def _asset(sums: dict[str, str], version: str, suffix: str) -> tuple[str, str]:
    """(download URL, sha256) of one release file."""
    name = f"island_browser-{version}-{suffix}"
    if name not in sums:
        raise PackagingError(f"SHA256SUMS.txt has no line for {name}")
    return f"{REPO_URL}/releases/download/v{version}/{name}", sums[name]


def _require_release_version(version: str) -> None:
    parts = version.split(".")
    if len(parts) != 3 or not all(part.isdigit() for part in parts):
        raise PackagingError(f"package managers get releases only (X.Y.Z), got {version!r}")


def cask(version: str, sums: dict[str, str]) -> str:
    _, arm = _asset(sums, version, "macosarm64.dmg")
    _, intel = _asset(sums, version, "macosx64.dmg")
    return f'''cask "{NAME}" do
  arch arm: "macosarm64", intel: "macosx64"

  version "{version}"
  sha256 arm:   "{arm}",
         intel: "{intel}"

  url "{REPO_URL}/releases/download/v#{{version}}/island_browser-#{{version}}-#{{arch}}.dmg",
      verified: "github.com/island-browser/island/"
  name "Island"
  desc "{DESCRIPTION}"
  homepage "{HOMEPAGE}"

  auto_updates true
  depends_on macos: :monterey

  app "Island.app"

  caveats <<~EOS
    Island is not signed with an Apple Developer ID and is not notarized, so Apple
    has not checked it. macOS blocks the first launch. To allow it, open Island once,
    then choose System Settings > Privacy & Security > Open Anyway.
  EOS
end
'''


def winget(version: str, sums: dict[str, str]) -> dict[str, str]:
    """The three manifest files of one version, by file name."""
    installers = []
    for architecture, target in (("x64", "windows64"), ("arm64", "windowsarm64")):
        url, digest = _asset(sums, version, f"{target}-setup.exe")
        installers.append(f"- Architecture: {architecture}\n  InstallerUrl: {url}\n"
                          f"  InstallerSha256: {digest.upper()}\n")
    head = f"PackageIdentifier: {WINGET_ID}\nPackageVersion: {version}\n"

    def manifest(kind: str, body: str) -> str:
        schema = f"https://aka.ms/winget-manifest.{kind}.{WINGET_SCHEMA}.schema.json"
        return (f"# yaml-language-server: $schema={schema}\n\n{head}{body}"
                f"ManifestType: {kind}\nManifestVersion: {WINGET_SCHEMA}\n")

    return {
        f"{WINGET_ID}.yaml": manifest("version", "DefaultLocale: en-US\n"),
        f"{WINGET_ID}.installer.yaml": manifest("installer", (
            "InstallerType: inno\nScope: user\nUpgradeBehavior: install\n"
            f"ProductCode: '{WINDOWS_PRODUCT_CODE}'\nInstallers:\n" + "".join(installers))),
        f"{WINGET_ID}.locale.en-US.yaml": manifest("defaultLocale", (
            "PackageLocale: en-US\nPublisher: Island\n"
            f"PublisherUrl: {HOMEPAGE}\nPackageName: Island\nPackageUrl: {HOMEPAGE}\n"
            f"License: MIT\nLicenseUrl: {REPO_URL}/blob/v{version}/LICENSE\n"
            f"ShortDescription: {DESCRIPTION}\nMoniker: {NAME}\nTags:\n- browser\n"
            f"ReleaseNotesUrl: {REPO_URL}/releases/tag/v{version}\n")),
    }


def aur(version: str, sums: dict[str, str]) -> dict[str, str]:
    """PKGBUILD and .SRCINFO. The .deb already holds the file layout Arch needs."""
    sources = {arch: _asset(sums, version, f"{target}.deb")
               for arch, target in (("x86_64", "linux64"), ("aarch64", "linuxarm64"))}
    depends = " ".join(f"'{name}'" for name in ARCH_DEPENDS)
    per_arch = "".join(f'source_{arch}=("{url}")\nsha256sums_{arch}=(\'{digest}\')\n'
                       for arch, (url, digest) in sources.items())
    pkgbuild = f"""pkgname={NAME}-bin
pkgver={version}
pkgrel=1
pkgdesc='{DESCRIPTION}'
arch=('x86_64' 'aarch64')
url='{HOMEPAGE}'
license=('MIT')
depends=({depends})
provides=('{NAME}')
conflicts=('{NAME}')
options=('!strip')
{per_arch}
package() {{
    bsdtar -xf "$srcdir/data.tar.xz" -C "$pkgdir"
}}
"""
    info = [f"pkgbase = {NAME}-bin", f"\tpkgdesc = {DESCRIPTION}", f"\tpkgver = {version}",
            "\tpkgrel = 1", f"\turl = {HOMEPAGE}", "\tarch = x86_64", "\tarch = aarch64",
            "\tlicense = MIT"]
    info += [f"\tdepends = {name}" for name in ARCH_DEPENDS]
    info += [f"\tprovides = {NAME}", f"\tconflicts = {NAME}", "\toptions = !strip"]
    for arch, (url, digest) in sources.items():
        info += [f"\tsource_{arch} = {url}", f"\tsha256sums_{arch} = {digest}"]
    info += ["", f"pkgname = {NAME}-bin", ""]
    return {"PKGBUILD": pkgbuild, ".SRCINFO": "\n".join(info)}


# --- rpm ---------------------------------------------------------------------------------------

def rpm_spec(version: str, target: str, archive: Path) -> str:
    requires = "".join(f"Requires: {soname}()(64bit)\n" for soname in RPM_SONAMES)
    # What the build runner (ubuntu-24.04) links against, so that an older system refuses to
    # install instead of installing a browser that does not start.
    requires += ("Requires: libc.so.6(GLIBC_2.38)(64bit)\n"
                 "Requires: libstdc++.so.6(GLIBCXX_3.4.31)(64bit)\n")
    icons = "".join(
        f"install -Dm644 {LINUX}/icons/{NAME}-{size}.png "
        f"%{{buildroot}}/usr/share/icons/hicolor/{size}x{size}/apps/{NAME}.png\n"
        for size in ICON_SIZES)
    hicolor = "".join(f"/usr/share/icons/hicolor/{size}x{size}/apps/{NAME}.png\n"
                      for size in ICON_SIZES)
    # The files are prebuilt: no stripping, no debuginfo, no dependency scan of CEF's libraries.
    return f"""%global debug_package %{{nil}}
%global __os_install_post %{{nil}}
%global _build_id_links none

Name: {NAME}
Version: {version}
Release: 1
Summary: {DESCRIPTION}
License: MIT
URL: {HOMEPAGE}
ExclusiveArch: {RPM_ARCH[target]}
AutoReqProv: no
{requires}
%description
A desktop browser built on the Chromium Embedded Framework, with spaces,
split view, a command palette, and a built-in agent.

%install
mkdir -p %{{buildroot}}/opt/{NAME} %{{buildroot}}/usr/bin
tar -xzf {archive} -C %{{buildroot}}/opt/{NAME}
test -f %{{buildroot}}/opt/{NAME}/island_browser
ln -s /opt/{NAME}/island_browser %{{buildroot}}/usr/bin/{NAME}
install -Dm644 {LINUX}/{NAME}.desktop %{{buildroot}}/usr/share/applications/{NAME}.desktop
install -Dm644 {LINUX}/{NAME}.svg %{{buildroot}}/usr/share/icons/hicolor/scalable/apps/{NAME}.svg
{icons}
%files
%defattr(-,root,root,-)
/opt/{NAME}
%attr(4755,root,root) /opt/{NAME}/chrome-sandbox
/usr/bin/{NAME}
/usr/share/applications/{NAME}.desktop
/usr/share/icons/hicolor/scalable/apps/{NAME}.svg
{hicolor}"""


def build_rpm(version: str, target: str, archive: Path, out: Path) -> Path:
    destination = out / f"island_browser-{version}-{target}.rpm"
    with tempfile.TemporaryDirectory() as temporary:
        top = Path(temporary)
        spec = top / f"{NAME}.spec"
        spec.write_text(rpm_spec(version, target, archive.resolve()), encoding="utf-8")
        subprocess.run(["rpmbuild", "-bb", "--target", RPM_ARCH[target],
                        "--define", f"_topdir {top}",
                        "--define", f"_rpmdir {top / 'out'}",
                        "--define", "_rpmfilename package.rpm",
                        "--define", "_binary_payload w6.xzdio",
                        str(spec)], check=True)
        out.mkdir(parents=True, exist_ok=True)
        destination.write_bytes((top / "out" / "package.rpm").read_bytes())
    return destination


# --- apt ---------------------------------------------------------------------------------------

def _deb_control(path: Path) -> str:
    """The control file of a .deb: an `ar` archive holding control.tar.*."""
    with path.open("rb") as handle:
        if handle.read(8) != b"!<arch>\n":
            raise PackagingError(f"{path.name} is not a .deb")
        while header := handle.read(60):
            name = header[:16].decode("ascii").strip().rstrip("/")
            size = int(header[48:58])
            if name.startswith("control.tar"):
                with tarfile.open(fileobj=io.BytesIO(handle.read(size))) as tar:
                    for member in tar:
                        if member.name.removeprefix("./") == "control":
                            extracted = tar.extractfile(member)
                            assert extracted is not None
                            return extracted.read().decode("utf-8")
                break
            handle.seek(size + size % 2, 1)
    raise PackagingError(f"{path.name} has no control file")


def _file_digest(path: Path) -> str:
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def apt_index(directory: Path, timestamp: float | None = None) -> None:
    """Writes Packages, Packages.gz and Release beside the .deb files in |directory|."""
    debs = sorted(directory.glob("*.deb"))
    if not debs:
        raise PackagingError(f"no .deb files in {directory}")
    stanzas = [f"{_deb_control(deb).strip()}\nFilename: ./{deb.name}\n"
               f"Size: {deb.stat().st_size}\nSHA256: {_file_digest(deb)}\n" for deb in debs]
    packages = "\n".join(stanzas).encode("utf-8")
    (directory / "Packages").write_bytes(packages)
    (directory / "Packages.gz").write_bytes(gzip.compress(packages, mtime=0))
    checksums = "".join(
        f" {_file_digest(directory / name)} {(directory / name).stat().st_size} {name}\n"
        for name in ("Packages", "Packages.gz"))
    (directory / "Release").write_text(
        f"Origin: Island\nLabel: Island\nArchitectures: amd64 arm64\n"
        f"Date: {email.utils.formatdate(timestamp, usegmt=True)}\nSHA256:\n{checksums}",
        encoding="utf-8")


# --- entry points ------------------------------------------------------------------------------

def _write(out: Path, files: dict[str, str]) -> None:
    out.mkdir(parents=True, exist_ok=True)
    for name, text in files.items():
        (out / name).write_text(text, encoding="utf-8", newline="\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("cask", "winget", "aur"):
        command = commands.add_parser(name)
        command.add_argument("--version", required=True)
        command.add_argument("--sums", type=Path, required=True)
        command.add_argument("--out", type=Path, required=True)
    rpm = commands.add_parser("rpm")
    rpm.add_argument("--version", required=True)
    rpm.add_argument("--target", required=True, choices=tuple(RPM_ARCH))
    rpm.add_argument("--archive", type=Path, required=True)
    rpm.add_argument("--out", type=Path, required=True)
    index = commands.add_parser("apt-index")
    index.add_argument("--packages", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        if args.command == "apt-index":
            apt_index(args.packages)
            return 0
        _require_release_version(args.version)
        if args.command == "rpm":
            print(build_rpm(args.version, args.target, args.archive, args.out))
        elif args.command == "cask":
            _write(args.out, {f"{NAME}.rb": cask(args.version, read_sums(args.sums))})
        elif args.command == "winget":
            _write(args.out, winget(args.version, read_sums(args.sums)))
        else:
            _write(args.out, aur(args.version, read_sums(args.sums)))
    except (PackagingError, OSError, subprocess.CalledProcessError, tarfile.TarError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
