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


if __name__ == "__main__":
    unittest.main()
