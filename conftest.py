"""Root conftest for test discovery.

Puts the repository root on sys.path so that the tests can import the `deps` package.
"""

from __future__ import annotations

import sys
from pathlib import Path

_ROOT = str(Path(__file__).resolve().parent)
if _ROOT not in sys.path:
    sys.path.insert(0, _ROOT)
