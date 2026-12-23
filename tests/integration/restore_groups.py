#!/usr/bin/env python3
"""Start Island on a saved session with tab groups and check that it stays up.

Usage: python3 tests/integration/restore_groups.py PATH_TO_ISLAND_BINARY

Opens a real window, so run it on a spare display (Linux: under `xvfb-run -a`). The data lives in a
temporary profile. Regression: 0.11.0 and 0.11.1 crashed in BrowserChrome::RefreshRowHover while the
sidebar built a labeled research branch in the Native look.
"""

import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

START_TIMEOUT_S = 40
SETTLE_S = 3


def data_directory(home: Path) -> Path:
    if sys.platform == "darwin":
        return home / "Library/Application Support/Island"
    if sys.platform == "win32":
        return home / "Island"
    return home / ".local/share/Island"


def tab(tab_id: int, **group) -> dict:
    # A closed local port: no network, and unlike about:blank the session restores it.
    return {"id": tab_id, "url": f"http://127.0.0.1:9/{tab_id}", **group}


SESSIONS = {
    "no groups": [tab(1), tab(2)],
    "labeled branch": [tab(1), tab(2, group_parent=1, group_label="Branch A")],
    "two branches and a loose tab": [
        tab(1),
        tab(2, group_parent=1, group_label="Branch A"),
        tab(3, group_parent=1, group_label="Branch B"),
        tab(4),
    ],
}


def has_page(port: int) -> bool:
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    try:
        with opener.open(f"http://127.0.0.1:{port}/json/list", timeout=1) as reply:
            return any(target["type"] == "page" for target in json.load(reply))
    except OSError:
        return False


def check(binary: str, tabs: list) -> str | None:
    """Returns what went wrong, or None when the window opened and the process stayed up."""
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as directory:
        home = Path(directory)
        data = data_directory(home)
        data.mkdir(parents=True)
        (data / "prefs.json").write_text(
            json.dumps(
                {
                    "version": 1,
                    "theme": "light",
                    "onboarding_completed": True,
                    "auto_check_updates": False,
                }
            )
        )
        space = {"id": 1, "name": "Studio", "color_argb": 4278255360, "active_tab_id": 1}
        (data / "session.json").write_text(
            json.dumps({"version": 1, "active_space_id": 1, "spaces": [{**space, "tabs": tabs}]})
        )
        env = {**os.environ, "HOME": str(home), "ISLAND_DEV_CACHE_DIR": str(home / "cache")}
        env.pop("XDG_DATA_HOME", None)
        if sys.platform == "win32":
            env["APPDATA"] = str(home)
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        command = [binary, f"--island-dev-remote-debugging={port}"]
        if sys.platform.startswith("linux") and os.geteuid() == 0:
            command.append("--no-sandbox")
        process = subprocess.Popen(
            command, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )
        try:
            deadline = time.monotonic() + START_TIMEOUT_S
            while not has_page(port):
                if process.poll() is not None:
                    return f"exited with {process.returncode} while starting"
                if time.monotonic() > deadline:
                    return f"opened no page in {START_TIMEOUT_S} s"
                time.sleep(0.2)
            time.sleep(SETTLE_S)
            if process.poll() is not None:
                return f"exited with {process.returncode} after opening a page"
            return None
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    failed = False
    for name, tabs in SESSIONS.items():
        problem = check(os.path.abspath(sys.argv[1]), tabs)
        print(f"{'FAIL' if problem else 'ok  '} {name}{': ' + problem if problem else ''}")
        failed = failed or problem is not None
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
