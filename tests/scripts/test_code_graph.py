"""scripts/code_graph.sh with a stand-in for the codegraph command."""

import os
import shutil
import subprocess
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "code_graph.sh"
# sync fails for the first FAKE_SYNC_FAILS calls; the count lives in FAKE_COUNT.
# FAKE_INIT: ok (default), partial (writes the db, then fails like a lock), none (fails, no db).
FAKE = """#!/bin/sh
echo "$CODEGRAPH_DIR $CODEGRAPH_TELEMETRY $*" >> "$FAKE_LOG"
case "$1" in
    init)
        case "${FAKE_INIT:-ok}" in
            ok) mkdir -p "$CODEGRAPH_DIR" && touch "$CODEGRAPH_DIR/codegraph.db" ;;
            partial)
                mkdir -p "$CODEGRAPH_DIR" && touch "$CODEGRAPH_DIR/codegraph.db"
                echo "database is locked" >&2
                exit 1 ;;
            none) echo "database is locked" >&2; exit 1 ;;
        esac ;;
    sync)
        n=$(cat "$FAKE_COUNT" 2>/dev/null || echo 0)
        n=$((n + 1))
        echo "$n" > "$FAKE_COUNT"
        [ "$n" -le "${FAKE_SYNC_FAILS:-0}" ] && { echo "lock held" >&2; exit 1; }
        exit 0 ;;
    status) exit "${FAKE_STATUS_EXIT:-0}" ;;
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
    env = {
        "PATH": f"{bin_dir}:/usr/bin:/bin",
        "FAKE_LOG": str(repo.parent / "log"),
        "FAKE_COUNT": str(repo.parent / "count"),
        **extra,
    }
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
        ".codegraph-island 0 status --strict .",
        ".codegraph-island 0 callers Foo",
        ".codegraph-island 0 sync --quiet .",
        ".codegraph-island 0 status --strict .",
        ".codegraph-island 0 impact Foo",
    ]


def test_sync_that_always_fails_exits_1_without_answer(repo):
    run(repo, "status")
    result = run(repo, "callers", "Foo", FAKE_SYNC_FAILS="999", CODE_GRAPH_WAIT="2")
    assert result.returncode == 1
    assert result.stdout == ""
    assert "git grep" in result.stderr
    assert "callers" not in " ".join(calls(repo))


def test_sync_that_fails_once_then_answers(repo):
    run(repo, "status")
    result = run(repo, "callers", "Foo", FAKE_SYNC_FAILS="1", CODE_GRAPH_WAIT="5")
    assert result.returncode == 0
    assert result.stdout == "answer\n"
    assert (repo.parent / "count").read_text().strip() == "2"


def test_last_sync_try_shows_its_errors(repo):
    run(repo, "status")
    result = run(repo, "callers", "Foo", FAKE_SYNC_FAILS="999", CODE_GRAPH_WAIT="2")
    assert result.returncode == 1
    assert "lock held" in result.stderr
    assert calls(repo)[-1] == ".codegraph-island 0 sync ."
    assert any(line.endswith("sync --quiet .") for line in calls(repo))


def test_init_that_fails_after_writing_db_syncs_instead(repo):
    result = run(repo, "callers", "Foo", FAKE_INIT="partial")
    assert result.returncode == 0
    assert result.stdout == "answer\n"
    assert calls(repo)[:3] == [
        ".codegraph-island 0 init --yes --local-only .",
        ".codegraph-island 0 sync --quiet .",
        ".codegraph-island 0 status --strict .",
    ]


def test_init_that_fails_without_db_exits_1_without_sync(repo):
    result = run(repo, "callers", "Foo", FAKE_INIT="none", CODE_GRAPH_WAIT="5")
    assert result.returncode == 1
    assert result.stdout == ""
    assert "git grep" in result.stderr
    assert calls(repo) == [".codegraph-island 0 init --yes --local-only ."]


def test_failing_status_check_exits_1_without_answer(repo):
    run(repo, "status")
    result = run(repo, "callers", "Foo", FAKE_STATUS_EXIT="1")
    assert result.returncode == 1
    assert result.stdout == ""
    assert "git grep" in result.stderr


def test_affected_with_missing_path_exits_2(repo):
    result = run(repo, "affected", "tests/nope_test.py")
    assert result.returncode == 2
    assert "tests/nope_test.py" in result.stderr
    assert not (repo.parent / "log").exists()


def test_affected_accepts_existing_path_and_option_values(repo):
    (repo / "tests").mkdir()
    (repo / "tests" / "x_test.py").write_text("")
    result = run(repo, "affected", "--depth", "3", "tests/x_test.py")
    assert result.returncode == 0
    assert result.stdout == "answer\n"


def test_missing_tool_points_to_search(repo):
    result = run(repo, "callers", "Foo", installed=False)
    assert result.returncode == 127
    assert "git grep" in result.stderr


@pytest.mark.parametrize("command", ["install", "upgrade", "telemetry", ""])
def test_commands_that_change_the_setup_are_refused(repo, command):
    assert run(repo, command).returncode == 2
    assert not (repo.parent / "log").exists()
