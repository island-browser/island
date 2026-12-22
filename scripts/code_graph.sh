#!/usr/bin/env bash
# Ask CodeGraph (https://github.com/colbymchenry/codegraph) about the code in this worktree.
# Builds the index on the first run and refreshes it before every answer, so the answer
# matches the files on disk. If the index is not ready (a build was killed, a lock is held),
# it retries and then exits 1 instead of answering from a partial index.
# When to use it, and when not to: scripts/AGENTS.md, "Code map".
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: scripts/code_graph.sh <command> <symbol or arguments>

  query <name>       find a symbol by name
  callers <symbol>   who calls it
  callees <symbol>   what it calls
  impact <symbol>    what a change to it touches
  node <symbol>      its source, callers and callees
  affected <file>    tests affected by a changed file (path from the repository root)
  status             state of the index

Add --file <path> to callers or impact to pick one of several definitions.
USAGE
}

case "${1:-}" in
    query | callers | callees | impact | node | affected | status) ;;
    -h | --help)
        usage
        exit 0
        ;;
    *)
        usage >&2
        exit 2
        ;;
esac

if ! command -v codegraph >/dev/null 2>&1; then
    echo "CodeGraph is not installed here. Use a normal search instead (git grep)." >&2
    exit 127
fi

cd "$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)"

# Each worktree has its own index. The name keeps it apart from a .codegraph made by other tools.
export CODEGRAPH_DIR=.codegraph-island
export CODEGRAPH_TELEMETRY=0
export CODEGRAPH_NO_DAEMON=1

# affected takes paths relative to the repository root, which is where this script runs.
# A path that does not exist would otherwise give a silent "No test files affected".
if [ "$1" = affected ]; then
    skip_value=0
    first=1
    for arg in "$@"; do
        # The first word is the command itself.
        if [ "$first" = 1 ]; then
            first=0
            continue
        fi
        # Values of options such as --depth 3 are not paths.
        if [ "$skip_value" = 1 ]; then
            skip_value=0
            continue
        fi
        case "$arg" in
            -p | --path | -d | --depth | -f | --filter) skip_value=1 ;;
            -*) ;;
            *)
                if [ ! -e "$arg" ]; then
                    echo "No such file: $arg. Give the path from the repository root." >&2
                    exit 2
                fi
                ;;
        esac
    done
fi

# A build in another process may hold the lock, so retry sync for up to CODE_GRAPH_WAIT tries.
# Only the last try shows its errors (sync --quiet prints none).
sync_index() {
    local max="${CODE_GRAPH_WAIT:-30}" attempt=1
    while :; do
        if [ "$attempt" -ge "$max" ]; then
            codegraph sync . >&2 && return 0
            return 1
        fi
        codegraph sync --quiet . >/dev/null 2>&1 && return 0
        attempt=$((attempt + 1))
        sleep 1
    done
}

not_ready() {
    echo "The code map is not ready. Use a normal search instead (git grep). If this keeps happening, delete .codegraph-island and run again." >&2
    exit 1
}

if [ -f "$CODEGRAPH_DIR/codegraph.db" ]; then
    sync_index || not_ready
else
    if ! codegraph init --yes --local-only . >&2; then
        # Another process may be building the index right now, so init fails with "database is
        # locked". If the database is already there, sync it instead. Without it, do not wait.
        [ -f "$CODEGRAPH_DIR/codegraph.db" ] || not_ready
        sync_index || not_ready
    fi
fi

# A build killed halfway leaves a database that exists but is incomplete.
codegraph status --strict . >/dev/null 2>&1 || not_ready

exec codegraph "$@"
