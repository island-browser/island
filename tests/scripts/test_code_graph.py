"""scripts/code_graph.sh with a stand-in for the codegraph command."""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "code_graph.sh"
FAKE = """#!/bin/sh
echo "$CODEGRAPH_DIR $CODEGRAPH_TELEMETRY $*" >> "$FAKE_LOG"
case "$1" in
    init) mkdir -p "$CODEGRAPH_DIR" && touch "$CODEGRAPH_DIR/codegraph.db" ;;
    sync) exit "${FAKE_SYNC_EXIT:-0}" ;;
    *) echo "answer" ;;
esac
"""

pytestmark = pytest.mark.skipif(os.name == "nt", reason="the script needs a POSIX shell")


@pytest.fixture
def repo(tmp_path):
    root = tmp_path / "repo"
    (root / "scripts").mkdir(parents=True)
    shutil.copy2(SCRIPT, root / "scripts" / SCRIPT.name)
    subprocess.run(["git", "init", "-q", str(root)], check=True)
    return root


def run(repo, *args, installed=True, **extra):
    bin_dir = repo.parent / "bin"
    bin_dir.mkdir(exist_ok=True)
    fake = bin_dir / "codegraph"
    if installed:
        fake.write_text(FAKE)
        fake.chmod(0o755)
    env = {"PATH": f"{bin_dir}:/usr/bin:/bin", "FAKE_LOG": str(repo.parent / "log"), **extra}
    return subprocess.run(
        ["bash", str(repo / "scripts" / SCRIPT.name), *args],
        env=env, cwd=repo.parent, capture_output=True, text=True,
    )


def calls(repo):
    return (repo.parent / "log").read_text().splitlines()


def test_first_run_builds_and_later_runs_refresh(repo):
    assert run(repo, "callers", "Foo").stdout == "answer\n"
    assert run(repo, "impact", "Foo").stdout == "answer\n"
    assert calls(repo) == [
        ".codegraph-island 0 init --yes --local-only .",
        ".codegraph-island 0 callers Foo",
        ".codegraph-island 0 sync --quiet .",
        ".codegraph-island 0 impact Foo",
    ]


def test_failed_refresh_warns_and_still_answers(repo):
    run(repo, "status")
    result = run(repo, "callers", "Foo", FAKE_SYNC_EXIT="1")
    assert result.stdout == "answer\n"
    assert "out of date" in result.stderr


def test_missing_tool_points_to_search(repo):
    result = run(repo, "callers", "Foo", installed=False)
    assert result.returncode == 127
    assert "git grep" in result.stderr


@pytest.mark.parametrize("command", ["install", "upgrade", "telemetry", ""])
def test_commands_that_change_the_setup_are_refused(repo, command):
    assert run(repo, command).returncode == 2
    assert not (repo.parent / "log").exists()
