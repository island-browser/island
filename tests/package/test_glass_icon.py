"""cmake/glass_icon.cmake with a stand-in actool: what a crashing icon compiler may leave behind."""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import final

REPOSITORY = Path(__file__).resolve().parents[2]
CMAKE = shutil.which("cmake")

# $1 is the icon; the folder to compile into follows --compile. MODE says how it misbehaves.
ACTOOL = """#!/bin/sh
work="$3"
count=$(( $(cat "$STATE/count" 2>/dev/null || echo 0) + 1 ))
echo "$count" > "$STATE/count"
# Every attempt must start with an empty folder.
[ -z "$(ls -A "$work")" ] || exit 9
case "$MODE" in
    ok) printf whole > "$work/Assets.car" ;;
    crash-once) printf half > "$work/Assets.car"; [ "$count" -gt 1 ] || exit 255
                printf whole > "$work/Assets.car" ;;
    crash-always) printf half > "$work/Assets.car"; exit 255 ;;
    half-file) printf half > "$work/Assets.car" ;;
    no-file) ;;
    noisy-crash) i=0; while [ "$i" -lt 100 ]; do
                     echo "dyld[$$]: symbol is missing from root ($i)" >&2; i=$((i + 1))
                 done
                 echo "dyld[1]: Library not loaded: @rpath/Missing" >&2
                 echo "the real reason" >&2
                 echo "a stack frame that mentions dyld[1]" >&2; exit 255 ;;
esac
"""

VERIFY = """#!/bin/sh
if [ "$(cat "$1")" = whole ]; then echo '"Name" : "Island"'; else exit 1; fi
"""


@final
@unittest.skipUnless(CMAKE and sys.platform != "win32", "needs cmake and a POSIX shell")
class GlassIconTests(unittest.TestCase):
    def compile(self, mode: str) -> tuple[str, int, list[str], str]:
        """Returns the resulting path, the attempts made, the files left and the log."""
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name, body in (("actool", ACTOOL), ("verify", VERIFY)):
                (root / name).write_text(body, encoding="utf-8")
                (root / name).chmod(0o755)
            output = root / "glass-icon"
            output.mkdir()
            (output / "Assets.car").write_text("left by an earlier build", encoding="utf-8")
            script = root / "run.cmake"
            script.write_text(
                f'include("{(REPOSITORY / "cmake" / "glass_icon.cmake").as_posix()}")\n'
                f'island_compile_glass_icon(car ICON "{root}/Island.icon" OUTPUT_DIR "{output}"\n'
                f'    ACTOOL ${{CMAKE_COMMAND}} -E env "STATE={root}" "MODE={mode}" "{root}/actool"\n'
                f'    VERIFY "{root}/verify" ATTEMPTS 3 PAUSE 0)\n'
                'message(STATUS "RESULT=${car}")\n', encoding="utf-8")
            done = subprocess.run([str(CMAKE), "-P", str(script)], capture_output=True, text=True,
                                  check=True)
            log = done.stdout + done.stderr
            result = log.split("RESULT=", 1)[1].splitlines()[0]
            left = sorted(path.relative_to(output).as_posix() for path in output.rglob("*"))
            if result:
                self.assertEqual(Path(result), output / "Assets.car")
                self.assertEqual((output / "Assets.car").read_text(encoding="utf-8"), "whole")
            return result, int((root / "count").read_text()), left, log

    def test_a_working_actool_runs_once(self) -> None:
        result, attempts, left, _ = self.compile("ok")
        self.assertTrue(result)
        self.assertEqual((attempts, left), (1, ["Assets.car"]))

    def test_one_crash_is_tried_again(self) -> None:
        result, attempts, left, log = self.compile("crash-once")
        self.assertTrue(result)
        self.assertEqual((attempts, left), (2, ["Assets.car"]))
        self.assertIn("attempt 1 of 3: actool ended with '255'", log)

    def test_the_log_shows_the_reason_behind_the_dyld_lines(self) -> None:
        _, _, _, log = self.compile("noisy-crash")
        self.assertIn("the real reason", log)
        self.assertIn("Library not loaded", log)
        self.assertIn("a stack frame that mentions dyld[1]", log)
        self.assertNotIn("missing from root", log)

    def test_nothing_is_left_when_every_attempt_fails(self) -> None:
        for mode in ("crash-always", "half-file", "no-file"):
            with self.subTest(mode):
                result, attempts, left, _ = self.compile(mode)
                self.assertEqual((result, attempts, left), ("", 3, []))


if __name__ == "__main__":
    unittest.main()
