#!/usr/bin/env python3
"""Write an .ico into a built Windows executable.

The sandboxed build ships CEF's icon-less bootstrap.exe as island_browser.exe, so the icon cannot
come from a resource script and is added after the copy.

    python stamp_exe_icon.py <exe> <ico>     (Windows only)
"""

from __future__ import annotations

import struct
import sys
import time
from collections.abc import Callable
from pathlib import Path
from typing import NamedTuple

RT_ICON = 3
RT_GROUP_ICON = 14
GROUP_ID = 1
LANGUAGE = 0x0409
LOAD_LIBRARY_AS_DATAFILE = 0x2
# A virus scanner can hold a new exe for a moment, which fails the update.
ATTEMPTS = 5
PAUSE_SECONDS = 1.0


class IconResources(NamedTuple):
    images: list[bytes]  # one RT_ICON each, with ids 1, 2, ...
    group: bytes  # the RT_GROUP_ICON that names them


def icon_resources(ico: bytes) -> IconResources:
    """Split the bytes of an .ico file into the resources a PE file holds."""
    if len(ico) < 6:
        raise ValueError("not an icon file: too short")
    reserved, kind, count = struct.unpack_from("<HHH", ico)
    if reserved != 0 or kind != 1 or count == 0 or len(ico) < 6 + 16 * count:
        raise ValueError("not an icon file")
    images: list[bytes] = []
    group = struct.pack("<HHH", 0, 1, count)
    for index in range(count):
        entry = struct.unpack_from("<BBBBHHII", ico, 6 + 16 * index)
        width, height, colours, zero, planes, bits, size, offset = entry
        if size == 0 or offset + size > len(ico):
            raise ValueError(f"icon image {index} lies outside the file")
        images.append(ico[offset : offset + size])
        group += struct.pack("<BBBBHHIH", width, height, colours, zero, planes, bits, size,
                             index + 1)
    return IconResources(images, group)


def retrying(action: Callable[[], None], sleep: Callable[[float], None] = time.sleep) -> None:
    """Run `action` again after a pause while it fails with an OSError, a few times."""
    for attempt in range(1, ATTEMPTS + 1):
        try:
            action()
            return
        except OSError:
            if attempt == ATTEMPTS:
                raise
            sleep(PAUSE_SECONDS)


def stamp(exe: Path, resources: IconResources) -> None:
    import ctypes
    from ctypes import wintypes

    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
    kernel32.BeginUpdateResourceW.restype = wintypes.HANDLE
    kernel32.UpdateResourceW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p,
                                         wintypes.WORD, ctypes.c_char_p, wintypes.DWORD]
    kernel32.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
    kernel32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
    kernel32.LoadLibraryExW.restype = wintypes.HMODULE
    kernel32.FindResourceW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p]
    kernel32.FindResourceW.restype = wintypes.HANDLE
    kernel32.FreeLibrary.argtypes = [wintypes.HMODULE]

    update = kernel32.BeginUpdateResourceW(str(exe), False)
    if not update:
        raise ctypes.WinError(ctypes.get_last_error())
    entries = [(RT_ICON, number, image) for number, image in enumerate(resources.images, 1)]
    entries.append((RT_GROUP_ICON, GROUP_ID, resources.group))
    for kind, number, data in entries:
        if not kernel32.UpdateResourceW(update, kind, number, LANGUAGE, data, len(data)):
            error = ctypes.get_last_error()
            kernel32.EndUpdateResourceW(update, True)
            raise ctypes.WinError(error)
    if not kernel32.EndUpdateResourceW(update, False):
        raise ctypes.WinError(ctypes.get_last_error())

    # Read it back: an exe without the icon must fail the build, not ship.
    module = kernel32.LoadLibraryExW(str(exe), None, LOAD_LIBRARY_AS_DATAFILE)
    if not module:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        if not kernel32.FindResourceW(module, GROUP_ID, RT_GROUP_ICON):
            raise ctypes.WinError(ctypes.get_last_error())
    finally:
        kernel32.FreeLibrary(module)


def main(arguments: list[str]) -> int:
    if len(arguments) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    exe, ico = Path(arguments[0]), Path(arguments[1])
    resources = icon_resources(ico.read_bytes())
    retrying(lambda: stamp(exe, resources))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
