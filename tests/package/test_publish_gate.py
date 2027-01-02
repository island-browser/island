"""build-release.yml asks the API for a job of package.yml by its name."""

from __future__ import annotations

import re
import unittest
from pathlib import Path
from typing import final

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


@final
class PublishGateTests(unittest.TestCase):
    def test_the_queried_name_is_a_job_of_the_called_workflow(self) -> None:
        release = (WORKFLOWS / "build-release.yml").read_text(encoding="utf-8")
        package = (WORKFLOWS / "package.yml").read_text(encoding="utf-8")
        names = re.findall(r'\.name == "([^"]+) / ([^"]+)"', release)
        self.assertEqual(len(names), 1)
        caller, called = names[0]
        # A renamed job would silently stop all publishing.
        self.assertIn(f"  build:\n    name: {caller}\n", release)
        self.assertIn(f"  all-targets:\n    name: {called}\n", package)

    def test_release_builds_use_every_core(self) -> None:
        package = (WORKFLOWS / "package.yml").read_text(encoding="utf-8")
        builds = [line for line in package.splitlines() if "cmake --build build" in line]
        self.assertEqual(len(builds), 3)
        for line in builds:
            self.assertRegex(line, r"--parallel (\"\$\(getconf _NPROCESSORS_ONLN\)\"|\$env:NUMBER_OF_PROCESSORS) ")

    def test_a_push_builds_only_for_a_new_version(self) -> None:
        release = (WORKFLOWS / "build-release.yml").read_text(encoding="utf-8")
        push = release.split("\n  push:\n", 1)[1].split("  workflow_dispatch:", 1)[0]
        self.assertEqual(push, "    branches:\n      - main\n    paths:\n      - VERSION\n")

    def test_a_cancelled_release_does_not_reach_the_nightly(self) -> None:
        release = (WORKFLOWS / "build-release.yml").read_text(encoding="utf-8")
        nightly = release.split("  publish-nightly:\n", 1)[1].split("    runs-on:", 1)[0]
        self.assertIn("(needs.resolve.outputs.version_release != 'true' || !cancelled())",
                      nightly)


if __name__ == "__main__":
    unittest.main()
